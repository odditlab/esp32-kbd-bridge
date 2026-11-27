/*
 * hid_mouse_parser의 PC용 단위 시험.
 *   cc -Wall -Wextra -I main test/test_hid_mouse_parser.c main/hid_mouse_parser.c -o /tmp/t && /tmp/t
 */
#include <assert.h>
#include <stdio.h>
#include "hid_mouse_parser.h"

/* 흔한 3버튼 휠 마우스: 리포트 ID 없음, 버튼 3 + 채움 5, X/Y/휠 8비트 */
static const uint8_t SIMPLE_MOUSE[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x05, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06,
    0xC0, 0xC0,
};

/*
 * 로지텍 유니파잉 수신기 형식: 앞에 다른 컬렉션(리포트 ID 3)이 있고,
 * 마우스는 리포트 ID 2, 버튼 16, X/Y 12비트, 휠 8비트, 가로 휠(Consumer AC Pan) 8비트.
 */
static const uint8_t UNIFYING_MOUSE[] = {
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x75, 0x10, 0x95, 0x02, 0x15, 0x01, 0x26, 0x8C, 0x02,
    0x19, 0x01, 0x2A, 0x8C, 0x02, 0x81, 0x00, 0xC0,
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02, 0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x10, 0x15, 0x00, 0x25, 0x01, 0x95, 0x10, 0x75, 0x01, 0x81, 0x02,
    0x05, 0x01, 0x16, 0x01, 0xF8, 0x26, 0xFF, 0x07, 0x75, 0x0C, 0x95, 0x02, 0x09, 0x30, 0x09, 0x31, 0x81, 0x06,
    0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x09, 0x38, 0x81, 0x06,
    0x05, 0x0C, 0x0A, 0x38, 0x02, 0x95, 0x01, 0x81, 0x06,
    0xC0, 0xC0,
};

/* 키보드만 있는 디스크립터: 마우스를 찾지 못해야 한다 */
static const uint8_t KEYBOARD_ONLY[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x95, 0x06, 0x75, 0x08, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xC0,
};

static void test_simple_mouse(void)
{
    hid_mouse_layout_t layout;
    assert(hid_mouse_parse_descriptor(SIMPLE_MOUSE, sizeof(SIMPLE_MOUSE), &layout));
    assert(!layout.has_report_id);
    assert(layout.buttons.bit_offset == 0 && layout.buttons.bits == 3);
    assert(layout.x.bit_offset == 8 && layout.x.bits == 8);
    assert(layout.y.bit_offset == 16 && layout.y.bits == 8);
    assert(layout.wheel.bit_offset == 24 && layout.wheel.bits == 8);
    assert(layout.pan.bits == 0); /* 가로 스크롤이 없는 마우스 */

    hid_mouse_event_t ev;
    const uint8_t report[] = {0x05, 0x0A, 0xFB, 0xFF}; /* 왼쪽+가운데, dx=10, dy=-5, 휠=-1 */
    assert(hid_mouse_decode(&layout, report, sizeof(report), &ev));
    assert(ev.buttons == 0x05 && ev.dx == 10 && ev.dy == -5 && ev.wheel == -1 && ev.pan == 0);

    /* 휠 바이트가 없는 짧은 리포트: X, Y는 읽고 휠은 0 */
    assert(hid_mouse_decode(&layout, report, 3, &ev));
    assert(ev.dx == 10 && ev.dy == -5 && ev.wheel == 0);

    /* X, Y도 읽을 수 없을 만큼 짧으면 실패 */
    assert(!hid_mouse_decode(&layout, report, 2, &ev));
}

static void test_unifying_mouse(void)
{
    hid_mouse_layout_t layout;
    assert(hid_mouse_parse_descriptor(UNIFYING_MOUSE, sizeof(UNIFYING_MOUSE), &layout));
    assert(layout.has_report_id && layout.report_id == 2);
    assert(layout.buttons.bit_offset == 0 && layout.buttons.bits == 8); /* 16개 중 8개까지만 쓴다 */
    assert(layout.x.bit_offset == 16 && layout.x.bits == 12);
    assert(layout.y.bit_offset == 28 && layout.y.bits == 12);
    assert(layout.wheel.bit_offset == 40 && layout.wheel.bits == 8);
    assert(layout.pan.bit_offset == 48 && layout.pan.bits == 8); /* 가로 스크롤은 휠 바로 뒤 */

    hid_mouse_event_t ev;
    /* ID 2, 버튼=오른쪽, X=+300(0x12C), Y=-2(0xFFE), 휠=+1, 가로 스크롤=0 */
    const uint8_t report[] = {0x02, 0x02, 0x00, 0x2C, 0xE1, 0xFF, 0x01, 0x00};
    assert(hid_mouse_decode(&layout, report, sizeof(report), &ev));
    assert(ev.buttons == 0x02 && ev.dx == 300 && ev.dy == -2 && ev.wheel == 1 && ev.pan == 0);

    /* 가로 스크롤: 오른쪽 +2, 왼쪽 -3 */
    const uint8_t pan_right[] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02};
    assert(hid_mouse_decode(&layout, pan_right, sizeof(pan_right), &ev));
    assert(ev.dx == 0 && ev.dy == 0 && ev.wheel == 0 && ev.pan == 2);
    const uint8_t pan_left[] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFD};
    assert(hid_mouse_decode(&layout, pan_left, sizeof(pan_left), &ev));
    assert(ev.pan == -3);

    /* 가로 스크롤 바이트가 빠진 짧은 리포트는 가로 스크롤 0으로 읽는다 */
    assert(hid_mouse_decode(&layout, report, sizeof(report) - 1, &ev));
    assert(ev.wheel == 1 && ev.pan == 0);

    /* 다른 리포트 ID(멀티미디어 키 등)는 마우스 리포트가 아니다 */
    const uint8_t other[] = {0x03, 0xE9, 0x00, 0x00, 0x00};
    assert(!hid_mouse_decode(&layout, other, sizeof(other), &ev));
    assert(!hid_mouse_decode(&layout, report, 0, &ev));
}

static void test_not_a_mouse(void)
{
    hid_mouse_layout_t layout;
    assert(!hid_mouse_parse_descriptor(KEYBOARD_ONLY, sizeof(KEYBOARD_ONLY), &layout));
    assert(!hid_mouse_parse_descriptor(SIMPLE_MOUSE, 0, &layout));
    /* 중간에 잘린 디스크립터에서도 범위를 벗어나 읽지 않는다 */
    for (size_t n = 0; n < sizeof(UNIFYING_MOUSE); n++) {
        hid_mouse_parse_descriptor(UNIFYING_MOUSE, n, &layout);
    }
}

/* 마우스 컬렉션에는 리포트 ID가 없고, 뒤따르는 다른 컬렉션에만 ID가 있는 경우 */
static void test_report_id_of_other_collection(void)
{
    uint8_t desc[sizeof(SIMPLE_MOUSE) + 16];
    size_t n = sizeof(SIMPLE_MOUSE);
    for (size_t i = 0; i < n; i++) {
        desc[i] = SIMPLE_MOUSE[i];
    }
    const uint8_t extra[] = {0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x05, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02, 0xC0};
    for (size_t i = 0; i < sizeof(extra); i++) {
        desc[n++] = extra[i];
    }
    hid_mouse_layout_t layout;
    assert(hid_mouse_parse_descriptor(desc, n, &layout));
    assert(!layout.has_report_id);

    hid_mouse_event_t ev;
    const uint8_t report[] = {0x01, 0x02, 0x03, 0x00};
    assert(hid_mouse_decode(&layout, report, sizeof(report), &ev));
    assert(ev.buttons == 0x01 && ev.dx == 2 && ev.dy == 3);
}

/* X, Y가 32비트를 넘거나 크기가 0이면 마우스로 인정하지 않는다 */
static void test_unusable_field_sizes(void)
{
    uint8_t desc[sizeof(SIMPLE_MOUSE)];
    hid_mouse_layout_t layout;
    for (size_t i = 0; i < sizeof(desc); i++) {
        desc[i] = SIMPLE_MOUSE[i];
    }
    /* X/Y/휠의 Report Size(0x75, 0x08)는 뒤에서 여덟 번째, 일곱 번째 바이트 */
    assert(desc[sizeof(desc) - 8] == 0x75 && desc[sizeof(desc) - 7] == 0x08);
    desc[sizeof(desc) - 7] = 40;
    assert(!hid_mouse_parse_descriptor(desc, sizeof(desc), &layout));
    desc[sizeof(desc) - 7] = 0;
    assert(!hid_mouse_parse_descriptor(desc, sizeof(desc), &layout));
}

int main(void)
{
    test_simple_mouse();
    test_unifying_mouse();
    test_not_a_mouse();
    test_report_id_of_other_collection();
    test_unusable_field_sizes();
    printf("hid_mouse_parser: all tests passed\n");
    return 0;
}
