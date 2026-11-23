/*
 * 블루투스 쪽: BLE HID 키보드로 동작한다 (NimBLE).
 * ESP-IDF 예제 examples/bluetooth/esp_hid_device 의 흐름을 따르고,
 * 광고·보안 설정은 그 예제의 esp_hid_gap.c를 그대로 쓴다.
 */
#include "ble_kbd.h"

#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_hidd.h"
#include "esp_hid_gap.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/util/util.h"

#define REPORT_ID_KEYBOARD 1

/* 예제의 광고는 180초 뒤 스스로 멈춘다. 이 주기로 확인해 다시 켠다. */
#define ADV_CHECK_PERIOD_US (20 * 1000 * 1000)

static const char *TAG = "ble_kbd";

static esp_hidd_dev_t *s_hid_dev;
static volatile bool s_connected;

/* 표준 6키 키보드 리포트: 조합키 8비트, 예약 1바이트, LED 출력 5비트, 키 6개 */
static const uint8_t s_report_map[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop)
    0x09, 0x06,        // Usage (Keyboard)
    0xA1, 0x01,        // Collection (Application)
    0x85, REPORT_ID_KEYBOARD, //   Report ID
    0x05, 0x07,        //   Usage Page (Keyboard/Keypad)
    0x19, 0xE0,        //   Usage Minimum (Left Control)
    0x29, 0xE7,        //   Usage Maximum (Right GUI)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x08,        //   Report Count (8)
    0x81, 0x02,        //   Input (Data,Var,Abs)   조합키
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x08,        //   Report Size (8)
    0x81, 0x03,        //   Input (Const)          예약
    0x95, 0x05,        //   Report Count (5)
    0x75, 0x01,        //   Report Size (1)
    0x05, 0x08,        //   Usage Page (LEDs)
    0x19, 0x01,        //   Usage Minimum (Num Lock)
    0x29, 0x05,        //   Usage Maximum (Kana)
    0x91, 0x02,        //   Output (Data,Var,Abs)  LED
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x03,        //   Report Size (3)
    0x91, 0x03,        //   Output (Const)         LED 채움
    0x95, 0x06,        //   Report Count (6)
    0x75, 0x08,        //   Report Size (8)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)  한/영, 한자 등 0x65 이후 키 포함
    0x05, 0x07,        //   Usage Page (Keyboard/Keypad)
    0x19, 0x00,        //   Usage Minimum (0)
    0x29, 0xFF,        //   Usage Maximum (255)
    0x81, 0x00,        //   Input (Data,Array)     키 6개
    0xC0,              // End Collection
};

static esp_hid_raw_report_map_t s_report_maps[] = {
    {.data = s_report_map, .len = sizeof(s_report_map)},
};

/* 연결되어 있지 않고 광고도 꺼져 있으면 다시 광고를 시작한다 */
static void ensure_advertising(void)
{
    if (s_hid_dev == NULL || esp_hidd_dev_connected(s_hid_dev) || ble_gap_adv_active()) {
        return;
    }
    esp_err_t err = esp_hid_ble_gap_adv_start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "광고 시작 실패: %d", err);
    }
}

static void adv_check_timer_cb(void *arg)
{
    ensure_advertising();
}

static void hidd_event_callback(void *handler_args, esp_event_base_t base, int32_t id, void *event_data)
{
    esp_hidd_event_data_t *param = (esp_hidd_event_data_t *)event_data;

    switch ((esp_hidd_event_t)id) {
    case ESP_HIDD_START_EVENT:
        ESP_LOGI(TAG, "시작됨, 페어링 대기(광고) 시작");
        ensure_advertising();
        break;
    case ESP_HIDD_CONNECT_EVENT:
        /* 입력 전송은 암호화 연결이 맺어진 뒤(ble_hid_task_start_up)부터 허용한다 */
        ESP_LOGI(TAG, "상대 기기 연결됨");
        break;
    case ESP_HIDD_DISCONNECT_EVENT:
        ESP_LOGI(TAG, "상대 기기 연결 끊김, 다시 광고 시작");
        s_connected = false;
        ensure_advertising();
        break;
    case ESP_HIDD_OUTPUT_EVENT:
        /* 상대 기기가 보내는 LED 상태 (Caps Lock 등). 아직 키보드로 전달하지 않는다. */
        if (param->output.length > 0) {
            ESP_LOGI(TAG, "LED 상태: 0x%02x", param->output.data[0]);
        }
        break;
    default:
        break;
    }
}

/*
 * esp_hid_gap.c(예제에서 가져온 파일)가 암호화 연결이 맺어졌을 때 부르는 함수.
 * 예제에서는 데모 태스크를 시작하지만, 여기서는 USB 입력이 올 때만 보내므로 할 일이 없다.
 */
void ble_hid_task_start_up(void)
{
    ESP_LOGI(TAG, "암호화 연결 완료, 입력 전송 시작");
    s_connected = true;
}

static void nimble_host_task(void *param)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_store_config_init(void);

esp_err_t ble_kbd_start(const char *device_name)
{
    esp_err_t err = esp_hid_gap_init(HID_DEV_MODE);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_hid_ble_gap_adv_init(ESP_HID_APPEARANCE_KEYBOARD, device_name);
    if (err != ESP_OK) {
        return err;
    }

    /*
     * 예제 기본값은 "기기 화면에 표시된 번호를 입력"하는 페어링이다.
     * 이 보드에는 번호를 보여 줄 화면이 아직 없으므로 번호 없는 페어링(Just Works)으로 바꾼다.
     */
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_mitm = 0;

    const esp_hid_device_config_t config = {
        .vendor_id = 0x16C0,
        .product_id = 0x05DF,
        .version = 0x0100,
        .device_name = device_name,
        .manufacturer_name = "odditlab",
        .serial_number = "0001",
        .report_maps = s_report_maps,
        .report_maps_len = 1,
    };
    err = esp_hidd_dev_init(&config, ESP_HID_TRANSPORT_BLE, hidd_event_callback, &s_hid_dev);
    if (err != ESP_OK) {
        return err;
    }

    ble_store_config_init();
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    err = esp_nimble_enable(nimble_host_task);
    if (err != ESP_OK) {
        return err;
    }

    const esp_timer_create_args_t timer_args = {
        .callback = adv_check_timer_cb,
        .name = "adv_check",
    };
    esp_timer_handle_t timer;
    err = esp_timer_create(&timer_args, &timer);
    if (err != ESP_OK) {
        return err;
    }
    return esp_timer_start_periodic(timer, ADV_CHECK_PERIOD_US);
}

bool ble_kbd_connected(void)
{
    return s_connected;
}

esp_err_t ble_kbd_send_report(const uint8_t *report)
{
    if (!s_connected || !s_hid_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t buffer[BLE_KBD_REPORT_LEN];
    memcpy(buffer, report, sizeof(buffer));
    return esp_hidd_dev_input_set(s_hid_dev, 0, REPORT_ID_KEYBOARD, buffer, sizeof(buffer));
}
