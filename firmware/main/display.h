#pragma once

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
