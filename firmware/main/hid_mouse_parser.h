#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * USB 마우스의 입력 리포트 해석.
 *
 * 마우스마다 리포트 형식이 다르다 (버튼 수, X/Y가 8/12/16비트, 휠과 가로 스크롤 유무, 리포트 ID 유무).
 * 형식은 HID 리포트 디스크립터에 적혀 있으므로, 그것을 읽어 각 값의 위치를 찾아 둔 뒤
 * 들어오는 리포트에서 값을 꺼낸다. ESP-IDF에 의존하지 않아 PC에서도 시험할 수 있다.
 */

/* 리포트 안에서 값 하나가 놓인 위치. bits가 0이면 그 값이 없다는 뜻이다. */
typedef struct {
    uint16_t bit_offset; /* 리포트 ID 바이트를 뺀 본문 기준 비트 위치 */
    uint8_t bits;
} hid_field_t;

typedef struct {
    bool has_report_id; /* 리포트 맨 앞에 리포트 ID 바이트가 있는지 */
    uint8_t report_id;  /* 마우스 리포트의 ID (has_report_id일 때만 의미 있음) */
    hid_field_t buttons; /* bits = 버튼 수. 버튼 1이 가장 낮은 비트 */
    hid_field_t x;
    hid_field_t y;
    hid_field_t wheel;
    hid_field_t pan; /* 가로 스크롤 (Consumer 페이지의 AC Pan) */
} hid_mouse_layout_t;

typedef struct {
    uint8_t buttons; /* 비트 0 = 왼쪽, 1 = 오른쪽, 2 = 가운데, 3 = 뒤로, 4 = 앞으로 */
    int16_t dx;
    int16_t dy;
    int8_t wheel;
    int8_t pan; /* 가로 스크롤. 양수가 오른쪽 */
} hid_mouse_event_t;

/**
 * 리포트 디스크립터에서 마우스 리포트의 형식을 찾는다.
 * 마우스 컬렉션과 X, Y 값을 찾으면 true.
 */
bool hid_mouse_parse_descriptor(const uint8_t *desc, size_t len, hid_mouse_layout_t *layout);

/**
 * 입력 리포트에서 마우스 값을 꺼낸다.
 * 마우스 리포트가 아니거나(다른 리포트 ID) 길이가 모자라면 false.
 */
bool hid_mouse_decode(const hid_mouse_layout_t *layout, const uint8_t *report, size_t len,
                      hid_mouse_event_t *event);
