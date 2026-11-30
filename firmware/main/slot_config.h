#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "keymap.h"

/**
 * 슬롯마다 지정한 상대 기기의 종류를 NVS에서 읽어 온다. nvs_flash_init() 뒤에 한 번 부른다.
 * 저장된 값이 없으면 모든 슬롯이 윈도우(변환 없음)이고, 처음 연결될 때 상대 기기를 보고 자동으로 고른다.
 */
void slot_config_load(void);

/** 슬롯의 기기 종류. 범위를 벗어난 슬롯은 윈도우로 본다. 어느 태스크에서 불러도 된다. */
device_type_t slot_config_type(int slot);

/**
 * 사용자가 설정 화면에서 고른 기기 종류로 바꾸고 NVS에 저장한다. 저장에 실패해도 전원을 끄기 전까지는 바뀐 값을 쓴다.
 * 이 뒤로 그 슬롯은 자동으로 고르지 않는다 (페어링을 모두 지울 때까지).
 */
esp_err_t slot_config_set_type(int slot, device_type_t type);

/** 슬롯의 기기 종류를 자동으로 골라도 되는지: 사용자가 직접 고른 적이 없으면 true. 어느 태스크에서 불러도 된다. */
bool slot_config_type_is_auto(int slot);

/**
 * 상대 기기를 보고 짐작한 종류로 바꾸고 NVS에 저장한다.
 * 사용자가 직접 고른 슬롯이면 아무것도 하지 않고 ESP_ERR_NOT_ALLOWED를 돌려준다.
 */
esp_err_t slot_config_set_detected_type(int slot, device_type_t type);

/**
 * 슬롯을 쓰고 있는지: 그 슬롯에서 연결이 맺어졌거나 설정 화면에서 기기 종류를 골랐으면 true.
 * 블루투스 스택은 등록 정보를 슬롯별로 알려 주지 않아서 따로 기록한다.
 */
bool slot_config_is_paired(int slot);

/** 슬롯을 쓰고 있음을 기록한다. 이미 기록돼 있으면 아무것도 하지 않는다. */
void slot_config_mark_paired(int slot);

/** 한 슬롯을 처음 상태로 되돌린다: 등록 기록을 지우고, 기기 종류를 기본값으로 돌려 다시 자동으로 고르게 한다. */
void slot_config_clear_slot(int slot);

/** 모든 슬롯의 등록 기록을 지우고, 기기 종류를 다시 자동으로 고르게 한다 (BOOT 버튼을 길게 눌러 페어링을 지웠을 때). */
void slot_config_clear_paired(void);

