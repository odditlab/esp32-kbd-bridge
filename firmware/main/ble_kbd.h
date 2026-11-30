#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#include "host_probe.h"

/* 블루투스로 내보내는 키보드 입력 리포트의 길이: 조합키 1 + 예약 1 + 키 6 */
#define BLE_KBD_REPORT_LEN 8

/* 기기를 등록할 수 있는 슬롯 수. 슬롯마다 블루투스 주소가 달라 서로 다른 키보드로 보인다. */
#define BLE_KBD_SLOT_COUNT 3

/**
 * 상대 기기가 알려 준 키보드 표시등 상태가 바뀔 때 불린다.
 * leds는 HID 표시등 비트다: 0x01 Num Lock, 0x02 Caps Lock, 0x04 Scroll Lock.
 * 연결이 끊기면 0으로 불린다. 블루투스 태스크에서 불리므로 오래 걸리는 일을 하면 안 된다.
 */
typedef void (*ble_kbd_leds_cb_t)(uint8_t leds);

/** 표시등 상태를 받을 콜백을 정한다. ble_kbd_start() 전에 부른다. */
void ble_kbd_set_leds_callback(ble_kbd_leds_cb_t callback);

/** 그 슬롯에 연결된 상대 기기가 어떤 기기인지 물어볼지. 블루투스 태스크에서 불린다. */
typedef bool (*ble_kbd_host_info_wanted_cb_t)(int slot);

/**
 * 암호화 연결이 맺어질 때마다 wanted(slot)를 불러, true면 상대 기기의 정보를 읽어 on_info로 알려 준다.
 * 두 콜백 모두 블루투스 태스크에서 불리므로 오래 걸리는 일을 하면 안 된다. ble_kbd_start() 전에 부른다.
 */
void ble_kbd_set_host_info_callbacks(ble_kbd_host_info_wanted_cb_t wanted, host_probe_done_cb_t on_info);

/** 블루투스 키보드를 시작하고, 주어진 슬롯(0부터)에서 페어링 가능한 상태(광고)로 만든다. */
esp_err_t ble_kbd_start(const char *device_name, int slot);

/** 암호화 연결까지 끝나 입력을 보낼 수 있는 상태인지. */
bool ble_kbd_connected(void);

/** 상대 기기와 연결이 맺어져 있는지. 암호화가 끝나기 전에도 true다. */
bool ble_kbd_link_up(void);

/** 현재 슬롯 (0부터). */
int ble_kbd_slot(void);

/**
 * 다른 슬롯으로 바꾼다. 현재 연결을 끊고 그 슬롯의 주소로 광고를 시작한다.
 * 그 슬롯에 페어링된 기기가 있으면 그 기기가 다시 연결해 온다.
 * 한 번에 한 태스크에서만 불러야 한다.
 */
esp_err_t ble_kbd_switch_slot(int slot);

/**
 * 한 슬롯의 페어링 정보만 지운다. 그 슬롯에 연결돼 있으면 끊고, 지운 뒤 그 슬롯에서 다시 페어링을 기다린다.
 * 상대 기기에서도 등록을 지워야 다시 페어링할 수 있다.
 * 그 슬롯에 어떤 기기가 등록됐는지 기록이 없거나(이 기능이 생긴 뒤로 연결된 적이 없음) 그 기기의 등록 정보가
 * 없으면 ESP_ERR_NOT_FOUND를 돌려준다. 연결을 끊지 못하면 ESP_ERR_TIMEOUT, 지우다 실패하면 ESP_FAIL이다.
 * ble_kbd_switch_slot()과 같은 태스크에서 불러야 한다.
 */
esp_err_t ble_kbd_forget_slot(int slot);

/** 모든 슬롯의 페어링 정보를 지운다. 상대 기기에서도 등록을 지워야 다시 페어링할 수 있다. */
esp_err_t ble_kbd_forget_all(void);

/** 상대 기기의 Caps Lock이 켜져 있으면 true. 상대 기기가 알려 준 표시등 상태로 판단한다. */
bool ble_kbd_caps_lock_on(void);

/**
 * 지금 연결의 통신 간격(ms). 상대 기기는 이 간격마다 한 번씩 데이터를 받아 간다.
 * 연결돼 있지 않으면 0.
 */
uint32_t ble_kbd_conn_interval_ms(void);

/**
 * 키보드 입력 리포트를 상대 기기로 보낸다.
 * 연결되어 있지 않으면 ESP_ERR_INVALID_STATE를 돌려준다.
 */
esp_err_t ble_kbd_send_report(const uint8_t *report);

/**
 * 마우스 입력을 상대 기기로 보낸다.
 * buttons: 비트 0 = 왼쪽, 1 = 오른쪽, 2 = 가운데, 3 = 뒤로, 4 = 앞으로. dx, dy, wheel, pan은 상대 이동량.
 * pan은 가로 스크롤이고 양수가 오른쪽이다.
 * 연결되어 있지 않으면 ESP_ERR_INVALID_STATE, 전송 버퍼가 모자라면 ESP_ERR_NO_MEM.
 */
esp_err_t ble_kbd_send_mouse(uint8_t buttons, int16_t dx, int16_t dy, int8_t wheel, int8_t pan);
