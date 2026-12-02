#include "status_led.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "led_strip.h"

#include "ble_kbd.h"

/* 보드의 RGB LED(WS2812)가 연결된 핀. ESP32-S3 DevKitC 계열 호환 보드의 일반적인 값이다. */
#define LED_GPIO 48
#define LED_BRIGHTNESS 16
#define TICK_MS 100
#define BLINK_HALF_PERIOD_TICKS 4
/* 알림 깜빡임: 켜짐, 꺼짐, 켜짐, 꺼짐 */
#define FLASH_TICKS 4

typedef struct {
    uint8_t r, g, b;
} color_t;

static const char *TAG = "status_led";

static const color_t SLOT_COLORS[BLE_KBD_SLOT_COUNT] = {
    {0, 0, LED_BRIGHTNESS},               /* 슬롯 1: 파랑 */
    {0, LED_BRIGHTNESS, 0},               /* 슬롯 2: 초록 */
    {LED_BRIGHTNESS, 0, LED_BRIGHTNESS},  /* 슬롯 3: 보라 */
};

static led_strip_handle_t s_strip;
/* 남은 알림 깜빡임 틱. 다른 태스크가 채우고 LED 태스크가 줄인다. */
static atomic_int s_flash_ticks;

static void led_task(void *arg)
{
    uint32_t tick = 0;
    while (true) {
        const color_t color = SLOT_COLORS[ble_kbd_slot()];
        const bool blink_on = (tick / BLINK_HALF_PERIOD_TICKS) % 2 == 0;
        /* 읽은 값과 줄인 값이 어긋나지 않게, 줄이면서 돌려받은 값으로 켜고 끈다 */
        const int flash = atomic_load(&s_flash_ticks) > 0 ? atomic_fetch_sub(&s_flash_ticks, 1) : 0;

        if (flash > 0) {
            /* 알림이 슬롯 표시보다 먼저다 */
            if (flash % 2 == 0) {
                led_strip_set_pixel(s_strip, 0, LED_BRIGHTNESS, LED_BRIGHTNESS, LED_BRIGHTNESS);
                led_strip_refresh(s_strip);
            } else {
                led_strip_clear(s_strip);
            }
        } else if (ble_kbd_connected() || blink_on) {
            led_strip_set_pixel(s_strip, 0, color.r, color.g, color.b);
            led_strip_refresh(s_strip);
        } else {
            led_strip_clear(s_strip);
        }
        tick++;
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
}

esp_err_t status_led_start(void)
{
    const led_strip_config_t strip_config = {
        .strip_gpio_num = LED_GPIO,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    const led_strip_rmt_config_t rmt_config = {
        .resolution_hz = 10 * 1000 * 1000,
    };
    esp_err_t err = led_strip_new_rmt_device(&strip_config, &rmt_config, &s_strip);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "LED 초기화 실패: %s", esp_err_to_name(err));
        return err;
    }
    if (xTaskCreate(led_task, "status_led", 3072, NULL, 2, NULL) != pdTRUE) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void status_led_flash(void)
{
    atomic_store(&s_flash_ticks, FLASH_TICKS);
}
