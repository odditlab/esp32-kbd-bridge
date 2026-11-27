#include "ui_widgets.h"

#include <stdbool.h>

/* 꺼진 획은 완전히 지우지 않고 희미하게 남긴다 */
#define SEGMENT_OFF_OPA LV_OPA_10

/* 스타일이 없고 터치를 받지 않는 사각형. 터치는 부모가 받는다. */
static lv_obj_t *create_rect(lv_obj_t *parent, int x, int y, int width, int height, int radius)
{
    lv_obj_t *rect = lv_obj_create(parent);
    lv_obj_remove_style_all(rect);
    lv_obj_set_clickable(rect, false);
    lv_obj_set_scrollable(rect, false);
    lv_obj_set_pos(rect, x, y);
    lv_obj_set_size(rect, width, height);
    lv_obj_set_style_radius(rect, radius, 0);
    return rect;
}

static void create_filled(lv_obj_t *parent, int x, int y, int width, int height, int radius, uint32_t color)
{
    lv_obj_t *rect = create_rect(parent, x, y, width, height, radius);
    lv_obj_set_style_bg_color(rect, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(rect, LV_OPA_COVER, 0);
}

/* ---------- 7세그먼트 숫자 ---------- */

/*
 * 획의 순서: 0 위, 1 오른쪽 위, 2 오른쪽 아래, 3 아래, 4 왼쪽 아래, 5 왼쪽 위, 6 가운데.
 * 비트 n이 1이면 획 n을 켠다.
 */
static const uint8_t DIGIT_SEGMENTS[10] = {
    0x3F, /* 0 */
    0x06, /* 1 */
    0x5B, /* 2 */
    0x4F, /* 3 */
    0x66, /* 4 */
    0x6D, /* 5 */
    0x7D, /* 6 */
    0x07, /* 7 */
    0x7F, /* 8 */
    0x6F, /* 9 */
};
#define SEGMENTS_DASH 0x40
#define SEGMENTS_BLANK 0x00

void ui_digit_create(lv_obj_t *parent, int x, int y, int width, int height, int thickness, uint32_t color,
                     ui_digit_t *digit)
{
    const int half = (height - thickness) / 2; /* 위 획의 위쪽에서 가운데 획의 위쪽까지 */
    const int vertical = half - thickness;     /* 세로 획의 길이 */
    const int right = x + width - thickness;
    const int radius = thickness / 2;

    const struct {
        int x, y, width, height;
    } boxes[UI_SEGMENT_COUNT] = {
        {x + thickness, y, width - 2 * thickness, thickness},                      /* 위 */
        {right, y + thickness, thickness, vertical},                               /* 오른쪽 위 */
        {right, y + half + thickness, thickness, vertical},                        /* 오른쪽 아래 */
        {x + thickness, y + 2 * half, width - 2 * thickness, thickness},           /* 아래 */
        {x, y + half + thickness, thickness, vertical},                            /* 왼쪽 아래 */
        {x, y + thickness, thickness, vertical},                                   /* 왼쪽 위 */
        {x + thickness, y + half, width - 2 * thickness, thickness},               /* 가운데 */
    };
    for (int i = 0; i < UI_SEGMENT_COUNT; i++) {
        lv_obj_t *segment = create_rect(parent, boxes[i].x, boxes[i].y, boxes[i].width, boxes[i].height, radius);
        lv_obj_set_style_bg_color(segment, lv_color_hex(color), 0);
        lv_obj_set_style_bg_opa(segment, SEGMENT_OFF_OPA, 0);
        digit->segments[i] = segment;
    }
}

void ui_digit_show(ui_digit_t *digit, int value)
{
    uint8_t lit = SEGMENTS_BLANK;
    if (value >= 0 && value <= 9) {
        lit = DIGIT_SEGMENTS[value];
    } else if (value == UI_DIGIT_DASH) {
        lit = SEGMENTS_DASH;
    }
    for (int i = 0; i < UI_SEGMENT_COUNT; i++) {
        const bool on = lit & (1u << i);
        lv_obj_set_style_bg_opa(digit->segments[i], on ? LV_OPA_COVER : SEGMENT_OFF_OPA, 0);
    }
}

/* ---------- 기기 아이콘 ---------- */

uint32_t ui_icon_device_color(device_type_t type)
{
    static const uint32_t COLORS[DEVICE_TYPE_COUNT] = {
        [DEVICE_TYPE_WINDOWS] = 0x1E9BFF,
        [DEVICE_TYPE_MAC] = 0xFFFFFF,
        [DEVICE_TYPE_IOS] = 0xFFFFFF,
        [DEVICE_TYPE_ANDROID] = 0x3DDC84,
    };
    return (unsigned)type < DEVICE_TYPE_COUNT ? COLORS[type] : COLORS[DEVICE_TYPE_WINDOWS];
}

const lv_image_dsc_t *ui_icon_glow(device_type_t type)
{
    switch (type) {
    case DEVICE_TYPE_MAC:
        return &ui_icon_apple_glow;
    case DEVICE_TYPE_IOS:
        return &ui_icon_ios_glow;
    default:
        return NULL;
    }
}

lv_obj_t *ui_icon_create(lv_obj_t *parent, device_type_t type, uint32_t color, int scale_percent)
{
    /* 기기 종류별 아이콘 (Font Awesome Free, ui_icons_data.c) */
    static const lv_image_dsc_t *const ICONS[DEVICE_TYPE_COUNT] = {
        [DEVICE_TYPE_WINDOWS] = &ui_icon_windows,
        [DEVICE_TYPE_MAC] = &ui_icon_apple,
        [DEVICE_TYPE_IOS] = &ui_icon_ios,
        [DEVICE_TYPE_ANDROID] = &ui_icon_android,
    };
    const lv_image_dsc_t *icon = (unsigned)type < DEVICE_TYPE_COUNT ? ICONS[type] : &ui_icon_windows;

    lv_obj_t *image = lv_image_create(parent);
    lv_image_set_src(image, icon);
    /* 비트맵에는 투명도만 있다. 색은 여기서 입힌다. */
    lv_obj_set_style_image_recolor(image, lv_color_hex(color), 0);
    lv_obj_set_style_image_recolor_opa(image, LV_OPA_COVER, 0);
    /* 가운데를 기준으로 줄인다. 객체의 크기는 원본 그대로 남는다. */
    lv_image_set_scale(image, (uint32_t)(LV_SCALE_NONE * scale_percent / 100));
    return image;
}

void ui_icon_draw(lv_obj_t *box, device_type_t type, uint32_t color)
{
    lv_obj_clean(box);
    lv_obj_center(ui_icon_create(box, type, color, 100));
}

void ui_icon_draw_empty(lv_obj_t *box, uint32_t color)
{
    lv_obj_clean(box);
    create_filled(box, 18, 27, 36, 6, 3, color);
    create_filled(box, 33, 12, 6, 36, 3, color);
}
