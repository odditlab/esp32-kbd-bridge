#include "wallclock.h"

#include "freertos/FreeRTOS.h"
#include "esp_timer.h"

#define MICROSECONDS_PER_SECOND 1000000

/* s_base_seconds는 s_base_us(부팅 뒤 마이크로초) 시점의 시각이다. s_lock으로 보호한다. */
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_is_set;
static int64_t s_base_seconds;
static int64_t s_base_us;

bool wallclock_is_set(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool is_set = s_is_set;
    portEXIT_CRITICAL(&s_lock);
    return is_set;
}

bool wallclock_set(const datetime_t *now)
{
    if (!datetime_is_valid(now)) {
        return false;
    }
    const int64_t seconds = datetime_to_seconds(now);
    const int64_t uptime_us = esp_timer_get_time();

    portENTER_CRITICAL(&s_lock);
    s_base_seconds = seconds;
    s_base_us = uptime_us;
    s_is_set = true;
    portEXIT_CRITICAL(&s_lock);
    return true;
}

bool wallclock_get(datetime_t *now)
{
    const int64_t uptime_us = esp_timer_get_time();

    portENTER_CRITICAL(&s_lock);
    const bool is_set = s_is_set;
    const int64_t seconds = s_base_seconds + (uptime_us - s_base_us) / MICROSECONDS_PER_SECOND;
    portEXIT_CRITICAL(&s_lock);

    if (!is_set) {
        return false;
    }
    datetime_from_seconds(seconds, now);
    return true;
}
