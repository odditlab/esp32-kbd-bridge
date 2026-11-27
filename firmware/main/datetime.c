#include "datetime.h"

#define SECONDS_PER_MINUTE 60
#define SECONDS_PER_HOUR 3600
#define SECONDS_PER_DAY 86400
#define DAYS_PER_WEEK 7
/* 2000-01-01은 토요일이다 */
#define WEEKDAY_OF_EPOCH 6

static bool is_leap_year(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

int datetime_days_in_month(int year, int month)
{
    static const int DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 0;
    }
    return month == 2 && is_leap_year(year) ? 29 : DAYS[month - 1];
}

bool datetime_is_valid(const datetime_t *dt)
{
    return dt->year >= DATETIME_MIN_YEAR && dt->year <= DATETIME_MAX_YEAR &&
           dt->month >= 1 && dt->month <= 12 &&
           dt->day >= 1 && dt->day <= datetime_days_in_month(dt->year, dt->month) &&
           dt->hour >= 0 && dt->hour <= 23 &&
           dt->minute >= 0 && dt->minute <= 59 &&
           dt->second >= 0 && dt->second <= 59;
}

/* 2000-01-01부터 그 해 1월 1일까지의 날 수 */
static int64_t days_before_year(int year)
{
    int64_t days = 0;
    for (int y = DATETIME_MIN_YEAR; y < year; y++) {
        days += is_leap_year(y) ? 366 : 365;
    }
    return days;
}

int64_t datetime_to_seconds(const datetime_t *dt)
{
    int64_t days = days_before_year(dt->year);
    for (int m = 1; m < dt->month; m++) {
        days += datetime_days_in_month(dt->year, m);
    }
    days += dt->day - 1;
    return days * SECONDS_PER_DAY + (int64_t)dt->hour * SECONDS_PER_HOUR +
           (int64_t)dt->minute * SECONDS_PER_MINUTE + dt->second;
}

void datetime_from_seconds(int64_t seconds, datetime_t *dt)
{
    int64_t days = seconds / SECONDS_PER_DAY;
    int rest = (int)(seconds % SECONDS_PER_DAY);

    dt->weekday = (int)((days + WEEKDAY_OF_EPOCH) % DAYS_PER_WEEK);
    dt->hour = rest / SECONDS_PER_HOUR;
    dt->minute = rest % SECONDS_PER_HOUR / SECONDS_PER_MINUTE;
    dt->second = rest % SECONDS_PER_MINUTE;

    int year = DATETIME_MIN_YEAR;
    while (true) {
        const int days_in_year = is_leap_year(year) ? 366 : 365;
        if (days < days_in_year) {
            break;
        }
        days -= days_in_year;
        year++;
    }
    int month = 1;
    while (days >= datetime_days_in_month(year, month)) {
        days -= datetime_days_in_month(year, month);
        month++;
    }
    dt->year = year;
    dt->month = month;
    dt->day = (int)days + 1;
}

void datetime_to_12h(int hour24, int *hour12, bool *pm)
{
    *pm = hour24 >= 12;
    *hour12 = hour24 % 12 == 0 ? 12 : hour24 % 12;
}

int datetime_from_12h(int hour12, bool pm)
{
    return hour12 % 12 + (pm ? 12 : 0);
}

bool datetime_from_cts(const uint8_t *data, size_t length, datetime_t *dt)
{
    if (length < DATETIME_CTS_MIN_LEN) {
        return false;
    }
    datetime_t parsed = {
        .year = data[0] | (data[1] << 8),
        .month = data[2],
        .day = data[3],
        .hour = data[4],
        .minute = data[5],
        .second = data[6],
    };
    if (!datetime_is_valid(&parsed)) {
        return false;
    }
    /* 요일을 채우려고 한 번 변환한다 */
    datetime_from_seconds(datetime_to_seconds(&parsed), dt);
    return true;
}

void datetime_to_cts(const datetime_t *dt, uint8_t *out)
{
    datetime_t with_weekday;
    datetime_from_seconds(datetime_to_seconds(dt), &with_weekday);

    out[0] = (uint8_t)(dt->year & 0xFF);
    out[1] = (uint8_t)(dt->year >> 8);
    out[2] = (uint8_t)dt->month;
    out[3] = (uint8_t)dt->day;
    out[4] = (uint8_t)dt->hour;
    out[5] = (uint8_t)dt->minute;
    out[6] = (uint8_t)dt->second;
    /* 우리 요일은 0 = 일요일, Current Time은 1 = 월요일 ... 7 = 일요일 */
    out[7] = (uint8_t)(with_weekday.weekday == 0 ? 7 : with_weekday.weekday);
    out[8] = 0; /* 1/256초 */
    out[9] = 0; /* 바뀐 이유: 없음 */
}
