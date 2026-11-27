#pragma once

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
