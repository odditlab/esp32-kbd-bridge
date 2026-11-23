/*
 * esp32-kbd-bridge: USB 키보드 입력을 블루투스 키보드 입력으로 그대로 전달한다.
 *
 *   USB 키보드 ──> usb_kbd ──(8바이트 리포트)──> ble_kbd ──> 상대 기기
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "ble_kbd.h"
#include "usb_kbd.h"

_Static_assert(USB_KBD_REPORT_LEN == BLE_KBD_REPORT_LEN, "USB와 BLE 리포트 길이가 같아야 한다");

#define DEVICE_NAME "KBD Bridge"

static const char *TAG = "bridge";

/* 전송이 실패했을 때 다시 시도하는 횟수와 간격 */
#define SEND_RETRIES 3
#define SEND_RETRY_DELAY_MS 10

static void on_usb_report(const uint8_t *report)
{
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

void app_main(void)
{
    /* 블루투스 페어링 정보가 NVS에 저장된다 */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    ESP_ERROR_CHECK(ble_kbd_start(DEVICE_NAME));
    ESP_ERROR_CHECK(usb_kbd_start(on_usb_report));
    ESP_LOGI(TAG, "준비됨: 블루투스 이름 \"%s\"", DEVICE_NAME);
}
