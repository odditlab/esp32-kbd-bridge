#include "mouse_relay.h"

#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "ble_kbd.h"

/* 보내는 간격. FreeRTOS 틱(10ms) 하나로, 초당 최대 100번이다. */
#define SEND_PERIOD_TICKS 1

static const char *TAG = "mouse_relay";

/* 아직 보내지 않은 입력. s_lock으로 보호한다. */
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static int32_t s_dx;
static int32_t s_dy;
static int32_t s_wheel;
static int32_t s_pan;
static uint8_t s_buttons;

static int32_t clamp(int32_t value, int32_t low, int32_t high)
{
    return value < low ? low : (value > high ? high : value);
}

void mouse_relay_push(const hid_mouse_event_t *event)
{
    portENTER_CRITICAL(&s_lock);
    s_dx += event->dx;
    s_dy += event->dy;
    s_wheel += event->wheel;
    s_pan += event->pan;
    s_buttons = event->buttons;
    portEXIT_CRITICAL(&s_lock);
}

static void relay_task(void *arg)
{
    uint8_t sent_buttons = 0;
    TickType_t last_wake = xTaskGetTickCount();

    while (true) {
        vTaskDelayUntil(&last_wake, SEND_PERIOD_TICKS);

        portENTER_CRITICAL(&s_lock);
        const int16_t dx = (int16_t)clamp(s_dx, -INT16_MAX, INT16_MAX);
        const int16_t dy = (int16_t)clamp(s_dy, -INT16_MAX, INT16_MAX);
        const int8_t wheel = (int8_t)clamp(s_wheel, -INT8_MAX, INT8_MAX);
        const int8_t pan = (int8_t)clamp(s_pan, -INT8_MAX, INT8_MAX);
        const uint8_t buttons = s_buttons;
        portEXIT_CRITICAL(&s_lock);

        if (dx == 0 && dy == 0 && wheel == 0 && pan == 0 && buttons == sent_buttons) {
            continue;
        }

        const esp_err_t err = ble_kbd_send_mouse(buttons, dx, dy, wheel, pan);
        if (err == ESP_OK) {
            /* 보낸 만큼만 뺀다. 보내는 사이에 새로 들어온 이동량은 남는다. */
            portENTER_CRITICAL(&s_lock);
            s_dx -= dx;
            s_dy -= dy;
            s_wheel -= wheel;
            s_pan -= pan;
            portEXIT_CRITICAL(&s_lock);
            sent_buttons = buttons;
        } else if (err != ESP_ERR_NO_MEM) {
            /*
             * 연결이 없거나 상대 기기가 아직 받을 준비가 안 됐다.
             * 쌓아 두면 나중에 한꺼번에 나가 포인터가 튀므로 버린다.
             */
            portENTER_CRITICAL(&s_lock);
            s_dx = 0;
            s_dy = 0;
            s_wheel = 0;
            s_pan = 0;
            portEXIT_CRITICAL(&s_lock);
            sent_buttons = 0;
        }
        /* 버퍼 부족(NO_MEM)은 잠깐이면 풀리므로 이동량을 그대로 두고 다음 차례에 다시 보낸다 */
    }
}

esp_err_t mouse_relay_start(void)
{
    if (xTaskCreate(relay_task, "mouse_relay", 4096, NULL, 4, NULL) != pdTRUE) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "마우스 전달 시작");
    return ESP_OK;
}
