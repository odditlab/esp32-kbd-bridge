#pragma once

#include "esp_err.h"

/**
 * 화면에서 슬롯 버튼을 눌렀을 때 불린다. slot은 0부터 시작한다.
 * LVGL 태스크에서 불리므로 오래 걸리는 일을 하면 안 된다.
 */
typedef void (*ui_slot_request_cb_t)(int slot);

/**
 * 슬롯 선택 화면을 만든다. display_start()가 성공한 뒤에 부른다.
 * 현재 슬롯과 연결 상태는 화면이 주기적으로 읽어서 표시한다.
 * on_forget_request는 설정 화면에서 슬롯의 페어링 지우기를 확인했을 때 불린다.
 */
esp_err_t ui_start(ui_slot_request_cb_t on_slot_request, ui_slot_request_cb_t on_forget_request);
