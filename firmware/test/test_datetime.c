/* 날짜 계산 단위 시험. 실행 방법은 firmware/README.md 참고. */
#include <assert.h>
#include <stdio.h>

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

    puts("datetime: all tests passed");
    return 0;
}
