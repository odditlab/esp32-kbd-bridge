#include "ui_help.h"

#include <string.h>

#include "ble_kbd.h"
#include "display.h"
#include "host_typer.h"
#include "slot_config.h"
#include "ui_theme.h"

#define QR_SIZE 184
#define QR_Y (UI_HEADER_HEIGHT + 12)
#define TEXT_X (UI_MARGIN + QR_SIZE + 20)
#define TEXT_WIDTH (DISPLAY_WIDTH - TEXT_X - UI_MARGIN)
#define OPEN_BUTTON_HEIGHT 56
/* 위의 안내 글자(두 줄) 바로 아래 */
#define OPEN_BUTTON_Y (QR_Y + 44)
/* 주소를 글자로 보여 주는 줄. QR 코드 아래, 화면 폭 전체를 쓴다. */
#define ADDRESS_Y (QR_Y + QR_SIZE + 6)

#define NOTE_OPENABLE \
    "Presses Win+R on the connected PC and types the address. " \
    "If nothing opens, scan the code or type the address below."
#define NOTE_NOT_OPENABLE \
    "Opening on the PC needs a connected Windows slot. Scan the code or type the address below."

static lv_obj_t *s_screen;
static lv_obj_t *s_previous_screen;
static lv_obj_t *s_title;
static lv_obj_t *s_qrcode;
static lv_obj_t *s_open_button;
static lv_obj_t *s_note;
static lv_obj_t *s_address;
static const char *s_url;

/* 지금 슬롯이 윈도우이고 연결돼 있을 때만 PC에서 열 수 있다 */
static bool can_open_on_pc(void)
{
    return ble_kbd_connected() && slot_config_type(ble_kbd_slot()) == DEVICE_TYPE_WINDOWS;
}

static void on_back(lv_event_t *event)
{
    if (s_previous_screen != NULL) {
        lv_screen_load(s_previous_screen);
    }
}

static void on_open(lv_event_t *event)
{
    /*
     * 화면을 띄운 뒤에 BOOT 버튼으로 슬롯이 바뀌었을 수 있다. 누르는 순간에 다시 확인한다.
     * 윈도우가 아닌 기기에 Win+R과 주소를 치면 안 된다.
     */
    if (!can_open_on_pc()) {
        lv_obj_set_hidden(s_open_button, true);
        lv_label_set_text(s_note, NOTE_NOT_OPENABLE);
        return;
    }
    const esp_err_t err = host_typer_open_url_on_windows(s_url);
    if (err == ESP_OK) {
        lv_label_set_text(s_note, "Sent. If nothing opens, scan the code or type the address below.");
    } else if (err != ESP_ERR_INVALID_STATE) {
        lv_label_set_text(s_note, "Could not send. Check the connection and try again.");
    }
    /* INVALID_STATE는 앞서 누른 것을 아직 보내는 중이라는 뜻이다. 안내를 바꾸지 않는다. */
}

void ui_help_show(const char *title, const char *url)
{
    s_url = url;
    s_previous_screen = lv_screen_active();

    lv_label_set_text(s_title, title);
    lv_qrcode_update(s_qrcode, url, (uint32_t)strlen(url));

    const bool openable = can_open_on_pc();
    lv_obj_set_hidden(s_open_button, !openable);
    lv_label_set_text(s_note, openable ? NOTE_OPENABLE : NOTE_NOT_OPENABLE);
    lv_label_set_text(s_address, url);
    lv_screen_load(s_screen);
}

void ui_help_create(void)
{
    s_screen = ui_screen_create();
    ui_header_button_create(s_screen, UI_MARGIN, LV_SYMBOL_LEFT " Back", on_back);

    s_title = lv_label_create(s_screen);
    lv_label_set_text(s_title, "");
    lv_obj_set_style_text_font(s_title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_title, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_set_pos(s_title, UI_MARGIN + UI_HEADER_BUTTON_WIDTH + 16, UI_MARGIN);

    /* QR 코드는 흰 바탕에 검은 점이어야 카메라가 잘 읽는다. 둘레의 흰 여백도 필요하다. */
    s_qrcode = lv_qrcode_create(s_screen);
    lv_qrcode_set_size(s_qrcode, QR_SIZE);
    lv_qrcode_set_dark_color(s_qrcode, lv_color_black());
    lv_qrcode_set_light_color(s_qrcode, lv_color_white());
    lv_qrcode_set_quiet_zone(s_qrcode, true);
    lv_obj_set_pos(s_qrcode, UI_MARGIN, QR_Y);

    lv_obj_t *scan = lv_label_create(s_screen);
    lv_label_set_text(scan, "Scan the code with a phone to open the help page.");
    lv_label_set_long_mode(scan, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(scan, TEXT_WIDTH);
    lv_obj_set_style_text_font(scan, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(scan, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_set_pos(scan, TEXT_X, QR_Y);

    s_open_button = lv_button_create(s_screen);
    lv_obj_set_pos(s_open_button, TEXT_X, OPEN_BUTTON_Y);
    lv_obj_set_size(s_open_button, TEXT_WIDTH, OPEN_BUTTON_HEIGHT);
    lv_obj_set_style_radius(s_open_button, UI_RADIUS, 0);
    lv_obj_set_style_shadow_width(s_open_button, 0, 0);
    lv_obj_set_style_bg_color(s_open_button, lv_color_hex(UI_COLOR_ACCENT), 0);
    lv_obj_add_event_cb(s_open_button, on_open, LV_EVENT_CLICKED, NULL);
    lv_obj_t *open_label = lv_label_create(s_open_button);
    lv_label_set_text(open_label, "Open on PC");
    lv_obj_set_style_text_font(open_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(open_label, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_center(open_label);

    s_note = lv_label_create(s_screen);
    lv_label_set_text(s_note, "");
    lv_label_set_long_mode(s_note, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(s_note, TEXT_WIDTH);
    lv_obj_set_style_text_font(s_note, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_note, lv_color_hex(UI_COLOR_TEXT_DIM), 0);
    lv_obj_set_pos(s_note, TEXT_X, OPEN_BUTTON_Y + OPEN_BUTTON_HEIGHT + 10);

    /* 주소를 글자로도 보여 준다. PC에서 열리지 않을 때 직접 입력할 수 있게 한다. */
    s_address = lv_label_create(s_screen);
    lv_label_set_text(s_address, "");
    lv_label_set_long_mode(s_address, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(s_address, DISPLAY_WIDTH - 2 * UI_MARGIN);
    lv_obj_set_style_text_font(s_address, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_address, lv_color_hex(UI_COLOR_TEXT), 0);
    lv_obj_set_pos(s_address, UI_MARGIN, ADDRESS_Y);
}
