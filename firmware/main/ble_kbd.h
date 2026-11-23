#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* 블루투스로 내보내는 키보드 입력 리포트의 길이: 조합키 1 + 예약 1 + 키 6 */
#define BLE_KBD_REPORT_LEN 8

/** 블루투스 키보드를 시작하고 페어링 가능한 상태(광고)로 만든다. */
esp_err_t ble_kbd_start(const char *device_name);

/** 상대 기기와 연결되어 있는지. */
bool ble_kbd_connected(void);

/**
 * 키보드 입력 리포트를 상대 기기로 보낸다.
 * 연결되어 있지 않으면 ESP_ERR_INVALID_STATE를 돌려준다.
 */
esp_err_t ble_kbd_send_report(const uint8_t *report);
