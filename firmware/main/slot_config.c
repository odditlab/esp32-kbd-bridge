#include "slot_config.h"

#include <stdint.h>
#include "esp_log.h"
#include "nvs.h"

#include "ble_kbd.h"

#define NVS_NAMESPACE "bridge"
#define NVS_KEY_TYPES "types"
#define NVS_KEY_PAIRED "in_use"

static const char *TAG = "slot_config";

/*
 * 슬롯별 기기 종류. USB 태스크가 읽고 LVGL 태스크가 쓴다.
 * 한 바이트씩 읽고 쓰므로 잠금 없이 둔다.
 */
static volatile uint8_t s_types[BLE_KBD_SLOT_COUNT];
/* 슬롯에 기기가 등록된 적이 있는지 (0 또는 1). LVGL 태스크와 버튼 태스크가 쓴다. */
static volatile uint8_t s_paired[BLE_KBD_SLOT_COUNT];

static void save_paired(void);

static bool valid_slot(int slot)
{
    return slot >= 0 && slot < BLE_KBD_SLOT_COUNT;
}

void slot_config_load(void)
{
    uint8_t stored[BLE_KBD_SLOT_COUNT] = {0};
    size_t length = sizeof(stored);
    nvs_handle_t nvs;

    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return;
    }
    if (nvs_get_blob(nvs, NVS_KEY_TYPES, stored, &length) == ESP_OK && length == sizeof(stored)) {
        for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
            s_types[i] = stored[i] < DEVICE_TYPE_COUNT ? stored[i] : DEVICE_TYPE_WINDOWS;
        }
    }
    length = sizeof(stored);
    const bool has_record = nvs_get_blob(nvs, NVS_KEY_PAIRED, stored, &length) == ESP_OK && length == sizeof(stored);
    if (has_record) {
        for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
            s_paired[i] = stored[i] ? 1 : 0;
        }
    }
    nvs_close(nvs);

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

esp_err_t slot_config_set_type(int slot, device_type_t type)
{
    if (!valid_slot(slot) || (unsigned)type >= DEVICE_TYPE_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_types[slot] == (uint8_t)type) {
        return ESP_OK; /* 이미 선택된 종류를 다시 누른 경우. 저장하지 않는다. */
    }
    s_types[slot] = (uint8_t)type;

    uint8_t stored[BLE_KBD_SLOT_COUNT];
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        stored[i] = s_types[i];
    }
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_blob(nvs, NVS_KEY_TYPES, stored, sizeof(stored));
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "기기 종류 저장 실패: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "슬롯 %d 기기 종류: %s", slot + 1, device_type_name(type));
    }
    return err;
}

static void save_paired(void)
{
    uint8_t stored[BLE_KBD_SLOT_COUNT];
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        stored[i] = s_paired[i];
    }
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_blob(nvs, NVS_KEY_PAIRED, stored, sizeof(stored));
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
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

void slot_config_clear_paired(void)
{
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        s_paired[i] = 0;
    }
    save_paired();
}
