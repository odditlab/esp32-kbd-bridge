#pragma once

#include "lvgl.h"

/** 도움말 화면을 만든다. ui_start()에서 한 번 부른다. LVGL 잠금을 잡은 상태에서 부른다. */
void ui_help_create(void);

/**
 * 도움말 화면을 띄운다. 주소의 QR 코드를 보여 주고, 지금 슬롯이 윈도우이고 연결돼 있으면
 * 그 PC에서 주소를 여는 버튼도 보여 준다. 뒤로 가면 부르기 전의 화면으로 돌아간다.
 * title과 url은 계속 남아 있는 문자열이어야 한다. LVGL 태스크에서 부른다.
 */
void ui_help_show(const char *title, const char *url);

/* 도움말 주소. 연결된 PC에서 글자로 쳐 넣으므로 ASCII만 쓴다. */
#define UI_HELP_URL_TIME "https://github.com/odditlab/esp32-kbd-bridge/blob/main/tools/windows/README.md"
#define UI_HELP_URL_DEVICES "https://github.com/odditlab/esp32-kbd-bridge/blob/main/firmware/README.md"
