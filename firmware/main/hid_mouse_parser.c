#include "hid_mouse_parser.h"

#include <string.h>

/* HID 항목 종류 */
#define ITEM_TYPE_MAIN 0
#define ITEM_TYPE_GLOBAL 1
#define ITEM_TYPE_LOCAL 2

#define MAIN_INPUT 0x8
#define MAIN_COLLECTION 0xA
#define MAIN_END_COLLECTION 0xC

#define GLOBAL_USAGE_PAGE 0x0
#define GLOBAL_REPORT_SIZE 0x7
#define GLOBAL_REPORT_ID 0x8
#define GLOBAL_REPORT_COUNT 0x9

#define LOCAL_USAGE 0x0
#define LOCAL_USAGE_MIN 0x1

#define COLLECTION_APPLICATION 0x01
#define INPUT_CONSTANT 0x01

#define PAGE_GENERIC_DESKTOP 0x01
#define PAGE_BUTTON 0x09
#define PAGE_CONSUMER 0x0C
#define USAGE_MOUSE 0x02
#define USAGE_X 0x30
#define USAGE_Y 0x31
#define USAGE_WHEEL 0x38
#define USAGE_AC_PAN 0x0238 /* Consumer 페이지: 가로 스크롤 */

#define LONG_ITEM_PREFIX 0xFE
#define MAX_LOCAL_USAGES 16
#define MAX_REPORT_IDS 8
#define MAX_BUTTONS 8
#define MAX_FIELD_BITS 32
/* 한 Input 항목에서 살펴보는 필드 수의 상한 (비정상적으로 큰 report count 방어) */
#define MAX_FIELDS_PER_ITEM 256

typedef struct {
    /* global */
    uint16_t usage_page;
    uint32_t report_size;
    uint32_t report_count;
    uint8_t report_id;
    /* local (main 항목마다 초기화) */
    uint16_t usages[MAX_LOCAL_USAGES];
    uint8_t usage_count;
    uint16_t usage_min;
    bool has_usage_min;
    /* 컬렉션 깊이 */
    int depth;
    int mouse_depth; /* 마우스 응용 컬렉션이 열린 깊이. 0이면 마우스 컬렉션 밖 */
    /* 리포트 ID별로 지금까지 쌓인 입력 비트 수 */
    uint8_t ids[MAX_REPORT_IDS];
    uint32_t bit_offsets[MAX_REPORT_IDS];
    uint8_t id_count;
} parser_t;

static uint32_t *bit_offset_for(parser_t *p, uint8_t report_id)
{
    for (uint8_t i = 0; i < p->id_count; i++) {
        if (p->ids[i] == report_id) {
            return &p->bit_offsets[i];
        }
    }
    if (p->id_count >= MAX_REPORT_IDS) {
        return NULL;
    }
    p->ids[p->id_count] = report_id;
    p->bit_offsets[p->id_count] = 0;
    return &p->bit_offsets[p->id_count++];
}

/* i번째 필드의 usage. 목록이 모자라면 마지막 usage가 반복된다 (HID 규칙). */
static uint16_t usage_at(const parser_t *p, uint32_t index)
{
    if (p->usage_count > 0) {
        return p->usages[index < p->usage_count ? index : p->usage_count - 1];
    }
    if (p->has_usage_min) {
        return (uint16_t)(p->usage_min + index);
    }
    return 0;
}

static void handle_input(parser_t *p, uint32_t flags, hid_mouse_layout_t *layout)
{
    uint32_t *offset = bit_offset_for(p, p->report_id);
    if (!offset) {
        return;
    }

    /* 32비트를 넘는 값은 다루지 않는다. 위치만 넘기고 기록하지 않는다. */
    const bool in_mouse = p->mouse_depth > 0;
    const bool usable_size = p->report_size >= 1 && p->report_size <= MAX_FIELD_BITS;
    if (in_mouse && usable_size && !(flags & INPUT_CONSTANT)) {
        for (uint32_t i = 0; i < p->report_count && i < MAX_FIELDS_PER_ITEM; i++) {
            const uint32_t field_offset = *offset + i * p->report_size;
            if (field_offset > UINT16_MAX) {
                break;
            }
            const uint16_t usage = usage_at(p, i);
            const hid_field_t field = {
                .bit_offset = (uint16_t)field_offset,
                .bits = (uint8_t)p->report_size,
            };
            if (p->usage_page == PAGE_BUTTON) {
                /* 버튼은 1비트씩 이어진 묶음이다. 첫 버튼의 위치와 개수를 기록한다. */
                if (layout->buttons.bits == 0 && p->report_size == 1) {
                    layout->buttons.bit_offset = field.bit_offset;
                    layout->buttons.bits = (uint8_t)(p->report_count < MAX_BUTTONS ? p->report_count : MAX_BUTTONS);
                }
            } else if (p->usage_page == PAGE_GENERIC_DESKTOP) {
                if (usage == USAGE_X && layout->x.bits == 0) {
                    layout->x = field;
                    /* 마우스 리포트 자신의 ID만 본다. 0은 "ID 없음"이다 (HID에서 ID 0은 쓰지 않는다). */
                    layout->report_id = p->report_id;
                    layout->has_report_id = p->report_id != 0;
                } else if (usage == USAGE_Y && layout->y.bits == 0) {
                    layout->y = field;
                } else if (usage == USAGE_WHEEL && layout->wheel.bits == 0) {
                    layout->wheel = field;
                }
            } else if (p->usage_page == PAGE_CONSUMER) {
                if (usage == USAGE_AC_PAN && layout->pan.bits == 0) {
                    layout->pan = field;
                }
            }
        }
    }
    *offset += p->report_size * p->report_count;
}

bool hid_mouse_parse_descriptor(const uint8_t *desc, size_t len, hid_mouse_layout_t *layout)
{
    parser_t p;
    memset(&p, 0, sizeof(p));
    memset(layout, 0, sizeof(*layout));

    size_t pos = 0;
    while (pos < len) {
        const uint8_t prefix = desc[pos];
        if (prefix == LONG_ITEM_PREFIX) {
            if (pos + 1 >= len) {
                break;
            }
            pos += 3u + desc[pos + 1];
            continue;
        }

        const uint8_t size_code = prefix & 0x03;
        const size_t size = size_code == 3 ? 4 : size_code;
        const uint8_t type = (prefix >> 2) & 0x03;
        const uint8_t tag = (prefix >> 4) & 0x0F;
        if (pos + 1 + size > len) {
            break;
        }

        uint32_t value = 0;
        for (size_t i = 0; i < size; i++) {
            value |= (uint32_t)desc[pos + 1 + i] << (8 * i);
        }
        pos += 1 + size;

        if (type == ITEM_TYPE_GLOBAL) {
            switch (tag) {
            case GLOBAL_USAGE_PAGE:
                p.usage_page = (uint16_t)value;
                break;
            case GLOBAL_REPORT_SIZE:
                p.report_size = value;
                break;
            case GLOBAL_REPORT_COUNT:
                p.report_count = value;
                break;
            case GLOBAL_REPORT_ID:
                p.report_id = (uint8_t)value;
                break;
            default:
                break;
            }
        } else if (type == ITEM_TYPE_LOCAL) {
            if (tag == LOCAL_USAGE && p.usage_count < MAX_LOCAL_USAGES) {
                p.usages[p.usage_count++] = (uint16_t)value;
            } else if (tag == LOCAL_USAGE_MIN) {
                p.usage_min = (uint16_t)value;
                p.has_usage_min = true;
            }
        } else if (type == ITEM_TYPE_MAIN) {
            if (tag == MAIN_COLLECTION) {
                p.depth++;
                const bool is_mouse_app = value == COLLECTION_APPLICATION &&
                                          p.usage_page == PAGE_GENERIC_DESKTOP &&
                                          p.usage_count > 0 && p.usages[p.usage_count - 1] == USAGE_MOUSE;
                if (is_mouse_app && p.mouse_depth == 0) {
                    p.mouse_depth = p.depth;
                }
            } else if (tag == MAIN_END_COLLECTION) {
                if (p.mouse_depth == p.depth) {
                    p.mouse_depth = 0;
                }
                if (p.depth > 0) {
                    p.depth--;
                }
            } else if (tag == MAIN_INPUT) {
                handle_input(&p, value, layout);
            }
            /* local 항목은 main 항목 하나에만 적용된다 */
            p.usage_count = 0;
            p.has_usage_min = false;
        }
    }

    return layout->x.bits > 0 && layout->y.bits > 0;
}

/* 본문의 bit_offset 위치에서 bits개 비트를 꺼낸다 (낮은 비트부터). 범위를 벗어나면 false. */
static bool read_bits(const uint8_t *body, size_t body_len, hid_field_t field, uint32_t *out)
{
    if (field.bits == 0 || field.bits > 32) {
        return false;
    }
    if ((size_t)field.bit_offset + field.bits > body_len * 8) {
        return false;
    }
    uint32_t value = 0;
    for (uint8_t i = 0; i < field.bits; i++) {
        const size_t bit = (size_t)field.bit_offset + i;
        if (body[bit / 8] & (1u << (bit % 8))) {
            value |= 1u << i;
        }
    }
    *out = value;
    return true;
}

static int32_t sign_extend(uint32_t value, uint8_t bits)
{
    if (bits < 32 && (value & (1u << (bits - 1)))) {
        value |= ~0u << bits;
    }
    return (int32_t)value;
}

static int32_t clamp(int32_t value, int32_t low, int32_t high)
{
    return value < low ? low : (value > high ? high : value);
}

bool hid_mouse_decode(const hid_mouse_layout_t *layout, const uint8_t *report, size_t len,
                      hid_mouse_event_t *event)
{
    const uint8_t *body = report;
    size_t body_len = len;
    if (layout->has_report_id) {
        if (len < 1 || report[0] != layout->report_id) {
            return false;
        }
        body = report + 1;
        body_len = len - 1;
    }

    uint32_t raw_x;
    uint32_t raw_y;
    if (!read_bits(body, body_len, layout->x, &raw_x) || !read_bits(body, body_len, layout->y, &raw_y)) {
        return false;
    }

    uint32_t raw = 0;
    event->buttons = read_bits(body, body_len, layout->buttons, &raw) ? (uint8_t)raw : 0;
    event->dx = (int16_t)clamp(sign_extend(raw_x, layout->x.bits), INT16_MIN + 1, INT16_MAX);
    event->dy = (int16_t)clamp(sign_extend(raw_y, layout->y.bits), INT16_MIN + 1, INT16_MAX);
    event->wheel = read_bits(body, body_len, layout->wheel, &raw)
                       ? (int8_t)clamp(sign_extend(raw, layout->wheel.bits), INT8_MIN + 1, INT8_MAX)
                       : 0;
    event->pan = read_bits(body, body_len, layout->pan, &raw)
                     ? (int8_t)clamp(sign_extend(raw, layout->pan.bits), INT8_MIN + 1, INT8_MAX)
                     : 0;
    return true;
}
