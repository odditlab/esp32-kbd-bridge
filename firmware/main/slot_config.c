#include "slot_config.h"

#include <stdint.h>
#include "esp_log.h"
#include "nvs.h"

#include "ble_kbd.h"

#define NVS_NAMESPACE "bridge"
#define NVS_KEY_TYPES "types"

static const char *TAG = "slot_config";

/*
 * 슬롯별 기기 종류. USB 태스크가 읽고 LVGL 태스크가 쓴다.
 * 한 바이트씩 읽고 쓰므로 잠금 없이 둔다.
 */
static volatile uint8_t s_types[BLE_KBD_SLOT_COUNT];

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
    nvs_close(nvs);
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
