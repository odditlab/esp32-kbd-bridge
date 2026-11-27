#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "keymap.h"

/**
 * 슬롯마다 지정한 상대 기기의 종류를 NVS에서 읽어 온다. nvs_flash_init() 뒤에 한 번 부른다.
 * 저장된 값이 없으면 모든 슬롯이 윈도우(변환 없음)다.
 */
void slot_config_load(void);

/** 슬롯의 기기 종류. 범위를 벗어난 슬롯은 윈도우로 본다. 어느 태스크에서 불러도 된다. */
device_type_t slot_config_type(int slot);

/** 슬롯의 기기 종류를 바꾸고 NVS에 저장한다. 저장에 실패해도 전원을 끄기 전까지는 바뀐 값을 쓴다. */
esp_err_t slot_config_set_type(int slot, device_type_t type);

/**
 * 슬롯을 쓰고 있는지: 그 슬롯에서 연결이 맺어졌거나 설정 화면에서 기기 종류를 골랐으면 true.
 * 블루투스 스택은 등록 정보를 슬롯별로 알려 주지 않아서 따로 기록한다.
 */
bool slot_config_is_paired(int slot);

/** 슬롯을 쓰고 있음을 기록한다. 이미 기록돼 있으면 아무것도 하지 않는다. */
void slot_config_mark_paired(int slot);

/** 모든 슬롯의 등록 기록을 지운다 (BOOT 버튼을 길게 눌러 페어링을 지웠을 때). */
void slot_config_clear_paired(void);

