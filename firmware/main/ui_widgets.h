#pragma once

#include <stdint.h>
#include "lvgl.h"

#include "keymap.h"

/*
 * 화면에서 쓰는 그림 부품: 큰 숫자(7세그먼트)와 기기 아이콘.
 * 숫자는 사각형으로 그린다. LVGL 기본 글꼴은 48픽셀이 가장 커서 시계 숫자로는 작다.
 * 기기 아이콘은 비트맵이다.
 * 모든 함수는 LVGL 잠금을 잡은 상태(또는 LVGL 태스크)에서 부른다.
 */

#define UI_SEGMENT_COUNT 7

/* 표시할 숫자 대신 넘기는 값 */
#define UI_DIGIT_DASH (-1)  /* 가운데 줄만 켠다 ("-") */
#define UI_DIGIT_BLANK (-2) /* 모두 끈다 */

/* 7세그먼트 숫자 한 자리 */
typedef struct {
    lv_obj_t *segments[UI_SEGMENT_COUNT];
} ui_digit_t;

/** parent 위 (x, y)에 width x height 크기의 숫자 한 자리를 만든다. thickness는 획의 굵기다. */
void ui_digit_create(lv_obj_t *parent, int x, int y, int width, int height, int thickness, uint32_t color,
                     ui_digit_t *digit);

/** 숫자(0~9), UI_DIGIT_DASH 또는 UI_DIGIT_BLANK를 표시한다 */
void ui_digit_show(ui_digit_t *digit, int value);

/** 기기 아이콘이 들어가는 상자의 크기 */
#define UI_ICON_WIDTH 72
#define UI_ICON_HEIGHT 60

/*
 * 아이콘 비트맵 (ui_icons_data.c, tools/make_icons.py가 만든다).
 * Font Awesome Free 6.7.2, CC BY 4.0. UI_ICON_WIDTH x UI_ICON_HEIGHT 안에 들어가는 크기다.
 */
LV_IMAGE_DECLARE(ui_icon_windows);
LV_IMAGE_DECLARE(ui_icon_apple);
LV_IMAGE_DECLARE(ui_icon_ios); /* 태블릿의 화면 자리에 애플 로고를 넣은 것 */
LV_IMAGE_DECLARE(ui_icon_android);
/* 아이콘을 흐리게 번지게 한 빛. 아이콘보다 사방으로 UI_ICON_GLOW_PAD만큼 크다. */
LV_IMAGE_DECLARE(ui_icon_apple_glow);
LV_IMAGE_DECLARE(ui_icon_ios_glow);

/** 빛 그림이 아이콘 바깥으로 번지는 폭 (tools/make_icons.py의 GLOW_PAD와 같아야 한다) */
#define UI_ICON_GLOW_PAD 10

/**
 * 연결된 기기를 나타내는 색. Win은 파랑, Android는 초록, Mac과 iOS는 흰색이다.
 * 범위를 벗어난 종류는 Win으로 본다.
 */
uint32_t ui_icon_device_color(device_type_t type);

/**
 * 기기 종류에 맞는 빛 그림. 빛나게 그리지 않는 종류(Win, Android)는 NULL.
 * 아이콘과 가운데를 맞춰 아이콘 뒤에 깔고, ui_icon_device_color()의 색을 입힌다.
 */
const lv_image_dsc_t *ui_icon_glow(device_type_t type);

/**
 * box 안에 기기 종류에 맞는 아이콘을 다시 그린다. box는 UI_ICON_WIDTH x UI_ICON_HEIGHT여야 한다.
 * Win은 윈도우 로고, Mac은 애플 로고, iOS는 애플 로고가 든 태블릿, Android는 안드로이드 로고다.
 */
void ui_icon_draw(lv_obj_t *box, device_type_t type, uint32_t color);

/**
 * parent 위에 기기 아이콘 그림 하나를 만들어 돌려준다. scale_percent는 크기(100이 원본)다.
 * 줄여도 객체가 차지하는 자리는 원본 크기 그대로이므로, 가운데를 기준으로 배치한다.
 */
lv_obj_t *ui_icon_create(lv_obj_t *parent, device_type_t type, uint32_t color, int scale_percent);

/** box 안에 "비어 있음"을 뜻하는 더하기 표시를 다시 그린다. 기기가 등록되지 않은 슬롯에 쓴다. */
void ui_icon_draw_empty(lv_obj_t *box, uint32_t color);
