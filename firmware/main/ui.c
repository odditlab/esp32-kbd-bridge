#include "ui.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_lvgl_port.h"
#include "lvgl.h"

#include "ble_kbd.h"
#include "display.h"
#include "slot_config.h"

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

#define MARGIN 16
#define TITLE_HEIGHT 56
/* 위쪽 줄의 버튼(설정, 뒤로). 손가락으로 누를 수 있게 9mm 이상으로 잡고, 반응 영역은 더 넓힌다. */
#define HEADER_BUTTON_WIDTH 96
#define HEADER_BUTTON_HEIGHT 46
#define HEADER_BUTTON_Y 5
#define HEADER_BUTTON_EXTRA_TOUCH 10
#define STATUS_HEIGHT 40
#define BUTTON_GAP 12
#define BUTTON_RADIUS 14

/* 설정 화면의 배치 */
#define SETTINGS_FIRST_ROW_Y 64
#define SETTINGS_ROW_HEIGHT 72
#define SETTINGS_ROW_GAP 10
#define SETTINGS_SELECTOR_X 64

#define COLOR_BACKGROUND 0x101418
#define COLOR_TEXT 0xE8ECF0
#define COLOR_TEXT_DIM 0x8894A0
#define COLOR_SLOT_IDLE 0x2A323C

/* 보드 LED와 같은 색: 슬롯 1 파랑, 2 초록, 3 보라 */
static const uint32_t SLOT_COLORS[BLE_KBD_SLOT_COUNT] = {0x2F6BFF, 0x22B455, 0xA44BE0};

static ui_slot_request_cb_t s_on_slot_request;
static lv_obj_t *s_buttons[BLE_KBD_SLOT_COUNT];
static lv_obj_t *s_state_labels[BLE_KBD_SLOT_COUNT];
static lv_obj_t *s_type_labels[BLE_KBD_SLOT_COUNT];
static lv_obj_t *s_status_label;
static lv_obj_t *s_main_screen;
static lv_obj_t *s_settings_screen;

/* 마지막으로 그린 상태. 달라졌을 때만 다시 그린다. */
static int s_shown_slot = -1;
static int s_shown_connected = -1;

static void on_button_clicked(lv_event_t *event)
{
    const int slot = (int)(intptr_t)lv_event_get_user_data(event);
    /* 같은 슬롯인지는 받는 쪽이 거른다. 전환 도중에 누른 것도 마지막 선택으로 남아야 한다. */
    if (s_on_slot_request) {
        s_on_slot_request(slot);
    }
}

/* 슬롯 버튼 위에 그 슬롯의 기기 종류를 적는다 */
static void show_types(void)
{
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        lv_label_set_text(s_type_labels[i], device_type_name(slot_config_type(i)));
    }
}

static void on_open_settings(lv_event_t *event)
{
    lv_screen_load(s_settings_screen);
}

static void on_close_settings(lv_event_t *event)
{
    lv_screen_load(s_main_screen);
}

static void on_type_selected(lv_event_t *event)
{
    lv_obj_t *selector = lv_event_get_target_obj(event);
    const int slot = (int)(intptr_t)lv_event_get_user_data(event);
    const uint32_t selected = lv_buttonmatrix_get_selected_button(selector);
    if (selected >= DEVICE_TYPE_COUNT) {
        return;
    }
    slot_config_set_type(slot, (device_type_t)selected);
    show_types();
}

static void show_state(int slot, bool connected)
{
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        const bool active = i == slot;
        lv_obj_set_style_bg_color(s_buttons[i], lv_color_hex(active ? SLOT_COLORS[i] : COLOR_SLOT_IDLE), 0);
        /* 깜빡이다 흐린 채로 남은 이전 버튼을 되돌린다 */
        lv_obj_set_style_bg_opa(s_buttons[i], LV_OPA_COVER, 0);
        lv_label_set_text(s_state_labels[i], !active ? "" : (connected ? "Connected" : "Waiting..."));
    }
    lv_label_set_text_fmt(s_status_label, "Slot %d  %s", slot + 1,
                          connected ? "connected" : "waiting for pairing or reconnect");
}

static int brightness_for_idle(uint32_t idle_seconds)
{
    for (size_t i = 0; i < sizeof(DIM_STEPS) / sizeof(DIM_STEPS[0]); i++) {
        if (idle_seconds >= DIM_STEPS[i].idle_seconds) {
            return DIM_STEPS[i].brightness;
        }
    }
    return BRIGHTNESS_ACTIVE;
}

static void on_refresh(lv_timer_t *timer)
{
    static uint32_t tick;
    const int slot = ble_kbd_slot();
    const bool connected = ble_kbd_connected();

    if (slot != s_shown_slot || (int)connected != s_shown_connected) {
        show_state(slot, connected);
        /* 슬롯이나 연결 상태가 바뀌면 화면을 다시 밝혀 보여 준다 (BOOT 버튼으로 바꾼 경우 포함) */
        display_note_activity();
        s_shown_slot = slot;
        s_shown_connected = connected;
    }

    display_set_brightness(brightness_for_idle(display_idle_seconds()));

    /* 연결을 기다리는 동안에는 선택된 버튼을 깜빡인다 (LED와 같은 동작) */
    tick++;
    const bool dim = !connected && (tick / BLINK_PERIOD_TICKS) % 2 == 1;
    lv_obj_set_style_bg_opa(s_buttons[slot], dim ? LV_OPA_50 : LV_OPA_COVER, 0);
}

static void create_slot_button(lv_obj_t *parent, int slot, int x, int y, int width, int height)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, width, height);
    lv_obj_set_style_radius(button, BUTTON_RADIUS, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(COLOR_SLOT_IDLE), 0);
    lv_obj_add_event_cb(button, on_button_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)slot);

    lv_obj_t *number = lv_label_create(button);
    lv_label_set_text_fmt(number, "%d", slot + 1);
    lv_obj_set_style_text_font(number, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(number, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_align(number, LV_ALIGN_CENTER, 0, -16);

    lv_obj_t *type = lv_label_create(button);
    lv_label_set_text(type, "");
    lv_obj_set_style_text_font(type, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(type, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_align(type, LV_ALIGN_TOP_MID, 0, 4);
    s_type_labels[slot] = type;

    lv_obj_t *state = lv_label_create(button);
    lv_label_set_text(state, "");
    lv_obj_set_style_text_font(state, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(state, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_align(state, LV_ALIGN_BOTTOM_MID, 0, -8);

    s_buttons[slot] = button;
    s_state_labels[slot] = state;
}

/* 설정 화면의 한 줄: 슬롯 번호와 기기 종류 선택 버튼 */
static void create_type_row(lv_obj_t *parent, int slot, int y)
{
    static const char *const TYPE_MAP[] = {"Win", "Mac", "iPad", "Android", ""};
    _Static_assert(DEVICE_TYPE_COUNT == 4, "TYPE_MAP의 순서와 개수는 device_type_t와 같아야 한다");

    lv_obj_t *number = lv_label_create(parent);
    lv_label_set_text_fmt(number, "%d", slot + 1);
    lv_obj_set_style_text_font(number, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(number, lv_color_hex(SLOT_COLORS[slot]), 0);
    lv_obj_set_pos(number, MARGIN + 4, y + (SETTINGS_ROW_HEIGHT - 48) / 2);

    lv_obj_t *selector = lv_buttonmatrix_create(parent);
    lv_buttonmatrix_set_map(selector, TYPE_MAP);
    lv_buttonmatrix_set_button_ctrl_all(selector, LV_BUTTONMATRIX_CTRL_CHECKABLE);
    lv_buttonmatrix_set_one_checked(selector, true);
    lv_buttonmatrix_set_button_ctrl(selector, slot_config_type(slot), LV_BUTTONMATRIX_CTRL_CHECKED);
    lv_obj_set_pos(selector, SETTINGS_SELECTOR_X, y);
    lv_obj_set_size(selector, DISPLAY_WIDTH - SETTINGS_SELECTOR_X - MARGIN, SETTINGS_ROW_HEIGHT);
    lv_obj_set_style_bg_opa(selector, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(selector, 0, 0);
    lv_obj_set_style_pad_all(selector, 0, 0);
    lv_obj_set_style_pad_gap(selector, 8, 0);
    lv_obj_set_style_text_font(selector, &lv_font_montserrat_20, LV_PART_ITEMS);
    lv_obj_set_style_text_color(selector, lv_color_hex(COLOR_TEXT), LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(selector, 0, LV_PART_ITEMS);
    lv_obj_set_style_radius(selector, BUTTON_RADIUS, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(selector, lv_color_hex(COLOR_SLOT_IDLE), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(selector, lv_color_hex(SLOT_COLORS[slot]), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_add_event_cb(selector, on_type_selected, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)slot);
}

static void create_settings_screen(void)
{
    s_settings_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_settings_screen, lv_color_hex(COLOR_BACKGROUND), 0);
    lv_obj_remove_flag(s_settings_screen, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *back = lv_button_create(s_settings_screen);
    lv_obj_set_pos(back, MARGIN, HEADER_BUTTON_Y);
    lv_obj_set_size(back, HEADER_BUTTON_WIDTH, HEADER_BUTTON_HEIGHT);
    lv_obj_set_ext_click_area(back, HEADER_BUTTON_EXTRA_TOUCH);
    lv_obj_set_style_shadow_width(back, 0, 0);
    lv_obj_set_style_bg_color(back, lv_color_hex(COLOR_SLOT_IDLE), 0);
    lv_obj_add_event_cb(back, on_close_settings, LV_EVENT_CLICKED, NULL);
    lv_obj_t *back_label = lv_label_create(back);
    lv_label_set_text(back_label, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_color(back_label, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_center(back_label);

    lv_obj_t *title = lv_label_create(s_settings_screen);
    lv_label_set_text(title, "Device type per slot");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_set_pos(title, MARGIN + HEADER_BUTTON_WIDTH + 16, MARGIN);

    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        create_type_row(s_settings_screen, i, SETTINGS_FIRST_ROW_Y + i * (SETTINGS_ROW_HEIGHT + SETTINGS_ROW_GAP));
    }
}

static void create_screen(void)
{
    lv_obj_t *screen = lv_screen_active();
    s_main_screen = screen;
    lv_obj_set_style_bg_color(screen, lv_color_hex(COLOR_BACKGROUND), 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = lv_label_create(screen);
    lv_label_set_text(title, "KBD Bridge");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_set_pos(title, MARGIN, MARGIN);

    const int button_y = TITLE_HEIGHT;
    const int button_height = DISPLAY_HEIGHT - TITLE_HEIGHT - STATUS_HEIGHT - MARGIN / 2;
    const int button_width = (DISPLAY_WIDTH - 2 * MARGIN - (BLE_KBD_SLOT_COUNT - 1) * BUTTON_GAP) / BLE_KBD_SLOT_COUNT;
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        create_slot_button(screen, i, MARGIN + i * (button_width + BUTTON_GAP), button_y, button_width, button_height);
    }

    lv_obj_t *settings = lv_button_create(screen);
    lv_obj_set_size(settings, HEADER_BUTTON_WIDTH, HEADER_BUTTON_HEIGHT);
    lv_obj_set_pos(settings, DISPLAY_WIDTH - MARGIN - HEADER_BUTTON_WIDTH, HEADER_BUTTON_Y);
    lv_obj_set_ext_click_area(settings, HEADER_BUTTON_EXTRA_TOUCH);
    lv_obj_set_style_shadow_width(settings, 0, 0);
    lv_obj_set_style_bg_color(settings, lv_color_hex(COLOR_SLOT_IDLE), 0);
    lv_obj_add_event_cb(settings, on_open_settings, LV_EVENT_CLICKED, NULL);
    lv_obj_t *settings_label = lv_label_create(settings);
    lv_label_set_text(settings_label, LV_SYMBOL_SETTINGS);
    lv_obj_set_style_text_color(settings_label, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_center(settings_label);

    s_status_label = lv_label_create(screen);
    lv_label_set_text(s_status_label, "");
    lv_obj_set_style_text_font(s_status_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_status_label, lv_color_hex(COLOR_TEXT_DIM), 0);
    lv_obj_set_pos(s_status_label, MARGIN, DISPLAY_HEIGHT - STATUS_HEIGHT + 10);

    create_settings_screen();
    show_types();

    lv_timer_create(on_refresh, REFRESH_PERIOD_MS, NULL);
}

esp_err_t ui_start(ui_slot_request_cb_t on_slot_request)
{
    s_on_slot_request = on_slot_request;
    if (!lvgl_port_lock(0)) {
        return ESP_ERR_TIMEOUT;
    }
    create_screen();
    lvgl_port_unlock();
    return ESP_OK;
}
