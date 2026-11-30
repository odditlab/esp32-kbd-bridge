#pragma once

#include <stdint.h>

#include "host_detect.h"

/** 조회가 끝났을 때 불린다. 블루투스 태스크에서 불리므로 오래 걸리는 일을 하면 안 된다. */
typedef void (*host_probe_done_cb_t)(int slot, const host_info_t *info);

/**
 * 연결된 상대 기기에게 Appearance, 제조사 이름, 모델 번호를 차례로 물어본다.
 * 상대가 알려 주지 않는 항목은 비워 둔 채 done을 부른다. 도중에 연결이 끊기면 done을 부르지 않는다.
 * 블루투스 태스크에서, 암호화가 끝난 연결에 대해 부른다. 같은 연결의 조회가 진행 중이면 아무것도 하지 않는다.
 * 조회에 답하지 않은(시간 초과) 슬롯은 전원을 껐다 켤 때까지 다시 묻지 않는다.
 */
void host_probe_start(uint16_t conn_handle, int slot, host_probe_done_cb_t done);
