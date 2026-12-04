#include "hotkey.h"

#include <string.h>

#define KEY_COUNT (KEYMAP_REPORT_LEN - 2)
#define KEYS_OFFSET 2

/* 리포트 첫 바이트의 조합키 비트 */
#define MOD_LCTRL 0x01
#define MOD_LSHIFT 0x02
#define MOD_LALT 0x04
#define MOD_LGUI 0x08
#define MOD_RCTRL 0x10
#define MOD_RSHIFT 0x20
#define MOD_RALT 0x40
#define MOD_RGUI 0x80
#define MOD_SHIFTS (MOD_LSHIFT | MOD_RSHIFT)
/* 오른쪽 Ctrl을 쥐고 있는 동안 함께 쥐는 조합키: 단축키 조합에 들어가는 것 */
#define MOD_CHORD_PARTS (MOD_SHIFTS | MOD_LALT)
/* 함께 눌리면 단축키가 될 수 없는 조합키 */
#define MOD_BREAKERS (MOD_LCTRL | MOD_LGUI | MOD_RALT | MOD_RGUI)

/* HID 키 코드 */
#define KEY_ROLLOVER_ERROR 0x01
#define KEY_A 0x04
#define KEY_I 0x0c
#define KEY_M 0x10
#define KEY_W 0x1a
#define KEY_1 0x1e

typedef enum {
    CHORD_NONE,
    CHORD_SELECT, /* 오른쪽 Ctrl + Shift */
    CHORD_FORGET, /* 오른쪽 Ctrl + 왼쪽 Alt + Shift */
} chord_t;

static chord_t chord_of(uint8_t mods)
{
    if ((mods & MOD_SHIFTS) == 0) {
        return CHORD_NONE;
    }
    switch (mods & (uint8_t)~MOD_SHIFTS) {
    case MOD_RCTRL:
        return CHORD_SELECT;
    case MOD_RCTRL | MOD_LALT:
        return CHORD_FORGET;
    default:
        return CHORD_NONE;
    }
}

static bool contains(const uint8_t *keys, uint8_t key)
{
    for (int i = 0; i < KEY_COUNT; i++) {
        if (keys[i] == key) {
            return true;
        }
    }
    return false;
}

/* 숫자 키면 슬롯 번호(0부터), 아니면 -1 */
static int slot_of(const hotkey_t *hotkey, uint8_t key)
{
    const int slot = (int)key - KEY_1;
    return slot >= 0 && slot < hotkey->slot_count ? slot : -1;
}

/* 기기 종류를 고르는 글자 키면 그 종류, 아니면 -1 */
static int type_of(uint8_t key)
{
    switch (key) {
    case KEY_W:
        return DEVICE_TYPE_WINDOWS;
    case KEY_M:
        return DEVICE_TYPE_MAC;
    case KEY_I:
        return DEVICE_TYPE_IOS;
    case KEY_A:
        return DEVICE_TYPE_ANDROID;
    default:
        return -1;
    }
}

static void swallow(hotkey_t *hotkey, uint8_t key)
{
    for (int i = 0; i < KEY_COUNT; i++) {
        if (hotkey->swallowed[i] == 0) {
            hotkey->swallowed[i] = key;
            return;
        }
    }
}

/*
 * 상대 기기에 보내지 않고 쥐고 있을 조합키(hotkey->withheld)를 이번 리포트에 맞게 고친다.
 * 오른쪽 Ctrl을 키 없이 눌렀다 뗐으면, 눌렀다 뗀 것으로 보내야 할 조합키를 돌려준다. 아니면 0.
 */
static uint8_t update_withheld(hotkey_t *hotkey, uint8_t mods, bool hotkey_pressed, bool plain_pressed)
{
    const uint8_t pressed = mods & (uint8_t)~hotkey->prev_mods;
    const uint8_t held_before = hotkey->withheld;
    uint8_t tap_mods = 0;
    hotkey->prev_mods = mods;

    /* 뗀 조합키는 더 쥐고 있을 것이 없다 */
    hotkey->withheld &= mods;

    if (hotkey->deciding && (mods & MOD_RCTRL) == 0) {
        hotkey->deciding = false;
        if (!hotkey->used) {
            /* 단축키가 아니었다. 쥐고 있던 것을 눌렀다 뗀 것으로 보내고, 아직 누르고 있는 것은 이어서 보낸다. */
            tap_mods = held_before;
            hotkey->withheld = 0;
        }
    }
    if (pressed & MOD_RCTRL) {
        hotkey->deciding = true;
        hotkey->used = false;
        hotkey->withheld |= MOD_RCTRL;
    }
    if (!hotkey->deciding) {
        return tap_mods;
    }

    hotkey->withheld |= pressed & MOD_CHORD_PARTS;
    if (hotkey_pressed) {
        hotkey->used = true;
    } else if (!hotkey->used && (plain_pressed || (mods & MOD_BREAKERS) != 0)) {
        /* 단축키가 아니다. 쥐고 있던 것을 지금 보내고, 오른쪽 Ctrl을 뗄 때까지 평소처럼 전달한다. */
        hotkey->deciding = false;
        hotkey->withheld = 0;
    }
    return tap_mods;
}

void hotkey_init(hotkey_t *hotkey, int slot_count)
{
    memset(hotkey, 0, sizeof(*hotkey));
    hotkey->slot_count = slot_count < 1 ? 1 : (slot_count > 9 ? 9 : slot_count);
}

hotkey_event_t hotkey_feed(hotkey_t *hotkey, uint64_t now_ms, const uint8_t *in, uint8_t *out)
{
    hotkey_event_t event = {HOTKEY_NONE, 0};
    uint8_t report[KEYMAP_REPORT_LEN];
    memcpy(report, in, sizeof(report));
    const uint8_t *keys = report + KEYS_OFFSET;

    /*
     * 키를 너무 많이 눌러 키보드가 "모름"을 보낸 리포트는 그대로 넘기고 상태를 바꾸지 않는다.
     * 여기서 상태를 바꾸면 그 뒤에 계속 눌려 있던 키를 새로 누른 것으로 잘못 본다.
     */
    hotkey->has_tap = false;
    if (contains(keys, KEY_ROLLOVER_ERROR)) {
        report[0] &= (uint8_t)~hotkey->withheld;
        memcpy(out, report, sizeof(report));
        return event;
    }

    /* 뗀 키는 잊는다 */
    for (int i = 0; i < KEY_COUNT; i++) {
        if (hotkey->swallowed[i] != 0 && !contains(keys, hotkey->swallowed[i])) {
            hotkey->swallowed[i] = 0;
        }
    }

    const chord_t chord = chord_of(report[0]);
    /* 지우기는 조합키와 숫자 키를 그대로 누르고 있는 동안만 유효하다 */
    if (hotkey->forget_key != 0 && (chord != CHORD_FORGET || !contains(keys, hotkey->forget_key))) {
        hotkey->forget_key = 0;
    }

    /* 새로 눌린 키만 단축키로 본다. 먼저 누르고 있던 키에 조합키를 더한 것은 단축키가 아니다. */
    bool hotkey_pressed = false;
    bool plain_pressed = false;
    for (int i = 0; i < KEY_COUNT; i++) {
        const uint8_t key = keys[i];
        if (key == 0 || contains(hotkey->prev_keys, key) || contains(hotkey->swallowed, key)) {
            continue;
        }
        /* 단축키를 쓴 뒤 오른쪽 Ctrl을 누른 채 누른 키: 조합키를 쥐고 있어서 글자만 가게 되므로 보내지 않는다 */
        const bool after_hotkey = hotkey->deciding && hotkey->used && (report[0] & MOD_RCTRL) != 0;
        const int slot = slot_of(hotkey, key);
        if (chord == CHORD_NONE) {
            if (after_hotkey) {
                swallow(hotkey, key);
            } else {
                plain_pressed = true;
            }
            continue;
        }
        if (chord == CHORD_FORGET) {
            if (slot < 0) {
                if (after_hotkey) {
                    swallow(hotkey, key);
                } else {
                    plain_pressed = true;
                }
                continue;
            }
            swallow(hotkey, key);
            hotkey_pressed = true;
            /* 숫자 두 개를 함께 누르면 나중 것으로 다시 센다 */
            hotkey->forget_key = key;
            hotkey->forget_slot = slot;
            hotkey->forget_since_ms = now_ms;
            continue;
        }
        const int type = type_of(key);
        if (slot < 0 && type < 0) {
            if (after_hotkey) {
                swallow(hotkey, key);
            } else {
                plain_pressed = true;
            }
            continue;
        }
        swallow(hotkey, key);
        hotkey_pressed = true;
        /* 한 리포트에 단축키가 둘이면 나중 것만 남는다 */
        event.action = slot >= 0 ? HOTKEY_SWITCH_SLOT : HOTKEY_SET_TYPE;
        event.value = slot >= 0 ? slot : type;
    }

    memcpy(hotkey->prev_keys, keys, KEY_COUNT);

    const uint8_t tap_mods = update_withheld(hotkey, report[0], hotkey_pressed, plain_pressed);
    report[0] &= (uint8_t)~hotkey->withheld;

    /* 단축키로 쓴 키를 빼고, 남은 키를 앞으로 당긴다 */
    uint8_t kept[KEY_COUNT] = {0};
    int count = 0;
    for (int i = 0; i < KEY_COUNT; i++) {
        if (keys[i] != 0 && !contains(hotkey->swallowed, keys[i])) {
            kept[count++] = keys[i];
        }
    }
    memcpy(report + KEYS_OFFSET, kept, KEY_COUNT);
    if (tap_mods != 0) {
        /* 눌렀다 뗌에는 직전까지 눌려 있던 키만 넣는다. 이번에 새로 눌린 키를 넣으면 Ctrl과 함께 누른 것이 된다. */
        memcpy(hotkey->tap, report, sizeof(report));
        hotkey->tap[0] |= tap_mods;
        memcpy(hotkey->tap + KEYS_OFFSET, hotkey->prev_sent, KEY_COUNT);
        hotkey->has_tap = true;
    }
    memcpy(hotkey->prev_sent, kept, KEY_COUNT);
    memcpy(out, report, sizeof(report));
    return event;
}

bool hotkey_take_tap(hotkey_t *hotkey, uint8_t *out)
{
    if (!hotkey->has_tap) {
        return false;
    }
    hotkey->has_tap = false;
    memcpy(out, hotkey->tap, sizeof(hotkey->tap));
    return true;
}

hotkey_event_t hotkey_tick(hotkey_t *hotkey, uint64_t now_ms)
{
    hotkey_event_t event = {HOTKEY_NONE, 0};
    /*
     * 부르는 쪽이 시각을 먼저 읽고 나서 다른 태스크가 키 누름을 기록했으면 now_ms가 더 이르다.
     * 그때 빼면 부호 없는 수라 아주 큰 값이 되어 누르자마자 지우게 된다.
     */
    if (hotkey->forget_key != 0 && now_ms >= hotkey->forget_since_ms &&
        now_ms - hotkey->forget_since_ms >= HOTKEY_FORGET_HOLD_MS) {
        event.action = HOTKEY_FORGET_SLOT;
        event.value = hotkey->forget_slot;
        /* 한 번만 알린다. 키는 뗄 때까지 계속 보내지 않는다. */
        hotkey->forget_key = 0;
    }
    return event;
}
