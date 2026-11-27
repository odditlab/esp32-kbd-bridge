#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * 날짜와 시각 계산. 시간대는 다루지 않는다: 모든 값은 사용자가 보는 현지 시각이다.
 * ESP-IDF에 의존하지 않아 PC에서도 시험할 수 있다.
 */

#define DATETIME_MIN_YEAR 2000
#define DATETIME_MAX_YEAR 2099

typedef struct {
    int year;    /* 2000~2099 */
    int month;   /* 1~12 */
    int day;     /* 1~31 */
    int hour;    /* 0~23 */
    int minute;  /* 0~59 */
    int second;  /* 0~59 */
    int weekday; /* 0 = 일요일 ... 6 = 토요일. datetime_from_seconds()가 채운다 */
} datetime_t;

/** 그 달의 날 수. 윤년을 반영한다. month가 범위를 벗어나면 0. */
int datetime_days_in_month(int year, int month);

/** 모든 필드가 범위 안이고 실제로 있는 날짜면 true. weekday는 보지 않는다. */
bool datetime_is_valid(const datetime_t *dt);

/** 2000-01-01 00:00:00부터 센 초. dt는 유효해야 한다. */
int64_t datetime_to_seconds(const datetime_t *dt);

/** datetime_to_seconds()의 반대. 요일도 채운다. seconds는 0 이상이어야 한다. */
void datetime_from_seconds(int64_t seconds, datetime_t *dt);

/** 24시간제 시(0~23)를 12시간제(1~12)와 오전/오후로 바꾼다. */
void datetime_to_12h(int hour24, int *hour12, bool *pm);

/** 12시간제(1~12)와 오전/오후를 24시간제 시(0~23)로 바꾼다. */
int datetime_from_12h(int hour12, bool pm);

/*
 * 블루투스 표준 "Current Time" 값 (Current Time Service 0x1805, 특성 0x2A2B). 10바이트다:
 *   연(2바이트, 낮은 바이트 먼저), 월, 일, 시, 분, 초, 요일(1 = 월 ... 7 = 일, 0 = 모름),
 *   1/256초, 바뀐 이유.
 */
#define DATETIME_CTS_LEN 10
/* 요일 뒤의 두 바이트는 없어도 받는다 */
#define DATETIME_CTS_MIN_LEN 7

/** Current Time 값을 읽는다. 길이가 모자라거나 없는 날짜면 false. 요일은 받은 값을 쓰지 않고 날짜로 계산한다. */
bool datetime_from_cts(const uint8_t *data, size_t length, datetime_t *dt);

/** Current Time 값을 만든다. out은 DATETIME_CTS_LEN 바이트다. dt는 유효해야 한다. */
void datetime_to_cts(const datetime_t *dt, uint8_t *out);
