#pragma once

#include <stdint.h>
#include "esp_err.h"

/** 화면 크기 (가로로 눕힌 방향) */
#define DISPLAY_WIDTH 480
#define DISPLAY_HEIGHT 320

/**
 * 화면(ST7796, SPI)과 터치(FT6336, I2C)를 켜고 LVGL을 시작한다.
 * 터치 칩이 응답하지 않으면 경고만 남기고 화면만 쓴다.
 * 성공한 뒤에는 lvgl_port_lock()/lvgl_port_unlock() 사이에서 LVGL 함수를 부를 수 있다.
 */
esp_err_t display_start(void);

/**
 * 백라이트 밝기를 정한다. percent는 0(끔)~100이다.
 * LVGL 태스크에서 부른다.
 */
void display_set_brightness(int percent);

/**
 * 사용자가 볼 만한 일이 생겼음을 알린다 (슬롯 전환, 연결 상태 변화).
 * 화면 터치는 display.c가 스스로 기록한다. LVGL 태스크에서 부른다.
 */
void display_note_activity(void);

/**
 * 마지막 활동(터치 또는 display_note_activity) 뒤 지난 시간을 초로 돌려준다.
 * 64비트 시각에서 계산하므로 오래 켜 두어도 0으로 되돌아가지 않는다.
 */
uint32_t display_idle_seconds(void);
