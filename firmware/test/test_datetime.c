/* 날짜 계산 단위 시험. 실행 방법은 firmware/README.md 참고. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "datetime.h"

static void expect_round_trip(int year, int month, int day, int hour, int minute, int second, int weekday)
{
    const datetime_t in = {year, month, day, hour, minute, second, 0};
    assert(datetime_is_valid(&in));
    datetime_t out;
    datetime_from_seconds(datetime_to_seconds(&in), &out);
    assert(out.year == year && out.month == month && out.day == day);
    assert(out.hour == hour && out.minute == minute && out.second == second);
    assert(out.weekday == weekday);
}

int main(void)
{
    /* 기준일 */
    const datetime_t epoch = {2000, 1, 1, 0, 0, 0, 0};
    assert(datetime_to_seconds(&epoch) == 0);

    /* 요일: 0 = 일요일 */
    expect_round_trip(2000, 1, 1, 0, 0, 0, 6);      /* 토 */
    expect_round_trip(2026, 11, 27, 13, 5, 59, 5);  /* 금 */
    expect_round_trip(2024, 2, 29, 23, 59, 59, 4);  /* 윤일, 목 */
    expect_round_trip(2024, 3, 1, 0, 0, 0, 5);      /* 윤일 다음 날, 금 */
    expect_round_trip(2025, 12, 31, 23, 59, 59, 3); /* 수 */
    expect_round_trip(2026, 1, 1, 0, 0, 0, 4);      /* 목 */
    expect_round_trip(2099, 12, 31, 23, 59, 59, 4); /* 범위의 끝, 목 */

    /* 하루가 넘어갈 때 */
    const datetime_t last = {2026, 12, 31, 23, 59, 59, 0};
    datetime_t next;
    datetime_from_seconds(datetime_to_seconds(&last) + 1, &next);
    assert(next.year == 2027 && next.month == 1 && next.day == 1 && next.hour == 0 && next.second == 0);

    /* 달의 날 수 */
    assert(datetime_days_in_month(2026, 2) == 28);
    assert(datetime_days_in_month(2024, 2) == 29);
    assert(datetime_days_in_month(2000, 2) == 29); /* 400으로 나누어지는 해 */
    assert(datetime_days_in_month(2026, 4) == 30);
    assert(datetime_days_in_month(2026, 12) == 31);
    assert(datetime_days_in_month(2026, 0) == 0 && datetime_days_in_month(2026, 13) == 0);

    /* 유효성 */
    const datetime_t feb30 = {2026, 2, 30, 0, 0, 0, 0};
    const datetime_t hour24 = {2026, 1, 1, 24, 0, 0, 0};
    const datetime_t year1999 = {1999, 1, 1, 0, 0, 0, 0};
    assert(!datetime_is_valid(&feb30) && !datetime_is_valid(&hour24) && !datetime_is_valid(&year1999));

    /* 12시간제 */
    int h;
    bool pm;
    datetime_to_12h(0, &h, &pm);
    assert(h == 12 && !pm);
    datetime_to_12h(1, &h, &pm);
    assert(h == 1 && !pm);
    datetime_to_12h(11, &h, &pm);
    assert(h == 11 && !pm);
    datetime_to_12h(12, &h, &pm);
    assert(h == 12 && pm);
    datetime_to_12h(13, &h, &pm);
    assert(h == 1 && pm);
    datetime_to_12h(23, &h, &pm);
    assert(h == 11 && pm);
    for (int hour = 0; hour < 24; hour++) {
        datetime_to_12h(hour, &h, &pm);
        assert(datetime_from_12h(h, pm) == hour);
    }

    /* 블루투스 Current Time 값: 2026-11-27 13:05:59 금요일 */
    const uint8_t cts[DATETIME_CTS_LEN] = {0xEA, 0x07, 11, 27, 13, 5, 59, 5, 0, 0};
    datetime_t from_cts;
    assert(datetime_from_cts(cts, sizeof(cts), &from_cts));
    assert(from_cts.year == 2026 && from_cts.month == 11 && from_cts.day == 27);
    assert(from_cts.hour == 13 && from_cts.minute == 5 && from_cts.second == 59);
    assert(from_cts.weekday == 5);

    /* 요일과 뒤의 바이트가 없어도 받는다. 요일은 날짜로 계산한다 */
    assert(datetime_from_cts(cts, DATETIME_CTS_MIN_LEN, &from_cts) && from_cts.weekday == 5);
    /* 받은 요일이 틀려도 날짜로 계산한 값을 쓴다 */
    const uint8_t wrong_weekday[DATETIME_CTS_LEN] = {0xEA, 0x07, 11, 27, 13, 5, 59, 1, 0, 0};
    assert(datetime_from_cts(wrong_weekday, sizeof(wrong_weekday), &from_cts) && from_cts.weekday == 5);

    /* 길이가 모자라거나 없는 날짜는 거절한다 */
    assert(!datetime_from_cts(cts, DATETIME_CTS_MIN_LEN - 1, &from_cts));
    const uint8_t zero[DATETIME_CTS_LEN] = {0};
    const uint8_t feb30_cts[DATETIME_CTS_LEN] = {0xEA, 0x07, 2, 30, 0, 0, 0, 0, 0, 0};
    const uint8_t hour24_cts[DATETIME_CTS_LEN] = {0xEA, 0x07, 1, 1, 24, 0, 0, 0, 0, 0};
    assert(!datetime_from_cts(zero, sizeof(zero), &from_cts));
    assert(!datetime_from_cts(feb30_cts, sizeof(feb30_cts), &from_cts));
    assert(!datetime_from_cts(hour24_cts, sizeof(hour24_cts), &from_cts));

    /* 만든 값을 다시 읽으면 같다. 일요일은 7로 적는다 */
    uint8_t made[DATETIME_CTS_LEN];
    const datetime_t friday = {2026, 11, 27, 13, 5, 59, 0};
    datetime_to_cts(&friday, made);
    assert(memcmp(made, cts, sizeof(cts)) == 0);
    const datetime_t sunday = {2026, 11, 29, 0, 0, 0, 0};
    datetime_to_cts(&sunday, made);
    assert(made[7] == 7);

    puts("datetime: all tests passed");
    return 0;
}
