#include "slot_config.h"

#include <stdint.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#include "ble_kbd.h"

#define NVS_NAMESPACE "bridge"
#define NVS_KEY_TYPES "types"
#define NVS_KEY_PAIRED "in_use"
#define NVS_KEY_MANUAL "type_manual"

static const char *TAG = "slot_config";

/*
 * 슬롯별 기기 종류. USB 태스크가 읽고 LVGL 태스크가 쓴다.
 * 한 바이트씩 읽고 쓰므로 잠금 없이 둔다.
 */
static volatile uint8_t s_types[BLE_KBD_SLOT_COUNT];
/* 슬롯에 기기가 등록된 적이 있는지 (0 또는 1). LVGL 태스크와 버튼 태스크가 쓴다. */
static volatile uint8_t s_paired[BLE_KBD_SLOT_COUNT];

/*
 * 사용자가 설정 화면에서 기기 종류를 직접 골랐는지 (0 또는 1). 1이면 자동으로 바꾸지 않는다.
 * LVGL 태스크와 버튼 태스크가 쓰고 블루투스 태스크가 읽는다.
 */
static volatile uint8_t s_manual[BLE_KBD_SLOT_COUNT];

/*
 * 기기 종류를 바꾸는 두 길(사용자가 고름, 자동으로 고름)이 서로 끼어들지 않게 한다.
 * 없으면 "직접 골랐는지" 확인과 저장 사이에 다른 태스크가 들어와 사용자가 고른 값을 덮어쓸 수 있다.
 */
static SemaphoreHandle_t s_type_lock;

static void save_paired(void);
static esp_err_t save_blob(const char *key, const volatile uint8_t *values);

static bool valid_slot(int slot)
{
    return slot >= 0 && slot < BLE_KBD_SLOT_COUNT;
}

void slot_config_load(void)
{
    uint8_t stored[BLE_KBD_SLOT_COUNT] = {0};
    size_t length = sizeof(stored);
    nvs_handle_t nvs;

    if (s_type_lock == NULL) {
        s_type_lock = xSemaphoreCreateMutex();
    }
    /*
     * 처음 켠 보드에는 저장 공간(네임스페이스)이 아직 없어 열리지 않는다. 그때도 아래의 기본값 기록은 남겨야 한다.
     * 남기지 않으면 다음에 켰을 때 "예전 펌웨어에서 넘어온 경우"로 보고, 자동으로 고른 종류를 직접 고른 것으로 잘못 굳힌다.
     */
    const bool opened = nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK;
    if (opened && nvs_get_blob(nvs, NVS_KEY_TYPES, stored, &length) == ESP_OK && length == sizeof(stored)) {
        for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
            s_types[i] = stored[i] < DEVICE_TYPE_COUNT ? stored[i] : DEVICE_TYPE_WINDOWS;
        }
    }
    length = sizeof(stored);
    const bool has_record =
        opened && nvs_get_blob(nvs, NVS_KEY_PAIRED, stored, &length) == ESP_OK && length == sizeof(stored);
    if (has_record) {
        for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
            s_paired[i] = stored[i] ? 1 : 0;
        }
    }
    length = sizeof(stored);
    const bool has_manual =
        opened && nvs_get_blob(nvs, NVS_KEY_MANUAL, stored, &length) == ESP_OK && length == sizeof(stored);
    if (has_manual) {
        for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
            s_manual[i] = stored[i] ? 1 : 0;
        }
    }
    if (opened) {
        nvs_close(nvs);
    }

    /*
     * 자동 선택이 생기기 전의 펌웨어에서 넘어온 경우(기록이 아예 없음): 기기 종류를 기본값이 아닌 것으로
     * 바꿔 둔 슬롯은 사용자가 직접 고른 것이므로 그대로 둔다. 기본값(Win)인 슬롯은 고른 것인지 알 수 없어
     * 자동으로 고르게 한다. 한 번만 하도록 결과를 저장한다.
     */
    if (!has_manual) {
        for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
            s_manual[i] = s_types[i] != DEVICE_TYPE_WINDOWS ? 1 : 0;
        }
        save_blob(NVS_KEY_MANUAL, s_manual);
    }

    /*
     * 사용 기록이 생기기 전의 펌웨어에서 넘어온 경우(기록이 아예 없음): 어느 슬롯에 기기가 등록돼 있는지
     * 블루투스 스택에서 알아낼 수 없다. 기기 종류를 기본값이 아닌 것으로 바꿔 둔 슬롯은 쓰고 있는 것으로 본다.
     * 기본값(Win)인 슬롯은 한 번 연결되면 기록된다. 한 번만 하도록 결과를 저장한다.
     */
    if (!has_record) {
        for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
            s_paired[i] = s_types[i] != DEVICE_TYPE_WINDOWS ? 1 : 0;
        }
        save_paired();
    }
}

device_type_t slot_config_type(int slot)
{
    return valid_slot(slot) ? (device_type_t)s_types[slot] : DEVICE_TYPE_WINDOWS;
}

/* 슬롯마다 한 바이트인 값을 NVS에 저장한다 */
static esp_err_t save_blob(const char *key, const volatile uint8_t *values)
{
    uint8_t stored[BLE_KBD_SLOT_COUNT];
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        stored[i] = values[i];
    }
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_blob(nvs, key, stored, sizeof(stored));
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    return err;
}

/* 기기 종류를 바꾸고 저장한다. 이미 그 종류면 저장하지 않는다. */
static esp_err_t store_type(int slot, device_type_t type, const char *how)
{
    if (s_types[slot] == (uint8_t)type) {
        return ESP_OK;
    }
    s_types[slot] = (uint8_t)type;
    const esp_err_t err = save_blob(NVS_KEY_TYPES, s_types);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "기기 종류 저장 실패: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "슬롯 %d 기기 종류: %s (%s)", slot + 1, device_type_name(type), how);
    }
    return err;
}

static void lock_types(void)
{
    if (s_type_lock != NULL) {
        xSemaphoreTake(s_type_lock, portMAX_DELAY);
    }
}

static void unlock_types(void)
{
    if (s_type_lock != NULL) {
        xSemaphoreGive(s_type_lock);
    }
}

esp_err_t slot_config_set_type(int slot, device_type_t type)
{
    if (!valid_slot(slot) || (unsigned)type >= DEVICE_TYPE_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    lock_types();
    /* 이미 선택된 종류를 다시 눌러도 "직접 골랐다"는 뜻이다. 자동으로 바꾸지 않게 기록한다. */
    if (!s_manual[slot]) {
        s_manual[slot] = 1;
        const esp_err_t err = save_blob(NVS_KEY_MANUAL, s_manual);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "직접 고른 기록 저장 실패: %s", esp_err_to_name(err));
        }
    }
    const esp_err_t err = store_type(slot, type, "직접 고름");
    unlock_types();
    return err;
}

bool slot_config_type_is_auto(int slot)
{
    return valid_slot(slot) && s_manual[slot] == 0;
}

esp_err_t slot_config_set_detected_type(int slot, device_type_t type)
{
    if (!valid_slot(slot) || (unsigned)type >= DEVICE_TYPE_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    lock_types();
    const esp_err_t err = s_manual[slot] ? ESP_ERR_NOT_ALLOWED : store_type(slot, type, "자동");
    unlock_types();
    return err;
}

static void save_paired(void)
{
    const esp_err_t err = save_blob(NVS_KEY_PAIRED, s_paired);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "등록 기록 저장 실패: %s", esp_err_to_name(err));
    }
}

bool slot_config_is_paired(int slot)
{
    return valid_slot(slot) && s_paired[slot] != 0;
}

void slot_config_mark_paired(int slot)
{
    if (!valid_slot(slot) || s_paired[slot]) {
        return;
    }
    s_paired[slot] = 1;
    save_paired();
}

void slot_config_clear_slot(int slot)
{
    if (!valid_slot(slot)) {
        return;
    }
    lock_types();
    s_paired[slot] = 0;
    s_manual[slot] = 0;
    s_types[slot] = DEVICE_TYPE_WINDOWS;
    save_paired();
    esp_err_t err = save_blob(NVS_KEY_MANUAL, s_manual);
    if (err == ESP_OK) {
        err = save_blob(NVS_KEY_TYPES, s_types);
    }
    unlock_types();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "슬롯 %d 초기화 저장 실패: %s", slot + 1, esp_err_to_name(err));
    }
}

void slot_config_clear_paired(void)
{
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        s_paired[i] = 0;
        s_manual[i] = 0;
    }
    save_paired();
    const esp_err_t err = save_blob(NVS_KEY_MANUAL, s_manual);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "직접 고른 기록 저장 실패: %s", esp_err_to_name(err));
    }
}
