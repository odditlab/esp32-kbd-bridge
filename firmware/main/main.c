/*
 * esp32-kbd-bridge: USB 키보드 입력을 블루투스 키보드 입력으로 그대로 전달한다.
 *
 *   USB 키보드 ──> usb_kbd ──(8바이트 리포트)──> keymap ──> ble_kbd ──> 상대 기기
 *   USB 마우스 ──> usb_kbd ──(이동량)──> mouse_relay ──> ble_kbd ──> 상대 기기
 *
 * BOOT 버튼: 짧게 누르면 다음 슬롯으로 전환, 길게 누르면 모든 페어링 삭제.
 * 키보드 단축키: 슬롯 전환, 기기 종류 선택, 슬롯 하나의 페어링 삭제 (hotkey.h).
 * 터치 화면: 슬롯 버튼을 누르면 그 슬롯으로 전환.
 * 연결이 끊긴 채 5분이 지나면 쓰고 있는 다른 슬롯으로 넘어간다 (slot_fallback).
 */
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "ble_kbd.h"
#include "display.h"
#include "host_detect.h"
#include "hotkey.h"
#include "keymap.h"
#include "mouse_relay.h"
#include "slot_config.h"
#include "slot_fallback.h"
#include "status_led.h"
#include "ui.h"
#include "usb_kbd.h"

_Static_assert(USB_KBD_REPORT_LEN == BLE_KBD_REPORT_LEN, "USB와 BLE 리포트 길이가 같아야 한다");
_Static_assert(USB_KBD_REPORT_LEN == KEYMAP_REPORT_LEN, "USB 리포트와 키 변환의 리포트 길이가 같아야 한다");

#define DEVICE_NAME "KBD Bridge"

/* 보드의 BOOT 버튼. 누르면 LOW가 된다. */
#define BUTTON_GPIO GPIO_NUM_0
#define BUTTON_POLL_MS 20
#define BUTTON_DEBOUNCE_MS 40
#define BUTTON_LONG_PRESS_MS 3000

/*
 * 연결이 끊긴 뒤 다른 슬롯으로 넘어가기까지 기다리는 시간과, 넘어간 슬롯마다 연결을 기다리는 시간.
 * 등록된 기기는 광고를 보면 2초 안에 다시 연결하므로, 30초면 그 기기가 근처에 없다고 볼 수 있다.
 */
#define FALLBACK_LOST_WAIT_MS (5 * 60 * 1000)
#define FALLBACK_TRY_WAIT_MS (30 * 1000)

/* 전송이 실패했을 때 다시 시도하는 횟수와 간격 */
#define SEND_RETRIES 3
#define SEND_RETRY_DELAY_MS 10

#define NVS_NAMESPACE "bridge"
#define NVS_KEY_SLOT "slot"

static const char *TAG = "bridge";

/* 화면에서 요청한 슬롯. 가장 최근 요청 하나만 둔다. 버튼 태스크가 꺼내서 처리한다. */
static QueueHandle_t s_slot_requests;
/* 설정 화면에서 페어링을 지우기로 한 슬롯 */
static QueueHandle_t s_forget_requests;
typedef struct {
    int slot;
    device_type_t type;
} slot_type_t;
/* 상대 기기를 보고 짐작한 기기 종류. 블루투스 태스크가 넣고 버튼 태스크가 꺼내 저장한다. */
static QueueHandle_t s_detected_types;
/* 키보드 단축키로 고른 기기 종류. USB 태스크가 넣고 버튼 태스크가 꺼내 저장한다. */
static QueueHandle_t s_type_requests;

/* 키보드 단축키의 상태. USB 태스크(리포트)와 버튼 태스크(누르고 있는 시간)가 함께 쓴다. */
static hotkey_t s_hotkey;
static portMUX_TYPE s_hotkey_lock = portMUX_INITIALIZER_UNLOCKED;

static uint64_t now_ms(void)
{
    return (uint64_t)esp_timer_get_time() / 1000;
}

/* USB 태스크에서 불린다. 전환과 저장은 시간이 걸리므로 요청만 남긴다. */
static void on_hotkey(hotkey_event_t event)
{
    if (event.action == HOTKEY_SWITCH_SLOT && s_slot_requests != NULL) {
        ESP_LOGI(TAG, "단축키: 슬롯 %d로 전환", event.value + 1);
        xQueueOverwrite(s_slot_requests, &event.value);
    } else if (event.action == HOTKEY_SET_TYPE && s_type_requests != NULL) {
        /* 누르는 순간의 슬롯에 적용한다. 슬롯 전환 단축키 바로 뒤(20ms 안)에 누르면 전환 전의 슬롯이다. */
        const slot_type_t request = {.slot = ble_kbd_slot(), .type = (device_type_t)event.value};
        ESP_LOGI(TAG, "단축키: 슬롯 %d의 기기 종류를 %s로", request.slot + 1, device_type_name(request.type));
        xQueueOverwrite(s_type_requests, &request);
    }
}

/* 키 리포트 하나를 지금 슬롯의 기기 종류에 맞게 바꿔 보낸다. report는 바뀐다. */
static void send_key_report(uint8_t *report)
{
    /* 맥, iOS의 한/영 키 등 */
    keymap_convert(slot_config_type(ble_kbd_slot()), report, report);

    /*
     * 리포트 하나가 빠지면 상대 기기에서 키가 눌린 채로 남을 수 있다
     * (특히 "모든 키 뗌" 리포트). 일시적인 실패는 잠깐 뒤 다시 보낸다.
     */
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < SEND_RETRIES; attempt++) {
        err = ble_kbd_send_report(report);
        if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(SEND_RETRY_DELAY_MS));
    }
    if (err == ESP_ERR_INVALID_STATE) {
        ESP_LOGD(TAG, "블루투스 미연결, 입력 버림");
    } else if (err != ESP_OK) {
        ESP_LOGW(TAG, "블루투스 전송 실패: %s", esp_err_to_name(err));
    }
}

static void on_usb_report(const uint8_t *usb_report)
{
    /* 어댑터를 조작하는 단축키를 먼저 걸러 낸다. 단축키로 쓴 키와 조합키는 상대 기기에 보내지 않는다. */
    uint8_t report[KEYMAP_REPORT_LEN];
    uint8_t tap[KEYMAP_REPORT_LEN];
    const uint64_t now = now_ms();
    portENTER_CRITICAL(&s_hotkey_lock);
    const hotkey_event_t hotkey = hotkey_feed(&s_hotkey, now, usb_report, report);
    const bool has_tap = hotkey_take_tap(&s_hotkey, tap);
    portEXIT_CRITICAL(&s_hotkey_lock);
    on_hotkey(hotkey);

    /* 쥐고 있던 오른쪽 Ctrl을 키 없이 뗐으면, 눌린 상태를 먼저 보내고 이어서 뗀 상태를 보낸다 */
    if (has_tap) {
        send_key_report(tap);
    }
    send_key_report(report);
}

/* 저장된 슬롯을 읽는다. 없거나 범위를 벗어나면 0. */
static int load_slot(void)
{
    nvs_handle_t nvs;
    uint8_t slot = 0;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return 0;
    }
    if (nvs_get_u8(nvs, NVS_KEY_SLOT, &slot) != ESP_OK || slot >= BLE_KBD_SLOT_COUNT) {
        slot = 0;
    }
    nvs_close(nvs);
    return slot;
}

static void save_slot(int slot)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_u8(nvs, NVS_KEY_SLOT, (uint8_t)slot);
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "슬롯 저장 실패: %s", esp_err_to_name(err));
    }
}

/* NVS에 저장돼 있는 슬롯. 버튼 태스크만 쓴다. */
static int s_saved_slot;

static void save_slot_if_changed(int slot)
{
    if (slot != s_saved_slot) {
        save_slot(slot);
        s_saved_slot = slot;
    }
}

/* 사용자가 고른 슬롯으로 전환하고 저장한다. 슬롯이 실제로 바뀌었으면 true. */
static bool switch_to_slot(int slot)
{
    if (slot < 0 || slot >= BLE_KBD_SLOT_COUNT || slot == ble_kbd_slot()) {
        return false;
    }
    esp_err_t err = ble_kbd_switch_slot(slot);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "슬롯 전환 실패: %s", esp_err_to_name(err));
        return false;
    }
    save_slot_if_changed(slot);
    return true;
}

/* 블루투스 태스크에서 불린다. 사용자가 기기 종류를 직접 고른 슬롯은 묻지 않는다. */
static bool host_info_wanted(int slot)
{
    return slot_config_type_is_auto(slot);
}

/* 블루투스 태스크에서 불린다. 저장은 시간이 걸리므로 버튼 태스크로 넘긴다. */
static void on_host_info(int slot, const host_info_t *info)
{
    const int type = host_detect_type(info);
    ESP_LOGI(TAG, "슬롯 %d 상대 기기: appearance=%s0x%04x 제조사=\"%s\" 모델=\"%s\" -> %s", slot + 1,
             info->has_appearance ? "" : "(없음)", info->appearance, info->manufacturer, info->model,
             type == HOST_DETECT_UNKNOWN ? "알 수 없음" : device_type_name((device_type_t)type));
    if (type == HOST_DETECT_UNKNOWN || s_detected_types == NULL) {
        return;
    }
    const slot_type_t detected = {.slot = slot, .type = (device_type_t)type};
    xQueueOverwrite(s_detected_types, &detected);
}

/* 화면(LVGL 태스크)에서 불린다. 전환은 시간이 걸리므로 요청만 남기고 바로 돌아간다. */
static void on_ui_slot_request(int slot)
{
    xQueueOverwrite(s_slot_requests, &slot);
}

/* 화면(LVGL 태스크)에서 불린다. 지우는 데 시간이 걸리므로 요청만 남기고 바로 돌아간다. */
static void on_ui_forget_request(int slot)
{
    xQueueSend(s_forget_requests, &slot, 0);
}

/* 한 슬롯의 페어링과 설정을 지운다. 지금 슬롯이었으면 true. */
static bool forget_slot(int slot)
{
    const bool current = slot == ble_kbd_slot();
    const esp_err_t err = ble_kbd_forget_slot(slot);
    if (err != ESP_OK && err != ESP_ERR_NOT_FOUND) {
        ESP_LOGW(TAG, "슬롯 %d 지우기 실패: %s", slot + 1, esp_err_to_name(err));
        /* 지금 슬롯이었으면 연결은 이미 끊겼을 수 있다. 설정은 그대로 둔다. */
        return current && err != ESP_ERR_TIMEOUT;
    }
    /* 등록 정보를 찾지 못했어도(기록 없음) 슬롯의 설정은 처음 상태로 돌린다 */
    slot_config_clear_slot(slot);
    ESP_LOGI(TAG, "슬롯 %d를 비움 (%s)", slot + 1, esp_err_to_name(err));
    /* 화면이 없어도 지워진 것을 알 수 있게 한다 */
    status_led_flash();
    return current;
}

/* 쓰고 있는 슬롯을 비트로 모은다 (비트 n이 슬롯 n) */
static uint32_t paired_slots_mask(void)
{
    uint32_t mask = 0;
    for (int slot = 0; slot < BLE_KBD_SLOT_COUNT; slot++) {
        if (slot_config_is_paired(slot)) {
            mask |= 1u << slot;
        }
    }
    return mask;
}

/*
 * 연결이 끊긴 채 오래 있었으면 다른 슬롯으로 넘어간다. 버튼 태스크가 주기적으로 부른다.
 *
 * 넘어간 슬롯은 연결된 뒤에야 저장한다. 시도만 하고 지나간 슬롯을 저장하면, 그 사이 전원이
 * 나갔을 때 아무도 없는 슬롯에서 시작해 거기 머물게 된다.
 */
static void run_slot_fallback(slot_fallback_t *fallback)
{
    const uint64_t now = now_ms();
    const int slot = ble_kbd_slot();
    const bool connected = ble_kbd_connected();
    if (connected) {
        save_slot_if_changed(slot);
    }

    const int next =
        slot_fallback_step(fallback, now, slot, ble_kbd_link_up(), connected, paired_slots_mask());
    if (next == SLOT_FALLBACK_STAY) {
        return;
    }
    ESP_LOGI(TAG, "슬롯 %d에 연결이 없어 슬롯 %d로 넘어감", slot + 1, next + 1);
    const esp_err_t err = ble_kbd_switch_slot(next);
    if (err != ESP_OK) {
        /* 다음에 부를 때 규칙이 다시 요청하거나 이 슬롯을 건너뛴다 */
        ESP_LOGW(TAG, "슬롯 전환 실패: %s", esp_err_to_name(err));
    }
}

static void button_task(void *arg)
{
    int held_ms = 0;
    bool long_press_done = false;
    slot_fallback_t fallback;
    slot_fallback_init(&fallback, BLE_KBD_SLOT_COUNT, FALLBACK_LOST_WAIT_MS, FALLBACK_TRY_WAIT_MS);

    while (true) {
        const bool pressed = gpio_get_level(BUTTON_GPIO) == 0;
        if (pressed) {
            held_ms += BUTTON_POLL_MS;
            if (held_ms >= BUTTON_LONG_PRESS_MS && !long_press_done) {
                long_press_done = true;
                /* 페어링을 실제로 지웠을 때만 화면의 슬롯을 비운다 */
                if (ble_kbd_forget_all() == ESP_OK) {
                    slot_config_clear_paired();
                }
                /* 지우다 실패했어도 연결은 이미 끊었다. 그것을 "끊김"으로 세지 않는다. */
                slot_fallback_reset(&fallback);
            }
        } else {
            if (held_ms >= BUTTON_DEBOUNCE_MS && !long_press_done) {
                slot_fallback_user_selected(&fallback, switch_to_slot((ble_kbd_slot() + 1) % BLE_KBD_SLOT_COUNT));
            }
            held_ms = 0;
            long_press_done = false;
        }

        int requested_slot;
        if (xQueueReceive(s_slot_requests, &requested_slot, 0) == pdTRUE) {
            /* 사용자가 슬롯을 골랐다. 넘어가던 중이었으면 그만두고 고른 슬롯에 머문다. */
            slot_fallback_user_selected(&fallback, switch_to_slot(requested_slot));
        }
        slot_type_t detected;
        if (xQueueReceive(s_detected_types, &detected, 0) == pdTRUE) {
            /* 사용자가 그사이 직접 골랐으면 slot_config가 무시한다. 화면은 바뀐 종류를 보고 스스로 다시 그린다. */
            slot_config_set_detected_type(detected.slot, detected.type);
        }
        slot_type_t chosen;
        if (xQueueReceive(s_type_requests, &chosen, 0) == pdTRUE) {
            /* 단축키로 고른 종류. 설정 화면에서 고른 것과 같아서 이 뒤로는 자동으로 바꾸지 않는다. */
            slot_config_set_type(chosen.slot, chosen.type);
            status_led_flash();
        }
        /* 고른 종류를 먼저 반영한 뒤에 지운다. 순서가 반대면 지운 슬롯에 예전 기기의 종류가 남는다. */
        int forget;
        if (xQueueReceive(s_forget_requests, &forget, 0) == pdTRUE && forget_slot(forget)) {
            /* 지우느라 연결을 끊었다. 그것을 "끊김"으로 세지 않는다. */
            slot_fallback_reset(&fallback);
        }
        /* 지우기 단축키를 충분히 오래 누르고 있었는지 본다 */
        const uint64_t now = now_ms();
        portENTER_CRITICAL(&s_hotkey_lock);
        const hotkey_event_t hotkey = hotkey_tick(&s_hotkey, now);
        portEXIT_CRITICAL(&s_hotkey_lock);
        if (hotkey.action == HOTKEY_FORGET_SLOT) {
            ESP_LOGI(TAG, "단축키: 슬롯 %d의 페어링을 지움", hotkey.value + 1);
            if (forget_slot(hotkey.value)) {
                slot_fallback_reset(&fallback);
            }
        }
        run_slot_fallback(&fallback);
        vTaskDelay(pdMS_TO_TICKS(BUTTON_POLL_MS));
    }
}

static esp_err_t button_start(void)
{
    const gpio_config_t config = {
        .pin_bit_mask = BIT64(BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    esp_err_t err = gpio_config(&config);
    if (err != ESP_OK) {
        return err;
    }
    s_saved_slot = ble_kbd_slot();
    s_slot_requests = xQueueCreate(1, sizeof(int));
    s_detected_types = xQueueCreate(1, sizeof(slot_type_t));
    s_type_requests = xQueueCreate(1, sizeof(slot_type_t));
    s_forget_requests = xQueueCreate(BLE_KBD_SLOT_COUNT, sizeof(int));
    if (s_slot_requests == NULL || s_detected_types == NULL || s_type_requests == NULL ||
        s_forget_requests == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(button_task, "button", 4096, NULL, 3, NULL) != pdTRUE) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void app_main(void)
{
    /* 블루투스 페어링 정보와 현재 슬롯이 NVS에 저장된다 */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    slot_config_load();
    hotkey_init(&s_hotkey, BLE_KBD_SLOT_COUNT);
    const int slot = load_slot();
    /* 상대 기기의 Caps Lock, Scroll Lock 상태를 키보드의 표시등으로 넘긴다 */
    ble_kbd_set_leds_callback(usb_kbd_set_leds);
    ble_kbd_set_host_info_callbacks(host_info_wanted, on_host_info);
    ESP_ERROR_CHECK(ble_kbd_start(DEVICE_NAME, slot));
    ESP_ERROR_CHECK(mouse_relay_start());
    ESP_ERROR_CHECK(usb_kbd_start(on_usb_report, mouse_relay_push));
    ESP_ERROR_CHECK(button_start());

    /* LED는 없어도 동작에 지장이 없으므로 실패해도 계속한다 */
    if (status_led_start() != ESP_OK) {
        ESP_LOGW(TAG, "상태 LED 없이 계속함");
    }
    /* 화면도 없어도 키보드 전달에는 지장이 없다 */
    if (display_start() != ESP_OK || ui_start(on_ui_slot_request, on_ui_forget_request) != ESP_OK) {
        ESP_LOGW(TAG, "화면 없이 계속함");
    }
    ESP_LOGI(TAG, "준비됨: 블루투스 이름 \"%s\", 슬롯 %d", DEVICE_NAME, slot + 1);
}
