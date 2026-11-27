#pragma once

#include <stdint.h>
#include "lvgl.h"

#include "ble_kbd.h"

/* 여러 화면이 같이 쓰는 색과 치수 */

#define UI_COLOR_BACKGROUND 0x101418
#define UI_COLOR_TEXT 0xE8ECF0
#define UI_COLOR_TEXT_DIM 0x8894A0
#define UI_COLOR_PANEL 0x1B222A
#define UI_COLOR_CONTROL 0x2A323C
#define UI_COLOR_ACCENT 0x2F6BFF

/* 보드 LED와 같은 색: 슬롯 1 파랑, 2 초록, 3 보라 */
static const uint32_t UI_SLOT_COLORS[BLE_KBD_SLOT_COUNT] = {0x2F6BFF, 0x22B455, 0xA44BE0};

#define UI_MARGIN 16
#define UI_RADIUS 14

/* 위쪽 줄의 버튼(설정, 뒤로, 저장). 손가락으로 누를 수 있게 9mm 이상으로 잡고, 반응 영역은 더 넓힌다. */
#define UI_HEADER_BUTTON_WIDTH 96
#define UI_HEADER_BUTTON_HEIGHT 46
#define UI_HEADER_BUTTON_Y 5
#define UI_HEADER_BUTTON_EXTRA_TOUCH 10
/* 위쪽 줄 아래로 내용이 시작하는 높이 */
#define UI_HEADER_HEIGHT 60

/** 위쪽 줄에 쓰는 버튼을 만든다. x는 왼쪽 위치다. */
lv_obj_t *ui_header_button_create(lv_obj_t *parent, int x, const char *text, lv_event_cb_t on_click);

/** 배경색을 칠하고 스크롤을 끈 빈 화면을 만든다 */
lv_obj_t *ui_screen_create(void);

/** 위쪽 줄의 제목 글자를 만든다. x는 왼쪽 위치다. */
void ui_header_title_create(lv_obj_t *parent, int x, const char *text);
