#pragma once

#include "lvgl.h"

/**
 * 시간 맞추기 화면을 만든다. 저장하거나 뒤로 가면 on_close를 부른다.
 * LVGL 잠금을 잡은 상태에서 부른다.
 */
lv_obj_t *ui_time_screen_create(void (*on_close)(void));

/** 화면을 띄우기 전에 부른다. 지금 시각(모르면 펌웨어를 만든 날)으로 값을 맞춰 둔다. */
void ui_time_screen_prepare(void);
