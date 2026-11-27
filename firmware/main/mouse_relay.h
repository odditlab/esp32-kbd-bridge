#pragma once

#include "esp_err.h"
#include "hid_mouse_parser.h"

/*
 * USB 마우스 입력을 모아서 블루투스로 일정한 간격으로 보낸다.
 *
 * USB 마우스는 초당 125번까지 입력을 보내는데, 블루투스는 그만큼 자주 보낼 수 없다.
 * 들어온 이동량을 더해 두었다가 한 번에 보내면, 입력이 밀리거나 버려지지 않고 전송 횟수만 줄어든다.
 */

/** 보내는 태스크를 시작한다. */
esp_err_t mouse_relay_start(void);

/** USB에서 들어온 마우스 입력을 더해 둔다. 어느 태스크에서 불러도 된다. */
void mouse_relay_push(const hid_mouse_event_t *event);
