#include "host_typer.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_log.h"

#include "ble_kbd.h"
#include "keystroke.h"

/*
 * 리포트 하나를 보낸 뒤 다음 리포트까지 기다리는 시간.
 * 상대 기기는 연결 간격마다 한 번씩 데이터를 받아 간다. 누름과 뗌이 같은 차례에 한꺼번에 가면
 * 누른 시간이 0이 되어 상대 기기가 단축키를 놓칠 수 있다. 그래서 연결 간격보다 길게 기다려,
 * 리포트마다 다른 차례에 가게 한다.
 */
#define STEP_MARGIN_MS 10
#define STEP_MIN_MS 20
#define STEP_MAX_MS 120
/* Win+R을 누른 뒤 실행 창이 뜨고 입력을 받을 때까지 기다리는 시간 */
#define RUN_DIALOG_WAIT_MS 800
#define SEND_RETRIES 3
#define SEND_RETRY_DELAY_MS 10
#define RELEASE_RETRY_DELAY_MS 50
#define TASK_STACK_SIZE 4096

static const char *TAG = "host_typer";

/* 지금 보내는 중인지. 한 번에 하나만 보낸다. */
static atomic_bool s_busy;
/* 이번 입력에서 리포트 사이에 기다리는 시간 */
static uint32_t s_step_ms = STEP_MIN_MS;
/* 입력을 시작한 슬롯. 도중에 슬롯이 바뀌면 나머지를 다른 기기에 치지 않도록 멈춘다. */
static int s_slot;

static esp_err_t send(uint8_t modifier, uint8_t key)
{
    const uint8_t report[BLE_KBD_REPORT_LEN] = {modifier, 0, key};
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < SEND_RETRIES; attempt++) {
        err = ble_kbd_send_report(report);
        if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(SEND_RETRY_DELAY_MS));
    }
    return err;
}

/* 키 하나를 눌렀다 뗀다. 떼는 리포트는 누르기가 실패해도 보낸다: 키가 눌린 채로 남으면 안 된다. */
static esp_err_t tap(uint8_t modifier, uint8_t key)
{
    if (ble_kbd_slot() != s_slot) {
        return ESP_ERR_INVALID_STATE;
    }
    const esp_err_t pressed = send(modifier, key);
    vTaskDelay(pdMS_TO_TICKS(s_step_ms));
    const esp_err_t released = send(0, 0);
    vTaskDelay(pdMS_TO_TICKS(s_step_ms));
    return pressed != ESP_OK ? pressed : released;
}

static esp_err_t type_text(const char *text)
{
    for (const char *p = text; *p != '\0'; p++) {
        uint8_t modifier;
        uint8_t key;
        if (!keystroke_for_char(*p, &modifier, &key)) {
            return ESP_ERR_INVALID_ARG;
        }
        /*
         * 상대 기기의 Caps Lock이 켜져 있으면 영문자의 대소문자가 뒤집힌다. 주소는 대소문자를 가리므로
         * (예: README.md) 영문자에 한해 Shift를 반대로 눌러 바로잡는다.
         */
        const bool is_letter = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z');
        if (is_letter && ble_kbd_caps_lock_on()) {
            modifier ^= KEYSTROKE_MOD_LEFT_SHIFT;
        }
        ESP_RETURN_ON_ERROR(tap(modifier, key), TAG, "글자 전송 실패");
    }
    return ESP_OK;
}

static void open_url_task(void *arg)
{
    const char *url = arg;

    const uint32_t interval_ms = ble_kbd_conn_interval_ms();
    s_step_ms = interval_ms + STEP_MARGIN_MS;
    s_step_ms = s_step_ms < STEP_MIN_MS ? STEP_MIN_MS : (s_step_ms > STEP_MAX_MS ? STEP_MAX_MS : s_step_ms);
    ESP_LOGI(TAG, "입력 시작: 연결 간격 %dms, 리포트 간격 %dms", (int)interval_ms, (int)s_step_ms);

    /* Win 키를 먼저 누르고, 그 상태에서 R을 누른다. 사람이 누르는 순서와 같다. */
    esp_err_t err = ble_kbd_slot() == s_slot ? send(KEYSTROKE_MOD_LEFT_GUI, 0) : ESP_ERR_INVALID_STATE;
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(s_step_ms));
        err = tap(KEYSTROKE_MOD_LEFT_GUI, KEYSTROKE_KEY_R);
    }
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(RUN_DIALOG_WAIT_MS));
        err = type_text(url);
    }
    if (err == ESP_OK) {
        err = tap(0, KEYSTROKE_KEY_ENTER);
    }
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "주소를 보냄 (%d글자)", (int)strlen(url));
    } else {
        ESP_LOGW(TAG, "주소 전송 중단: %s", esp_err_to_name(err));
        /* 떼는 리포트가 실패해서 멈춘 경우에 대비해 한 번 더 뗀다. 같은 슬롯일 때만 보낸다. */
        if (ble_kbd_slot() == s_slot) {
            vTaskDelay(pdMS_TO_TICKS(RELEASE_RETRY_DELAY_MS));
            send(0, 0);
        }
    }
    atomic_store(&s_busy, false);
    vTaskDelete(NULL);
}

esp_err_t host_typer_open_url_on_windows(const char *url)
{
    if (url == NULL || !keystroke_can_type(url)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!ble_kbd_connected() || atomic_exchange(&s_busy, true)) {
        return ESP_ERR_INVALID_STATE;
    }
    s_slot = ble_kbd_slot();
    if (xTaskCreate(open_url_task, "host_typer", TASK_STACK_SIZE, (void *)url, 3, NULL) != pdTRUE) {
        atomic_store(&s_busy, false);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
