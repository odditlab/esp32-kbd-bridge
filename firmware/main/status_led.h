#pragma once

#include "esp_err.h"

/**
 * 보드의 RGB LED로 현재 슬롯과 연결 상태를 보여 주는 태스크를 시작한다.
 *   슬롯 1 = 파랑, 슬롯 2 = 초록, 슬롯 3 = 보라
 *   연결됨 = 계속 켜짐, 연결 대기 = 깜빡임
 */
esp_err_t status_led_start(void);

/** LED를 흰색으로 두 번 짧게 깜빡인다. 화면 없이 한 조작(기기 종류 선택, 슬롯 지우기)이 끝났음을 알린다. 어느 태스크에서 불러도 된다. */
void status_led_flash(void);
