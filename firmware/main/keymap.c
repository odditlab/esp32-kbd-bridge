#include "keymap.h"

#include <string.h>

/* 조합키 바이트의 비트 */
#define MOD_LEFT_CTRL 0x01
#define MOD_RIGHT_ALT 0x40

/* HID 키 코드 */
#define KEY_NONE 0x00
#define KEY_SPACE 0x2C
#define KEY_LANG1 0x90 /* 한/영 */

#define KEYS_OFFSET 2
#define KEYS_COUNT (KEYMAP_REPORT_LEN - KEYS_OFFSET)

static const char *const TYPE_NAMES[DEVICE_TYPE_COUNT] = {
    [DEVICE_TYPE_WINDOWS] = "Win",
    [DEVICE_TYPE_MAC] = "Mac",
    [DEVICE_TYPE_IPAD] = "iPad",
    [DEVICE_TYPE_ANDROID] = "Android",
};

const char *device_type_name(device_type_t type)
{
    return (unsigned)type < DEVICE_TYPE_COUNT ? TYPE_NAMES[type] : "?";
}

/* 키 목록에서 key를 지운다. 지웠으면 true. */
static bool remove_key(uint8_t *keys, uint8_t key)
{
    bool removed = false;
    for (int i = 0; i < KEYS_COUNT; i++) {
        if (keys[i] == key) {
            keys[i] = KEY_NONE;
            removed = true;
        }
    }
    return removed;
}

/* 키 목록에 key를 넣는다. 이미 있거나 빈자리에 넣었으면 true, 6칸이 다 찼으면 false. */
static bool add_key(uint8_t *keys, uint8_t key)
{
    for (int i = 0; i < KEYS_COUNT; i++) {
        if (keys[i] == key) {
            return true;
        }
    }
    for (int i = 0; i < KEYS_COUNT; i++) {
        if (keys[i] == KEY_NONE) {
            keys[i] = key;
            return true;
        }
    }
    return false;
}

/* 한/영 키를 Ctrl+Space로 바꾼다 (맥, 아이패드의 입력 소스 전환 단축키) */
static bool hangul_to_ctrl_space(uint8_t *report)
{
    uint8_t *keys = report + KEYS_OFFSET;
    bool pressed = remove_key(keys, KEY_LANG1);
    if (report[0] & MOD_RIGHT_ALT) {
        report[0] &= (uint8_t)~MOD_RIGHT_ALT;
        pressed = true;
    }
    if (!pressed) {
        return false;
    }
    /* 6칸이 다 차서 Space를 넣지 못하면 Ctrl도 누르지 않는다. Ctrl만 가면 다른 단축키가 된다. */
    if (add_key(keys, KEY_SPACE)) {
        report[0] |= MOD_LEFT_CTRL;
    }
    return true;
}

bool keymap_convert(device_type_t type, const uint8_t *in, uint8_t *out)
{
    if (out != in) {
        memcpy(out, in, KEYMAP_REPORT_LEN);
    }
    switch (type) {
    case DEVICE_TYPE_MAC:
    case DEVICE_TYPE_IPAD:
        return hangul_to_ctrl_space(out);
    default:
        return false;
    }
}
