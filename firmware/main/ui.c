#include "ui.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_lvgl_port.h"
#include "lvgl.h"

#include "ble_kbd.h"
#include "display.h"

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
#define TITLE_HEIGHT 44
#define STATUS_HEIGHT 40
#define BUTTON_GAP 12
#define BUTTON_RADIUS 14

#define COLOR_BACKGROUND 0x101418
#define COLOR_TEXT 0xE8ECF0
#define COLOR_TEXT_DIM 0x8894A0
#define COLOR_SLOT_IDLE 0x2A323C

/* 보드 LED와 같은 색: 슬롯 1 파랑, 2 초록, 3 보라 */
static const uint32_t SLOT_COLORS[BLE_KBD_SLOT_COUNT] = {0x2F6BFF, 0x22B455, 0xA44BE0};

static ui_slot_request_cb_t s_on_slot_request;
static lv_obj_t *s_buttons[BLE_KBD_SLOT_COUNT];
static lv_obj_t *s_state_labels[BLE_KBD_SLOT_COUNT];
static lv_obj_t *s_status_label;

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

    lv_obj_t *state = lv_label_create(button);
    lv_label_set_text(state, "");
    lv_obj_set_style_text_font(state, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(state, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_align(state, LV_ALIGN_BOTTOM_MID, 0, -8);

    s_buttons[slot] = button;
    s_state_labels[slot] = state;
}

static void create_screen(void)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(COLOR_BACKGROUND), 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = lv_label_create(screen);
    lv_label_set_text(title, "KBD Bridge");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_set_pos(title, MARGIN, MARGIN - 4);

    const int button_y = TITLE_HEIGHT;
    const int button_height = DISPLAY_HEIGHT - TITLE_HEIGHT - STATUS_HEIGHT - MARGIN / 2;
    const int button_width = (DISPLAY_WIDTH - 2 * MARGIN - (BLE_KBD_SLOT_COUNT - 1) * BUTTON_GAP) / BLE_KBD_SLOT_COUNT;
    for (int i = 0; i < BLE_KBD_SLOT_COUNT; i++) {
        create_slot_button(screen, i, MARGIN + i * (button_width + BUTTON_GAP), button_y, button_width, button_height);
    }

    s_status_label = lv_label_create(screen);
    lv_label_set_text(s_status_label, "");
    lv_obj_set_style_text_font(s_status_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_status_label, lv_color_hex(COLOR_TEXT_DIM), 0);
    lv_obj_set_pos(s_status_label, MARGIN, DISPLAY_HEIGHT - STATUS_HEIGHT + 10);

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
