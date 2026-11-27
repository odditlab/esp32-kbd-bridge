#include "ui_time.h"

#include <stdio.h>
#include <string.h>

#include "datetime.h"
#include "display.h"
#include "ui_help.h"
#include "ui_theme.h"
#include "wallclock.h"

/* 고를 수 있는 연도의 범위 */
#define FIRST_YEAR 2025
#define LAST_YEAR 2045

#define ROLLER_Y 92
#define ROLLER_VISIBLE_ROWS 3
#define ROLLER_GAP 8
#define CAPTION_Y 68
#define HELP_BUTTON_GAP 8

/* 롤러의 순서 */
enum {
    FIELD_YEAR,
    FIELD_MONTH,
    FIELD_DAY,
    FIELD_HOUR,
    FIELD_MINUTE,
    FIELD_AMPM,
    FIELD_COUNT,
};

static const struct {
    const char *caption;
    int width;
} FIELDS[FIELD_COUNT] = {
    [FIELD_YEAR] = {"Year", 92},
    [FIELD_MONTH] = {"Month", 60},
    [FIELD_DAY] = {"Day", 60},
    [FIELD_HOUR] = {"Hour", 60},
    [FIELD_MINUTE] = {"Min", 60},
    [FIELD_AMPM] = {"", 72},
};

static lv_obj_t *s_rollers[FIELD_COUNT];
static void (*s_on_close)(void);

/* 롤러의 선택지 글자를 만들어 두는 곳. 크기가 커서 스택에 두지 않는다 (롤러는 글자를 복사해 간다). */
static char s_year_options[(LAST_YEAR - FIRST_YEAR + 1) * 5];
static char s_number_options[60 * 3];

/* first부터 last까지의 수를 줄바꿈으로 이어 붙인다. width는 자릿수(모자라면 0으로 채움). */
static void build_number_options(char *buffer, size_t size, int first, int last, int width)
{
    size_t used = 0;
    buffer[0] = '\0';
    for (int value = first; value <= last && used < size; value++) {
        const int written = snprintf(buffer + used, size - used, "%s%0*d", value == first ? "" : "\n", width, value);
        if (written < 0) {
            break;
        }
        used += (size_t)written;
    }
}

/* 펌웨어를 만든 날. 시간을 한 번도 맞추지 않았을 때 가까운 날짜에서 시작하게 한다. */
static void build_date(datetime_t *dt)
{
    static const char MONTHS[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char month[4] = {0};
    int day = 1;
    int year = FIRST_YEAR;
    sscanf(__DATE__, "%3s %d %d", month, &day, &year);
    const char *found = strstr(MONTHS, month);

    *dt = (datetime_t){
        .year = year,
        .month = found ? (int)(found - MONTHS) / 3 + 1 : 1,
        .day = day,
        .hour = 12,
    };
    if (!datetime_is_valid(dt) || dt->year < FIRST_YEAR || dt->year > LAST_YEAR) {
        *dt = (datetime_t){.year = FIRST_YEAR, .month = 1, .day = 1, .hour = 12};
    }
}

void ui_time_screen_prepare(void)
{
    datetime_t now;
    if (!wallclock_get(&now) || now.year < FIRST_YEAR || now.year > LAST_YEAR) {
        build_date(&now);
    }
    int hour12;
    bool pm;
    datetime_to_12h(now.hour, &hour12, &pm);

    lv_roller_set_selected(s_rollers[FIELD_YEAR], (uint32_t)(now.year - FIRST_YEAR), LV_ANIM_OFF);
    lv_roller_set_selected(s_rollers[FIELD_MONTH], (uint32_t)(now.month - 1), LV_ANIM_OFF);
    lv_roller_set_selected(s_rollers[FIELD_DAY], (uint32_t)(now.day - 1), LV_ANIM_OFF);
    lv_roller_set_selected(s_rollers[FIELD_HOUR], (uint32_t)(hour12 - 1), LV_ANIM_OFF);
    lv_roller_set_selected(s_rollers[FIELD_MINUTE], (uint32_t)now.minute, LV_ANIM_OFF);
    lv_roller_set_selected(s_rollers[FIELD_AMPM], pm ? 1 : 0, LV_ANIM_OFF);
}

static void close_screen(void)
{
    if (s_on_close) {
        s_on_close();
    }
}

static void on_back(lv_event_t *event)
{
    close_screen();
}

/* 시간을 자동으로 맞추는 방법(윈도우용 스크립트)의 도움말 */
static void on_help(lv_event_t *event)
{
    ui_help_show("Time sync help", UI_HELP_URL_TIME);
}

static void on_save(lv_event_t *event)
{
    datetime_t picked = {
        .year = FIRST_YEAR + (int)lv_roller_get_selected(s_rollers[FIELD_YEAR]),
        .month = 1 + (int)lv_roller_get_selected(s_rollers[FIELD_MONTH]),
        .day = 1 + (int)lv_roller_get_selected(s_rollers[FIELD_DAY]),
        .hour = datetime_from_12h(1 + (int)lv_roller_get_selected(s_rollers[FIELD_HOUR]),
                                  lv_roller_get_selected(s_rollers[FIELD_AMPM]) == 1),
        .minute = (int)lv_roller_get_selected(s_rollers[FIELD_MINUTE]),
        .second = 0,
    };
    /* 2월 31일처럼 없는 날을 골랐으면 그 달의 마지막 날로 맞춘다 */
    const int last_day = datetime_days_in_month(picked.year, picked.month);
    if (picked.day > last_day) {
        picked.day = last_day;
    }
    wallclock_set(&picked);
    close_screen();
}

static lv_obj_t *create_roller(lv_obj_t *parent, int x, int width, const char *options)
{
    lv_obj_t *roller = lv_roller_create(parent);
    lv_roller_set_options(roller, options, LV_ROLLER_MODE_NORMAL);
    lv_obj_set_pos(roller, x, ROLLER_Y);
    lv_obj_set_width(roller, width);
    lv_obj_set_style_text_font(roller, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(roller, lv_color_hex(UI_COLOR_TEXT_DIM), 0);
    lv_obj_set_style_bg_color(roller, lv_color_hex(UI_COLOR_PANEL), 0);
    lv_obj_set_style_border_width(roller, 0, 0);
    lv_obj_set_style_radius(roller, UI_RADIUS, 0);
    lv_obj_set_style_text_line_space(roller, 22, 0);
    lv_obj_set_style_bg_color(roller, lv_color_hex(UI_COLOR_ACCENT), LV_PART_SELECTED);
    lv_obj_set_style_text_color(roller, lv_color_hex(UI_COLOR_TEXT), LV_PART_SELECTED);
    /* 높이는 이 호출 시점의 글꼴과 줄 간격으로 계산된다. 그래서 스타일을 다 정한 뒤 마지막에 부른다. */
    lv_roller_set_visible_row_count(roller, ROLLER_VISIBLE_ROWS);
    return roller;
}

lv_obj_t *ui_time_screen_create(void (*on_close)(void))
{
    s_on_close = on_close;
    lv_obj_t *screen = ui_screen_create();

    ui_header_button_create(screen, UI_MARGIN, LV_SYMBOL_LEFT " Back", on_back);
    ui_header_title_create(screen, UI_MARGIN + UI_HEADER_BUTTON_WIDTH + 16, "Set time");
    ui_header_button_create(screen, DISPLAY_WIDTH - UI_MARGIN - UI_HEADER_BUTTON_WIDTH, LV_SYMBOL_OK " Save", on_save);
    ui_header_button_create(screen, DISPLAY_WIDTH - UI_MARGIN - 2 * UI_HEADER_BUTTON_WIDTH - HELP_BUTTON_GAP, "Help",
                            on_help);

    build_number_options(s_year_options, sizeof(s_year_options), FIRST_YEAR, LAST_YEAR, 4);
    build_number_options(s_number_options, sizeof(s_number_options), 0, 59, 2);

    /* 월, 일, 시는 선택지가 적어서 그대로 적는다 */
    static const char MONTH_OPTIONS[] = "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12";
    static const char DAY_OPTIONS[] =
        "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n16\n17\n18\n19\n20\n21\n22\n23\n24\n25\n26\n27\n28\n29\n30\n31";
    const char *const options[FIELD_COUNT] = {
        [FIELD_YEAR] = s_year_options,
        [FIELD_MONTH] = MONTH_OPTIONS,
        [FIELD_DAY] = DAY_OPTIONS,
        [FIELD_HOUR] = MONTH_OPTIONS, /* 1~12로 같다 */
        [FIELD_MINUTE] = s_number_options,
        [FIELD_AMPM] = "AM\nPM",
    };

    int x = UI_MARGIN;
    for (int i = 0; i < FIELD_COUNT; i++) {
        lv_obj_t *caption = lv_label_create(screen);
        lv_label_set_text(caption, FIELDS[i].caption);
        lv_obj_set_style_text_font(caption, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(caption, lv_color_hex(UI_COLOR_TEXT_DIM), 0);
        lv_obj_set_pos(caption, x + 4, CAPTION_Y);

        s_rollers[i] = create_roller(screen, x, FIELDS[i].width, options[i]);
        x += FIELDS[i].width + ROLLER_GAP;
    }
    return screen;
}
