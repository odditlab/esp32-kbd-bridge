#pragma once

#include <stdbool.h>
#include "datetime.h"

/*
 * 화면에 보여 줄 현재 시각.
 * 보드에는 전원이 꺼져도 가는 시계가 없다. 한 번 맞춰 주면 그때부터 보드가 스스로 세고,
 * 전원이 끊기면 다시 "시간 모름"이 된다. 어느 태스크에서 불러도 된다.
 */

/** 시각을 맞춘 적이 있으면 true */
bool wallclock_is_set(void);

/** 지금 시각을 now로 맞춘다. now가 유효하지 않으면 false를 돌려주고 아무것도 바꾸지 않는다. */
bool wallclock_set(const datetime_t *now);

/** 지금 시각을 돌려준다. 맞춘 적이 없으면 false. */
bool wallclock_get(datetime_t *now);
