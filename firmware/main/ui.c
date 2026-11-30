#include "ui.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_lvgl_port.h"
#include "lvgl.h"

#include "ble_kbd.h"
#include "datetime.h"
#include "display.h"
#include "slot_config.h"
#include "ui_help.h"
#include "ui_theme.h"
#include "ui_time.h"
#include "ui_widgets.h"
#include "wallclock.h"

/* 화면에 쓰는 글자는 영문이다. LVGL 기본 글꼴에 한글이 없다. */

#define REFRESH_PERIOD_MS 200
#define BLINK_PERIOD_TICKS 4

/*
 * 터치도 상태 변화도 없이 지난 시간에 따른 백라이트 밝기.
 * 하우징 안에서는 보드 LED가 보이지 않아 화면이 상태 표시를 겸하므로 오래 켜 둔다.
 */
typedef struct {
    uint32_t idle_seconds;
    int brightness;
} dim_step_t;

static const dim_step_t DIM_STEPS[] = {
    {4u * 60 * 60, 0},  /* 4시간 뒤: 끔 */
    {1u * 60 * 60, 10}, /* 1시간 뒤: 10% */
    {30u, 50},          /* 30초 뒤: 50% */
};
#define BRIGHTNESS_ACTIVE 100

/* ---------- 메인 화면의 배치 ---------- */

/* 시계: 위쪽 절반. 맨 위에 날짜, 그 아래에 숫자 네 자리와 쌍점 */
#define CLOCK_X 14
#define CLOCK_Y 44
#define DIGIT_WIDTH 74
#define DIGIT_HEIGHT 100
#define DIGIT_THICKNESS 12
#define DIGIT_GAP 20
#define COLON_WIDTH 20
#define COLON_DOT 12
#define CLOCK_DIGITS 4
#define DATE_Y 10
/* 시계를 눌러 시간 맞추기로 들어가는 영역 */
#define CLOCK_TOUCH_WIDTH 412
#define CLOCK_TOUCH_HEIGHT 156

#define SETTINGS_BUTTON_WIDTH (UI_HEADER_BUTTON_WIDTH / 2)
#define AMPM_BOX_HEIGHT 32
/* 설정 버튼과 AM/PM 상자의 오른쪽 여백. 설정 버튼의 위쪽 여백(UI_HEADER_BUTTON_Y)과 같게 둔다. */
#define CORNER_MARGIN UI_HEADER_BUTTON_Y
#define AMPM_BOX_RADIUS 8

/* 슬롯: 아래쪽 절반 */
#define SLOT_Y 168
#define SLOT_HEIGHT 140
#define SLOT_GAP 12
#define SLOT_BORDER_WIDTH 3
#define SLOT_ICON_Y 12
#define SLOT_NAME_Y 82
#define SLOT_STATE_Y 107
/* 상태 글자(Connected, Waiting...)를 감싸는 상자. AM/PM 상자와 같은 모양이다. */
#define SLOT_STATE_PAD_X 10
#define SLOT_STATE_PAD_Y 3

/* ---------- 설정 화면의 배치 ---------- */
#define SETTINGS_ROW_HEIGHT 72
#define SETTINGS_ROW_GAP 10
#define SETTINGS_SELECTOR_X 64
#define SETTINGS_BUTTON_GAP 8
/* 줄 오른쪽 끝의 페어링 지우기 버튼 */
#define SETTINGS_FORGET_WIDTH 48
/* 지우기 확인 창 */
#define CONFIRM_WIDTH 380
#define CONFIRM_HEIGHT 190
#define CONFIRM_BUTTON_WIDTH 150
#define CONFIRM_BUTTON_HEIGHT 52
#define UI_COLOR_DANGER 0xD64545
/* 종류 버튼 안의 아이콘 크기 (메인 화면 아이콘의 %) */
#define SETTINGS_ICON_SCALE 60

static ui_slot_request_cb_t s_on_slot_request;
static ui_slot_request_cb_t s_on_forget_request;

static lv_obj_t *s_main_screen;
static lv_obj_t *s_settings_screen;
static lv_obj_t *s_time_screen;

/* 시계 */
static ui_digit_t s_digits[CLOCK_DIGITS];
static lv_obj_t *s_ampm_box;
static lv_obj_t *s_ampm_label;
static lv_obj_t *s_date_label;
/* 마지막으로 그린 시각 (분 단위로 센 값). -1은 "시간 모름"을 그렸다는 뜻, -2는 아직 그리지 않음. */
static int64_t s_shown_minute = -2;

/* 슬롯 */
static lv_obj_t *s_slots[BLE_KBD_SLOT_COUNT];
static lv_obj_t *s_slot_icons[BLE_KBD_SLOT_COUNT];
static lv_obj_t *s_slot_glows[BLE_KBD_SLOT_COUNT];
static lv_obj_t *s_slot_names[BLE_KBD_SLOT_COUNT];
/* 이름을 굵게 보이게 하려고 1픽셀 옆에 한 번 더 그리는 글자. 내용과 색은 s_slot_names와 같게 둔다. */
static lv_obj_t *s_slot_names_bold[BLE_KBD_SLOT_COUNT];
static lv_obj_t *s_slot_states[BLE_KBD_SLOT_COUNT];
/* 마지막으로 그린 상태. 달라졌을 때만 다시 그린다. */
static int s_shown_slot = -1;
static bool s_shown_lit;
static int s_shown_connected = -1;
static int s_shown_types[BLE_KBD_SLOT_COUNT] = {-1, -1, -1};

/* ---------- 여러 화면이 같이 쓰는 부품 (ui_theme.h) ---------- */

lv_obj_t *ui_screen_create(void)
{
    lv_obj_t *screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen, lv_color_hex(UI_COLOR_BACKGROUND), 0);
    lv_obj_set_scrollable(screen, false);
    return screen;
}

lv_obj_t *ui_header_button_create(lv_obj_t *parent, int x, const char *text, lv_event_cb_t on_click)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_pos(button, x, UI_HEADER_BUTTON_Y);
    lv_obj_set_size(button, UI_HEADER_BUTTON_WIDTH, UI_HEADER_BUTTON_HEIGHT);
    lv_obj_set_ext_click_area(button, UI_HEADER_BUTTON_EXTRA_TOUCH);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(UI_COLOR_CONTROL), 0);
    lv_obj_add_event_cb(button, on_click, LV_EVENT_CLICKED, NULL);

    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_center(label);
    return button;
}

void ui_header_title_create(lv_obj_t *parent, int x, const char *text)
{
    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, text);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_set_pos(title, x, UI_MARGIN);
}

/* ---------- 화면 전환 ---------- */

static void show_main_screen(void)
{
    lv_screen_load(s_main_screen);
}

static void on_open_settings(lv_event_t *event)
{
    lv_screen_load(s_settings_screen);
}

static void on_close_settings(lv_event_t *event)
{
    show_main_screen();
}

static void on_open_time(lv_event_t *event)
{
    ui_time_screen_prepare();
    lv_screen_load(s_time_screen);
}

/* ---------- 시계 ---------- */

static void show_clock(void)
{
    static const char *const WEEKDAYS[] = {"Sunday", "Monday", "Tuesday", "Wednesday",
                                           "Thursday", "Friday", "Saturday"};
    static const char *const MONTHS[] = {"January", "February", "March", "April", "May", "June",
                                         "July", "August", "September", "October", "November", "December"};
    datetime_t now;
    if (!wallclock_get(&now)) {
        if (s_shown_minute == -1) {
            return;
        }
        for (int i = 0; i < CLOCK_DIGITS; i++) {
            ui_digit_show(&s_digits[i], UI_DIGIT_DASH);
        }
        /* 시간을 모를 때는 AM/PM 상자를 숨긴다 */
        lv_obj_set_hidden(s_ampm_box, true);
        lv_label_set_text(s_date_label, "Tap here to set the time");
        s_shown_minute = -1;
        return;
    }

    const int64_t minute = datetime_to_seconds(&now) / 60;
    if (minute == s_shown_minute) {
        return;
    }
    int hour12;
    bool pm;
    datetime_to_12h(now.hour, &hour12, &pm);

    /* 한 자리 시(1~9시)는 앞자리를 비운다 */
    ui_digit_show(&s_digits[0], hour12 >= 10 ? hour12 / 10 : UI_DIGIT_BLANK);
    ui_digit_show(&s_digits[1], hour12 % 10);
    ui_digit_show(&s_digits[2], now.minute / 10);
    ui_digit_show(&s_digits[3], now.minute % 10);
    lv_label_set_text(s_ampm_label, pm ? "PM" : "AM");
    lv_obj_set_hidden(s_ampm_box, false);
    lv_label_set_text_fmt(s_date_label, "%s, %s %d %d", WEEKDAYS[now.weekday], MONTHS[now.month - 1], now.day,
                          now.year);
    s_shown_minute = minute;
}

static void create_colon_dot(lv_obj_t *parent, int x, int y)
{
    lv_obj_t *dot = lv_obj_create(parent);
    lv_obj_remove_style_all(dot);
    lv_obj_set_clickable(dot, false);
    lv_obj_set_pos(dot, x, y);
    lv_obj_set_size(dot, COLON_DOT, COLON_DOT);
    lv_obj_set_style_radius(dot, COLON_DOT / 2, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
}

static void create_clock(lv_obj_t *screen)
{
    /* 시계 영역 전체가 시간 맞추기로 들어가는 버튼이다. 보이지는 않는다. */
    lv_obj_t *touch_area = lv_obj_create(screen);
    lv_obj_remove_style_all(touch_area);
    lv_obj_set_scrollable(touch_area, false);
    lv_obj_set_pos(touch_area, 0, 0);
    lv_obj_set_size(touch_area, CLOCK_TOUCH_WIDTH, CLOCK_TOUCH_HEIGHT);
    lv_obj_add_event_cb(touch_area, on_open_time, LV_EVENT_CLICKED, NULL);

    /* 시 두 자리, 쌍점, 분 두 자리 */
    int x = CLOCK_X;
    for (int i = 0; i < CLOCK_DIGITS; i++) {
        if (i == CLOCK_DIGITS / 2) {
            const int dot_x = x + (COLON_WIDTH - COLON_DOT) / 2;
            create_colon_dot(touch_area, dot_x, CLOCK_Y + DIGIT_HEIGHT / 3 - COLON_DOT / 2);
            create_colon_dot(touch_area, dot_x, CLOCK_Y + DIGIT_HEIGHT * 2 / 3 - COLON_DOT / 2);
            x += COLON_WIDTH + DIGIT_GAP;
        }
        ui_digit_create(touch_area, x, CLOCK_Y, DIGIT_WIDTH, DIGIT_HEIGHT, DIGIT_THICKNESS, UI_COLOR_TEXT,
                        &s_digits[i]);
        x += DIGIT_WIDTH + DIGIT_GAP;
    }

    /*
     * AM/PM 표시. 설정 버튼과 같은 폭, 같은 색의 상자에 넣어 그 바로 아래에 둔다 (오른쪽 끝이 같은 선).
     * 상자를 눌러도 시계를 누른 것처럼 시간 맞추기로 들어간다.
     * 터치 영역이 아니라 화면에 직접 올린다. 터치 영역 안에 두면 영역의 끝에서 잘린다.
     */
    s_ampm_box = lv_obj_create(screen);
    lv_obj_remove_style_all(s_ampm_box);
    lv_obj_set_scrollable(s_ampm_box, false);
    lv_obj_set_size(s_ampm_box, SETTINGS_BUTTON_WIDTH, AMPM_BOX_HEIGHT);
    lv_obj_align(s_ampm_box, LV_ALIGN_TOP_RIGHT, -CORNER_MARGIN, CLOCK_Y + DIGIT_HEIGHT - AMPM_BOX_HEIGHT);
    lv_obj_set_style_radius(s_ampm_box, AMPM_BOX_RADIUS, 0);
    lv_obj_set_style_bg_color(s_ampm_box, lv_color_hex(UI_COLOR_CONTROL), 0);
    lv_obj_set_style_bg_opa(s_ampm_box, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(s_ampm_box, on_open_time, LV_EVENT_CLICKED, NULL);

    s_ampm_label = lv_label_create(s_ampm_box);
    lv_label_set_text(s_ampm_label, "");
    lv_obj_set_style_text_font(s_ampm_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_ampm_label, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_center(s_ampm_label);

    s_date_label = lv_label_create(touch_area);
    lv_label_set_text(s_date_label, "");
    lv_obj_set_style_text_font(s_date_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_date_label, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_set_pos(s_date_label, CLOCK_X, DATE_Y);
}

/* ---------- 슬롯 ---------- */

static void on_slot_clicked(lv_event_t *event)
{
    const int slot = (int)(intptr_t)lv_event_get_user_data(event);
    /* 같은 슬롯인지는 받는 쪽이 거른다. 전환 도중에 누른 것도 마지막 선택으로 남아야 한다. */
    if (s_on_slot_request) {
        s_on_slot_request(slot);
    }
}

/* 슬롯에 그릴 것: 등록된 기기가 없으면 SHOWN_EMPTY, 있으면 그 기기의 종류 */
#define SHOWN_EMPTY (-2)

static int shown_type(int slot)
{
    return slot_config_is_paired(slot) ? (int)slot_config_type(slot) : SHOWN_EMPTY;
}

/* 맥과 iOS 아이콘 뒤의 빛을 켜거나 끈다. 빛 그림이 없는 종류는 항상 끈다. */
static void show_glow(int slot, int shown, bool lit)
{
    const lv_image_dsc_t *glow = lit && shown != SHOWN_EMPTY ? ui_icon_glow((device_type_t)shown) : NULL;
    if (glow == NULL) {
        lv_obj_set_hidden(s_slot_glows[slot], true);
        return;
    }
    lv_image_set_src(s_slot_glows[slot], glow);
    lv_obj_set_style_image_recolor(s_slot_glows[slot], lv_color_hex(ui_icon_device_color((device_type_t)shown)), 0);
    /* 아이콘 상자의 가운데에 맞춘다. 빛 그림은 아이콘보다 사방으로 UI_ICON_GLOW_PAD만큼 크다. */
    lv_obj_align_to(s_slot_glows[slot], s_slot_icons[slot], LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_hidden(s_slot_glows[slot], false);
}

/*
 * 슬롯을 다시 그린다 (이슈 18번).
 *
 * 선택된 슬롯은 아이콘이 기기의 색이다: Win 파랑, Android 초록, Mac과 iOS는 빛나는 흰색.
 * 연결되면 계속 켜져 있고, 연결을 기다리는 동안에는 on_refresh()가 lit을 번갈아 넘겨 점멸한다.
 * 선택된 슬롯의 글자는 슬롯의 색이고 점멸하지 않는다. 어느 슬롯이 선택됐는지 계속 보인다.
 * 선택되지 않은 슬롯은 아이콘도 글자도 무채색이다.
 */
static void show_slot(int i, bool active, bool connected, bool lit)
{
    const bool icon_lit = active && lit;
    const int shown = shown_type(i);

    /* 슬롯 번호는 적지 않는다. 왼쪽부터 1, 2, 3으로 위치가 번호다. */
    const char *name = "Empty";
    if (shown == SHOWN_EMPTY) {
        ui_icon_draw_empty(s_slot_icons[i], icon_lit ? UI_COLOR_TEXT : UI_COLOR_TEXT_DIM);
    } else {
        const uint32_t color = icon_lit ? ui_icon_device_color((device_type_t)shown) : UI_COLOR_TEXT_DIM;
        ui_icon_draw(s_slot_icons[i], (device_type_t)shown, color);
        name = device_type_name((device_type_t)shown);
    }
    show_glow(i, shown, icon_lit);
    const lv_color_t name_color = lv_color_hex(active ? UI_SLOT_COLORS[i] : UI_COLOR_TEXT_DIM);
    lv_label_set_text(s_slot_names[i], name);
    lv_label_set_text(s_slot_names_bold[i], name);
    lv_obj_set_style_text_color(s_slot_names[i], name_color, 0);
    lv_obj_set_style_text_color(s_slot_names_bold[i], name_color, 0);
    lv_label_set_text(s_slot_states[i], connected ? "Connected" : "Waiting...");
    lv_obj_set_hidden(s_slot_states[i], !active);
    s_shown_types[i] = shown;
}

static void show_slots(int slot, bool connected, bool lit)
{
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        show_slot(i, i == slot, connected, lit);
    }
}

static bool types_changed(void)
{
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        if (s_shown_types[i] != shown_type(i)) {
            return true;
        }
    }
    return false;
}

static void create_slot(lv_obj_t *screen, int slot, int x, int width)
{
    lv_obj_t *tile = lv_obj_create(screen);
    lv_obj_remove_style_all(tile);
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_pos(tile, x, SLOT_Y);
    lv_obj_set_size(tile, width, SLOT_HEIGHT);
    lv_obj_set_style_radius(tile, UI_RADIUS, 0);
    lv_obj_set_style_bg_color(tile, lv_color_hex(UI_COLOR_PANEL), 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    /* 테두리는 그리지 않는다. 안쪽 여백으로만 남겨 배치를 그대로 둔다. */
    lv_obj_set_style_border_width(tile, SLOT_BORDER_WIDTH, 0);
    lv_obj_set_style_border_opa(tile, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(tile, on_slot_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)slot);

    /* 빛은 아이콘보다 먼저 만들어 아이콘 뒤에 깔리게 한다 */
    lv_obj_t *glow = lv_image_create(tile);
    lv_obj_set_style_image_recolor_opa(glow, LV_OPA_COVER, 0);
    lv_obj_set_hidden(glow, true);

    lv_obj_t *icon = lv_obj_create(tile);
    lv_obj_remove_style_all(icon);
    lv_obj_set_clickable(icon, false);
    lv_obj_set_scrollable(icon, false);
    lv_obj_set_size(icon, UI_ICON_WIDTH, UI_ICON_HEIGHT);
    lv_obj_set_pos(icon, (width - UI_ICON_WIDTH) / 2 - SLOT_BORDER_WIDTH, SLOT_ICON_Y);

    /*
     * LVGL에 들어 있는 글꼴에는 굵은 것이 없다. 같은 글자를 1픽셀 옆에 한 번 더 그려 굵게 보이게 한다.
     * 가운데가 어긋나 보이지 않게 하나는 그대로, 하나는 오른쪽으로 1픽셀 옮긴다.
     */
    lv_obj_t *name = lv_label_create(tile);
    lv_label_set_text(name, "");
    lv_obj_set_style_text_font(name, &lv_font_montserrat_20, 0);
    lv_obj_align(name, LV_ALIGN_TOP_MID, 0, SLOT_NAME_Y);
    lv_obj_t *name_bold = lv_label_create(tile);
    lv_label_set_text(name_bold, "");
    lv_obj_set_style_text_font(name_bold, &lv_font_montserrat_20, 0);
    lv_obj_align(name_bold, LV_ALIGN_TOP_MID, 1, SLOT_NAME_Y);

    lv_obj_t *state = lv_label_create(tile);
    lv_label_set_text(state, "");
    lv_obj_set_style_text_font(state, &lv_font_montserrat_14, 0);
    /* 상자는 슬롯의 색, 글자는 어두운 회색 */
    lv_obj_set_style_text_color(state, lv_color_hex(UI_COLOR_CONTROL), 0);
    lv_obj_set_style_radius(state, AMPM_BOX_RADIUS, 0);
    lv_obj_set_style_bg_color(state, lv_color_hex(UI_SLOT_COLORS[slot]), 0);
    lv_obj_set_style_bg_opa(state, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(state, SLOT_STATE_PAD_X, 0);
    lv_obj_set_style_pad_ver(state, SLOT_STATE_PAD_Y, 0);
    lv_obj_align(state, LV_ALIGN_TOP_MID, 0, SLOT_STATE_Y);
    lv_obj_set_hidden(state, true);

    s_slots[slot] = tile;
    s_slot_icons[slot] = icon;
    s_slot_glows[slot] = glow;
    s_slot_names[slot] = name;
    s_slot_names_bold[slot] = name_bold;
    s_slot_states[slot] = state;
}

/* ---------- 주기적인 갱신 ---------- */

static int brightness_for_idle(uint32_t idle_seconds)
{
    for (size_t i = 0; i < sizeof(DIM_STEPS) / sizeof(DIM_STEPS[0]); i++) {
        if (idle_seconds >= DIM_STEPS[i].idle_seconds) {
            return DIM_STEPS[i].brightness;
        }
    }
    return BRIGHTNESS_ACTIVE;
}

/* 설정 화면에 지금 칠해 둔 종류. 밖에서 바뀌면(자동 선택, 페어링 지우기) 다시 칠한다. */
static int s_settings_shown_types[BLE_KBD_SLOT_COUNT];

static void show_selected_type(int slot);

static void on_refresh(lv_timer_t *timer)
{
    static uint32_t tick;
    const int slot = ble_kbd_slot();
    const bool connected = ble_kbd_connected();
    const bool state_changed = slot != s_shown_slot || (int)connected != s_shown_connected;
    /*
     * 연결을 기다리는 동안에는 선택된 슬롯의 아이콘을 점멸한다 (보드 LED와 같은 동작).
     * 슬롯이나 연결 상태가 바뀌면 켜진 쪽부터 다시 센다.
     */
    tick = state_changed ? 0 : tick + 1;
    const bool lit = connected || (tick / BLINK_PERIOD_TICKS) % 2 == 0;

    /* 연결이 맺어졌으면 이 슬롯에 기기가 등록된 것이다 */
    if (connected) {
        slot_config_mark_paired(slot);
    }

    if (state_changed || types_changed()) {
        show_slots(slot, connected, lit);
    } else if (lit != s_shown_lit) {
        /* 점멸은 선택된 슬롯만 바뀐다 */
        show_slot(slot, true, connected, lit);
    }
    s_shown_lit = lit;
    /* 설정 화면의 선택 표시도 밖에서 바뀐 종류(자동 선택, 페어링 지우기)를 따라간다 */
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        if (s_settings_shown_types[i] != (int)slot_config_type(i)) {
            show_selected_type(i);
        }
    }
    if (state_changed) {
        /* 슬롯이나 연결 상태가 바뀌면 화면을 다시 밝혀 보여 준다 (BOOT 버튼으로 바꾼 경우 포함) */
        display_note_activity();
        s_shown_slot = slot;
        s_shown_connected = connected;
    }
    show_clock();

    display_set_brightness(brightness_for_idle(display_idle_seconds()));
}

/* ---------- 설정 화면: 슬롯별 기기 종류 ---------- */

/* 설정 화면의 종류 버튼. [슬롯][종류] */
static lv_obj_t *s_type_buttons[BLE_KBD_SLOT_COUNT][DEVICE_TYPE_COUNT];

/* 그 슬롯에서 고른 종류의 버튼만 슬롯 색으로 칠한다 */
static void show_selected_type(int slot)
{
    const device_type_t selected = slot_config_type(slot);
    s_settings_shown_types[slot] = (int)selected;
    for (int type = 0; type < DEVICE_TYPE_COUNT; type++) {
        const uint32_t color = type == (int)selected ? UI_SLOT_COLORS[slot] : UI_COLOR_CONTROL;
        lv_obj_set_style_bg_color(s_type_buttons[slot][type], lv_color_hex(color), 0);
    }
}

static void on_type_clicked(lv_event_t *event)
{
    /* user_data에 슬롯과 종류를 함께 담았다 */
    const int packed = (int)(intptr_t)lv_event_get_user_data(event);
    const int slot = packed / DEVICE_TYPE_COUNT;
    const device_type_t type = (device_type_t)(packed % DEVICE_TYPE_COUNT);

    /* 메인 화면의 아이콘은 on_refresh()가 바뀐 종류를 보고 다시 그린다 */
    slot_config_set_type(slot, type);
    /* 종류를 골랐으면 쓰는 슬롯이다. 아직 연결된 적이 없어도 그 기기의 아이콘을 보여 준다. */
    slot_config_mark_paired(slot);
    show_selected_type(slot);
}

/* ---------- 페어링 지우기 확인 창 ---------- */

static lv_obj_t *s_confirm;   /* 화면 전체를 덮는 막. 없으면 NULL */
static int s_confirm_slot;

static void close_confirm(void)
{
    if (s_confirm != NULL) {
        lv_obj_delete(s_confirm);
        s_confirm = NULL;
    }
}

static void on_confirm_cancel(lv_event_t *event)
{
    close_confirm();
}

static void on_confirm_forget(lv_event_t *event)
{
    const int slot = s_confirm_slot;
    close_confirm();
    /* 지우는 데 시간이 걸리므로 요청만 넘긴다. 화면은 바뀐 상태를 보고 스스로 다시 그린다. */
    if (s_on_forget_request != NULL) {
        s_on_forget_request(slot);
    }
}

static lv_obj_t *create_confirm_button(lv_obj_t *parent, const char *text, uint32_t color, lv_event_cb_t on_click)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_size(button, CONFIRM_BUTTON_WIDTH, CONFIRM_BUTTON_HEIGHT);
    lv_obj_set_style_radius(button, UI_RADIUS, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
    lv_obj_add_event_cb(button, on_click, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_center(label);
    return button;
}

/* 지우기 버튼을 눌렀다. 실수로 지우지 않도록 한 번 더 묻는다. */
static void on_forget_clicked(lv_event_t *event)
{
    close_confirm();
    s_confirm_slot = (int)(intptr_t)lv_event_get_user_data(event);

    /* 막이 뒤의 버튼을 가려서 창 밖을 눌러도 아무 일이 없다 */
    s_confirm = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_confirm, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    lv_obj_set_pos(s_confirm, 0, 0);
    lv_obj_set_style_bg_color(s_confirm, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_confirm, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_confirm, 0, 0);
    lv_obj_set_style_radius(s_confirm, 0, 0);
    lv_obj_set_style_pad_all(s_confirm, 0, 0);
    lv_obj_set_scrollable(s_confirm, false);

    lv_obj_t *panel = lv_obj_create(s_confirm);
    lv_obj_set_size(panel, CONFIRM_WIDTH, CONFIRM_HEIGHT);
    lv_obj_center(panel);
    lv_obj_set_style_bg_color(panel, lv_color_hex(UI_COLOR_PANEL), 0);
    lv_obj_set_style_border_width(panel, 0, 0);
    lv_obj_set_style_radius(panel, UI_RADIUS, 0);
    lv_obj_set_style_pad_all(panel, 16, 0);
    lv_obj_set_scrollable(panel, false);

    lv_obj_t *title = lv_label_create(panel);
    lv_label_set_text_fmt(title, "Forget slot %d?", s_confirm_slot + 1);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(UI_SLOT_COLORS[s_confirm_slot]), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 0);

    lv_obj_t *text = lv_label_create(panel);
    lv_label_set_text(text, "Pairing for this slot will be erased.\nAlso remove \"KBD Bridge\" on that device.");
    lv_obj_set_style_text_font(text, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(text, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(text, LV_ALIGN_TOP_MID, 0, 38);

    lv_obj_t *cancel = create_confirm_button(panel, "Cancel", UI_COLOR_CONTROL, on_confirm_cancel);
    lv_obj_align(cancel, LV_ALIGN_BOTTOM_LEFT, 8, 0);
    lv_obj_t *forget = create_confirm_button(panel, "Forget", UI_COLOR_DANGER, on_confirm_forget);
    lv_obj_align(forget, LV_ALIGN_BOTTOM_RIGHT, -8, 0);
}

/* 설정 화면의 한 줄: 슬롯 번호, 기기 종류 버튼 (아이콘과 이름), 페어링 지우기 버튼 */
static void create_type_row(lv_obj_t *parent, int slot, int y)
{
    lv_obj_t *number = lv_label_create(parent);
    lv_label_set_text_fmt(number, "%d", slot + 1);
    lv_obj_set_style_text_font(number, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(number, lv_color_hex(UI_SLOT_COLORS[slot]), 0);
    lv_obj_set_pos(number, UI_MARGIN + 4, y + (SETTINGS_ROW_HEIGHT - 48) / 2);

    const int total = DISPLAY_WIDTH - SETTINGS_SELECTOR_X - UI_MARGIN - SETTINGS_FORGET_WIDTH - SETTINGS_BUTTON_GAP;
    const int width = (total - (DEVICE_TYPE_COUNT - 1) * SETTINGS_BUTTON_GAP) / DEVICE_TYPE_COUNT;
    for (int type = 0; type < DEVICE_TYPE_COUNT; type++) {
        lv_obj_t *button = lv_button_create(parent);
        lv_obj_set_pos(button, SETTINGS_SELECTOR_X + type * (width + SETTINGS_BUTTON_GAP), y);
        lv_obj_set_size(button, width, SETTINGS_ROW_HEIGHT);
        lv_obj_set_style_radius(button, UI_RADIUS, 0);
        lv_obj_set_style_shadow_width(button, 0, 0);
        lv_obj_set_style_pad_all(button, 0, 0);
        lv_obj_add_event_cb(button, on_type_clicked, LV_EVENT_CLICKED,
                            (void *)(intptr_t)(slot * DEVICE_TYPE_COUNT + type));

        lv_obj_t *icon = ui_icon_create(button, (device_type_t)type, UI_COLOR_TEXT, SETTINGS_ICON_SCALE);
        lv_obj_align(icon, LV_ALIGN_CENTER, 0, -9);

        lv_obj_t *name = lv_label_create(button);
        lv_label_set_text(name, device_type_name((device_type_t)type));
        lv_obj_set_style_text_font(name, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(name, lv_color_hex(UI_COLOR_TEXT), 0);
        lv_obj_align(name, LV_ALIGN_BOTTOM_MID, 0, -5);

        s_type_buttons[slot][type] = button;
    }
    show_selected_type(slot);

    lv_obj_t *forget = lv_button_create(parent);
    lv_obj_set_pos(forget, DISPLAY_WIDTH - UI_MARGIN - SETTINGS_FORGET_WIDTH, y);
    lv_obj_set_size(forget, SETTINGS_FORGET_WIDTH, SETTINGS_ROW_HEIGHT);
    lv_obj_set_style_radius(forget, UI_RADIUS, 0);
    lv_obj_set_style_shadow_width(forget, 0, 0);
    lv_obj_set_style_bg_color(forget, lv_color_hex(UI_COLOR_CONTROL), 0);
    lv_obj_add_event_cb(forget, on_forget_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)slot);
    lv_obj_t *trash = lv_label_create(forget);
    lv_label_set_text(trash, LV_SYMBOL_TRASH);
    lv_obj_set_style_text_font(trash, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(trash, lv_color_hex(UI_COLOR_TEXT_DIM), 0);
    lv_obj_center(trash);
}

static void on_settings_help(lv_event_t *event)
{
    ui_help_show("Device settings help", UI_HELP_URL_DEVICES);
}

static void create_settings_screen(void)
{
    s_settings_screen = ui_screen_create();
    ui_header_button_create(s_settings_screen, UI_MARGIN, LV_SYMBOL_LEFT " Back", on_close_settings);
    ui_header_title_create(s_settings_screen, UI_MARGIN + UI_HEADER_BUTTON_WIDTH + 16, "Device type per slot");
    ui_header_button_create(s_settings_screen, DISPLAY_WIDTH - UI_MARGIN - UI_HEADER_BUTTON_WIDTH, "Help",
                            on_settings_help);

    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        create_type_row(s_settings_screen, i, UI_HEADER_HEIGHT + 4 + i * (SETTINGS_ROW_HEIGHT + SETTINGS_ROW_GAP));
    }
}

/* ---------- 시작 ---------- */

static void create_main_screen(void)
{
    s_main_screen = lv_screen_active();
    lv_obj_set_style_bg_color(s_main_screen, lv_color_hex(UI_COLOR_BACKGROUND), 0);
    lv_obj_set_scrollable(s_main_screen, false);

    create_clock(s_main_screen);
    /* 설정 버튼은 글자가 없어 다른 위쪽 버튼의 절반 폭으로 둔다. 누르는 영역은 버튼 밖까지 넓혀져 있다. */
    lv_obj_t *settings = ui_header_button_create(s_main_screen, DISPLAY_WIDTH - CORNER_MARGIN - SETTINGS_BUTTON_WIDTH,
                                                 LV_SYMBOL_SETTINGS, on_open_settings);
    lv_obj_set_width(settings, SETTINGS_BUTTON_WIDTH);

    const int width = (DISPLAY_WIDTH - 2 * UI_MARGIN - (BLE_KBD_SLOT_COUNT - 1) * SLOT_GAP) / BLE_KBD_SLOT_COUNT;
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        create_slot(s_main_screen, i, UI_MARGIN + i * (width + SLOT_GAP), width);
    }
}

esp_err_t ui_start(ui_slot_request_cb_t on_slot_request, ui_slot_request_cb_t on_forget_request)
{
    s_on_slot_request = on_slot_request;
    s_on_forget_request = on_forget_request;
    if (!lvgl_port_lock(0)) {
        return ESP_ERR_TIMEOUT;
    }
    create_main_screen();
    create_settings_screen();
    s_time_screen = ui_time_screen_create(show_main_screen);
    ui_help_create();
    lv_timer_create(on_refresh, REFRESH_PERIOD_MS, NULL);
    lvgl_port_unlock();
    return ESP_OK;
}
