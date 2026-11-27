/*
 * esp32-kbd-bridge: USB 키보드 입력을 블루투스 키보드 입력으로 그대로 전달한다.
 *
 *   USB 키보드 ──> usb_kbd ──(8바이트 리포트)──> keymap ──> ble_kbd ──> 상대 기기
 *   USB 마우스 ──> usb_kbd ──(이동량)──> mouse_relay ──> ble_kbd ──> 상대 기기
 *
 * BOOT 버튼: 짧게 누르면 다음 슬롯으로 전환, 길게 누르면 모든 페어링 삭제.
 * 터치 화면: 슬롯 버튼을 누르면 그 슬롯으로 전환.
 */
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "ble_kbd.h"
#include "display.h"
#include "keymap.h"
#include "mouse_relay.h"
#include "slot_config.h"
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

/* 전송이 실패했을 때 다시 시도하는 횟수와 간격 */
#define SEND_RETRIES 3
#define SEND_RETRY_DELAY_MS 10

#define NVS_NAMESPACE "bridge"
#define NVS_KEY_SLOT "slot"

static const char *TAG = "bridge";

/* 화면에서 요청한 슬롯. 가장 최근 요청 하나만 둔다. 버튼 태스크가 꺼내서 처리한다. */
static QueueHandle_t s_slot_requests;

static void on_usb_report(const uint8_t *usb_report)
{
    /* 지금 슬롯에 지정된 기기 종류에 맞게 키를 바꾼다 (맥, iOS의 한/영 키 등) */
    uint8_t report[KEYMAP_REPORT_LEN];
    keymap_convert(slot_config_type(ble_kbd_slot()), usb_report, report);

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

static void switch_to_slot(int slot)
{
    if (slot < 0 || slot >= BLE_KBD_SLOT_COUNT || slot == ble_kbd_slot()) {
        return;
    }
    esp_err_t err = ble_kbd_switch_slot(slot);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "슬롯 전환 실패: %s", esp_err_to_name(err));
        return;
    }
    save_slot(slot);
}

/* 화면(LVGL 태스크)에서 불린다. 전환은 시간이 걸리므로 요청만 남기고 바로 돌아간다. */
static void on_ui_slot_request(int slot)
{
    xQueueOverwrite(s_slot_requests, &slot);
}

static void button_task(void *arg)
{
    int held_ms = 0;
    bool long_press_done = false;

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
            }
        } else {
            if (held_ms >= BUTTON_DEBOUNCE_MS && !long_press_done) {
                switch_to_slot((ble_kbd_slot() + 1) % BLE_KBD_SLOT_COUNT);
            }
            held_ms = 0;
            long_press_done = false;
        }

        int requested_slot;
        if (xQueueReceive(s_slot_requests, &requested_slot, 0) == pdTRUE) {
            switch_to_slot(requested_slot);
        }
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
    s_slot_requests = xQueueCreate(1, sizeof(int));
    if (s_slot_requests == NULL) {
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
    const int slot = load_slot();
    /* 상대 기기의 Caps Lock, Scroll Lock 상태를 키보드의 표시등으로 넘긴다 */
    ble_kbd_set_leds_callback(usb_kbd_set_leds);
    ESP_ERROR_CHECK(ble_kbd_start(DEVICE_NAME, slot));
    ESP_ERROR_CHECK(mouse_relay_start());
    ESP_ERROR_CHECK(usb_kbd_start(on_usb_report, mouse_relay_push));
    ESP_ERROR_CHECK(button_start());

    /* LED는 없어도 동작에 지장이 없으므로 실패해도 계속한다 */
    if (status_led_start() != ESP_OK) {
        ESP_LOGW(TAG, "상태 LED 없이 계속함");
    }
    /* 화면도 없어도 키보드 전달에는 지장이 없다 */
    if (display_start() != ESP_OK || ui_start(on_ui_slot_request) != ESP_OK) {
        ESP_LOGW(TAG, "화면 없이 계속함");
    }
    ESP_LOGI(TAG, "준비됨: 블루투스 이름 \"%s\", 슬롯 %d", DEVICE_NAME, slot + 1);
}
