/* 키보드 단축키 판별의 단위 시험. 실행 방법은 firmware/README.md 참고. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hotkey.h"

#define LCTRL 0x01
#define LSHIFT 0x02
#define LALT 0x04
#define LGUI 0x08
#define RCTRL 0x10
#define RSHIFT 0x20
#define RALT 0x40

#define K_A 0x04
#define K_I 0x0c
#define K_M 0x10
#define K_T 0x17
#define K_W 0x1a
#define K_1 0x1e
#define K_2 0x1f
#define K_3 0x20
#define K_4 0x21

#define SELECT (RCTRL | LSHIFT)
#define FORGET (RCTRL | LALT | LSHIFT)
#define HOLD HOTKEY_FORGET_HOLD_MS

static hotkey_t h;
static uint8_t out[KEYMAP_REPORT_LEN];

/* 조합키와 키 두 개까지로 리포트를 만들어 넣는다 */
static hotkey_event_t feed(uint64_t now, uint8_t mods, uint8_t key1, uint8_t key2)
{
    const uint8_t in[KEYMAP_REPORT_LEN] = {mods, 0, key1, key2};
    return hotkey_feed(&h, now, in, out);
}

static void expect_out(uint8_t mods, uint8_t key1, uint8_t key2)
{
    const uint8_t want[KEYMAP_REPORT_LEN] = {mods, 0, key1, key2};
    assert(memcmp(out, want, sizeof(want)) == 0);
}

static void expect(hotkey_event_t event, hotkey_action_t action, int value)
{
    assert(event.action == action);
    if (action != HOTKEY_NONE) {
        assert(event.value == value);
    }
}

static void start(void)
{
    hotkey_init(&h, 3);
}

/* 방금의 feed가 "눌렀다 뗌"을 따로 보내라고 하지 않았다 */
static void expect_no_tap(void)
{
    uint8_t tap[KEYMAP_REPORT_LEN];
    assert(!hotkey_take_tap(&h, tap));
}

/* 방금의 feed가 out보다 먼저 보낼 리포트를 남겼다. 한 번만 꺼낼 수 있다. */
static void expect_tap(uint8_t mods, uint8_t key1, uint8_t key2)
{
    uint8_t tap[KEYMAP_REPORT_LEN];
    const uint8_t want[KEYMAP_REPORT_LEN] = {mods, 0, key1, key2};
    assert(hotkey_take_tap(&h, tap));
    assert(memcmp(tap, want, sizeof(want)) == 0);
    assert(!hotkey_take_tap(&h, tap));
}

/* 단축키가 아닌 입력은 그대로 지나간다 */
static void test_plain_keys_pass(void)
{
    start();
    expect(feed(0, 0, K_1, 0), HOTKEY_NONE, 0);
    expect_out(0, K_1, 0);
    expect(feed(1, LSHIFT, K_1, K_A), HOTKEY_NONE, 0);
    expect_out(LSHIFT, K_1, K_A);
    expect(feed(2, 0, 0, 0), HOTKEY_NONE, 0);
    expect_out(0, 0, 0);
}

/* 오른쪽 Ctrl + Shift + 숫자: 슬롯 전환. 숫자 키도, 조합키도 상대 기기에 보내지 않는다. */
static void test_switch_slot(void)
{
    start();
    expect(feed(0, SELECT, 0, 0), HOTKEY_NONE, 0);
    expect_out(0, 0, 0);
    expect(feed(1, SELECT, K_2, 0), HOTKEY_SWITCH_SLOT, 1);
    expect_out(0, 0, 0);
    /* 누르고 있는 동안 다시 알리지 않는다 */
    expect(feed(2, SELECT, K_2, 0), HOTKEY_NONE, 0);
    expect_out(0, 0, 0);
    /* 조합키를 먼저 떼도 숫자는 새지 않는다. 단축키로 썼으므로 눌렀다 뗌도 보내지 않는다. */
    expect(feed(3, 0, K_2, 0), HOTKEY_NONE, 0);
    expect_out(0, 0, 0);
    expect_no_tap();
    expect(feed(4, 0, 0, 0), HOTKEY_NONE, 0);
    /* 뗀 뒤에는 보통 키다 */
    expect(feed(5, 0, K_2, 0), HOTKEY_NONE, 0);
    expect_out(0, K_2, 0);
}

/* Shift는 어느 쪽이든, 둘 다여도 된다 */
static void test_either_shift(void)
{
    start();
    expect(feed(0, RCTRL | RSHIFT, K_1, 0), HOTKEY_SWITCH_SLOT, 0);
    feed(1, 0, 0, 0);
    expect(feed(2, RCTRL | LSHIFT | RSHIFT, K_3, 0), HOTKEY_SWITCH_SLOT, 2);
}

/* 슬롯 수를 넘는 숫자는 단축키가 아니다 */
static void test_slot_out_of_range(void)
{
    start();
    expect(feed(0, SELECT, K_4, 0), HOTKEY_NONE, 0);
    expect_out(SELECT, K_4, 0);
}

/* 조합키가 다르면 단축키가 아니다 */
static void test_wrong_modifiers(void)
{
    const uint8_t wrong[] = {
        LCTRL | LSHIFT,         /* 왼쪽 Ctrl */
        RCTRL,                  /* Shift 없음 */
        RCTRL | LCTRL | LSHIFT, /* Ctrl 둘 다 */
        SELECT | LGUI,
        SELECT | RALT,          /* 한/영 */
        LSHIFT,
        RCTRL | LALT,           /* 지우기 조합에서 Shift 없음 */
        FORGET | RALT,
        FORGET | LCTRL,
    };
    for (size_t i = 0; i < sizeof(wrong); i++) {
        start();
        expect(feed(0, wrong[i], K_1, 0), HOTKEY_NONE, 0);
        expect_out(wrong[i], K_1, 0);
        expect(feed(1, wrong[i], K_1, K_W), HOTKEY_NONE, 0);
        expect_out(wrong[i], K_1, K_W);
        expect(hotkey_tick(&h, 10 * HOLD), HOTKEY_NONE, 0);
    }
}

/* 글자 키로 기기 종류를 고른다 */
static void test_set_type(void)
{
    const struct {
        uint8_t key;
        device_type_t type;
    } cases[] = {
        {K_W, DEVICE_TYPE_WINDOWS},
        {K_M, DEVICE_TYPE_MAC},
        {K_I, DEVICE_TYPE_IOS},
        {K_A, DEVICE_TYPE_ANDROID},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        start();
        expect(feed(0, SELECT, cases[i].key, 0), HOTKEY_SET_TYPE, cases[i].type);
        expect_out(0, 0, 0);
    }
    /* 다른 글자는 그대로 전달한다 (예: 브라우저의 탭 다시 열기) */
    start();
    expect(feed(0, SELECT, K_T, 0), HOTKEY_NONE, 0);
    expect_out(SELECT, K_T, 0);
}

/* 먼저 누르고 있던 키에 조합키를 더한 것은 단축키가 아니다 */
static void test_key_held_before_chord(void)
{
    start();
    feed(0, 0, K_1, 0);
    expect(feed(1, SELECT, K_1, 0), HOTKEY_NONE, 0);
    /* 조합키는 다음에 무엇이 눌리는지 볼 때까지 쥐고 있다 */
    expect_out(0, K_1, 0);
}

/* 단축키로 쓴 키만 빼고, 함께 눌린 다른 키는 앞으로 당겨 보낸다 */
static void test_other_keys_kept(void)
{
    start();
    feed(0, SELECT, K_T, 0);
    expect(feed(1, SELECT, K_T, K_1), HOTKEY_SWITCH_SLOT, 0);
    expect_out(SELECT, K_T, 0);
    expect(feed(2, SELECT, K_1, K_T), HOTKEY_NONE, 0);
    expect_out(SELECT, K_T, 0);
}

/* 지우기는 정해진 시간 동안 누르고 있어야 하고 한 번만 알린다 */
static void test_forget_needs_hold(void)
{
    start();
    expect(feed(100, FORGET, K_2, 0), HOTKEY_NONE, 0);
    expect_out(0, 0, 0);
    expect(hotkey_tick(&h, 100 + HOLD - 1), HOTKEY_NONE, 0);
    expect(hotkey_tick(&h, 100 + HOLD), HOTKEY_FORGET_SLOT, 1);
    expect(hotkey_tick(&h, 100 + 5 * HOLD), HOTKEY_NONE, 0);
    /* 계속 누르고 있어도 숫자는 새지 않고, 다시 지우지도 않는다 */
    expect(feed(100 + 6 * HOLD, FORGET, K_2, 0), HOTKEY_NONE, 0);
    expect_out(0, 0, 0);
    expect(hotkey_tick(&h, 100 + 20 * HOLD), HOTKEY_NONE, 0);
}

/* 일찍 떼면 지우지 않는다. 슬롯 전환으로 바뀌지도 않는다. */
static void test_forget_released_early(void)
{
    start();
    feed(0, FORGET, K_1, 0);
    expect(feed(HOLD / 2, FORGET, 0, 0), HOTKEY_NONE, 0);
    expect(hotkey_tick(&h, 5 * HOLD), HOTKEY_NONE, 0);

    /* 조합키를 하나 떼도 취소된다. Alt를 떼서 전환 조합이 돼도 전환하지 않는다. */
    start();
    feed(0, FORGET, K_1, 0);
    expect(feed(HOLD / 2, SELECT, K_1, 0), HOTKEY_NONE, 0);
    expect_out(0, 0, 0);
    expect(hotkey_tick(&h, 5 * HOLD), HOTKEY_NONE, 0);
    /* 다시 Alt를 눌러도 이어서 세지 않는다 */
    expect(feed(HOLD, FORGET, K_1, 0), HOTKEY_NONE, 0);
    expect(hotkey_tick(&h, 5 * HOLD), HOTKEY_NONE, 0);
}

/* 시각을 읽은 뒤에 키가 눌렸으면(now가 누른 시각보다 이르면) 지우지 않는다 */
static void test_forget_tick_before_press(void)
{
    start();
    feed(5000, FORGET, K_1, 0);
    expect(hotkey_tick(&h, 4999), HOTKEY_NONE, 0);
    expect(hotkey_tick(&h, 0), HOTKEY_NONE, 0);
    expect(hotkey_tick(&h, 5000 + HOLD), HOTKEY_FORGET_SLOT, 0);
}

/* Shift를 떼거나, 키보드가 뽑혀 모든 키가 떼어지면 취소된다 */
static void test_forget_cancelled(void)
{
    start();
    feed(0, FORGET, K_1, 0);
    feed(HOLD / 2, RCTRL | LALT, K_1, 0);
    expect(hotkey_tick(&h, 5 * HOLD), HOTKEY_NONE, 0);

    start();
    feed(0, FORGET, K_1, 0);
    feed(HOLD / 2, 0, 0, 0);
    expect(hotkey_tick(&h, 5 * HOLD), HOTKEY_NONE, 0);
}

/* 숫자를 하나 더 누르면 나중 것으로 처음부터 다시 센다 */
static void test_forget_second_digit(void)
{
    start();
    feed(0, FORGET, K_1, 0);
    expect(feed(HOLD - 1, FORGET, K_1, K_3), HOTKEY_NONE, 0);
    expect_out(0, 0, 0);
    expect(hotkey_tick(&h, HOLD), HOTKEY_NONE, 0);
    expect(hotkey_tick(&h, 2 * HOLD - 1), HOTKEY_FORGET_SLOT, 2);
}

/* 떼었다가 다시 누르면 다시 동작한다 */
static void test_press_again(void)
{
    start();
    expect(feed(0, SELECT, K_1, 0), HOTKEY_SWITCH_SLOT, 0);
    feed(1, SELECT, 0, 0);
    expect(feed(2, SELECT, K_1, 0), HOTKEY_SWITCH_SLOT, 0);
}

/* 슬롯 수는 1~9로 맞춘다 */
static void test_slot_count_clamped(void)
{
    hotkey_init(&h, 0);
    assert(h.slot_count == 1);
    hotkey_init(&h, 100);
    assert(h.slot_count == 9);
    expect(feed(0, SELECT, K_1 + 8, 0), HOTKEY_SWITCH_SLOT, 8);
    feed(1, 0, 0, 0);
    /* 숫자 0은 슬롯이 아니다 */
    expect(feed(2, SELECT, K_1 + 9, 0), HOTKEY_NONE, 0);
}

/* 지우기 조합에서 글자 키는 단축키가 아니다 */
static void test_forget_ignores_letters(void)
{
    start();
    expect(feed(0, FORGET, K_W, 0), HOTKEY_NONE, 0);
    expect_out(FORGET, K_W, 0);
    expect(hotkey_tick(&h, 5 * HOLD), HOTKEY_NONE, 0);
}

/* 전환 조합으로 누른 숫자에 Alt를 더해도 지우기가 되지 않는다 */
static void test_switch_then_alt(void)
{
    start();
    expect(feed(0, SELECT, K_1, 0), HOTKEY_SWITCH_SLOT, 0);
    expect(feed(1, FORGET, K_1, 0), HOTKEY_NONE, 0);
    expect(hotkey_tick(&h, 5 * HOLD), HOTKEY_NONE, 0);
}

/* 키보드가 "모름"을 보낸 리포트는 그대로 넘기고, 그 뒤 눌려 있던 키를 새 키로 보지 않는다 */
static void test_rollover_error(void)
{
    start();
    feed(0, 0, K_1, 0);
    const uint8_t error[KEYMAP_REPORT_LEN] = {SELECT, 0, 1, 1, 1, 1, 1, 1};
    expect(hotkey_feed(&h, 1, error, out), HOTKEY_NONE, 0);
    assert(memcmp(out, error, sizeof(error)) == 0);
    expect(feed(2, SELECT, K_1, 0), HOTKEY_NONE, 0);
    expect_out(0, K_1, 0);
}

/* in과 out이 같은 버퍼여도 된다 */
static void test_in_place(void)
{
    start();
    uint8_t report[KEYMAP_REPORT_LEN] = {SELECT, 0, K_T, K_3};
    expect(hotkey_feed(&h, 0, report, report), HOTKEY_SWITCH_SLOT, 2);
    /* 단축키와 다른 키가 한 리포트에 함께 오면 단축키로 본다. 조합키는 보내지 않는다. */
    const uint8_t want[KEYMAP_REPORT_LEN] = {0, 0, K_T};
    assert(memcmp(report, want, sizeof(want)) == 0);
}

/* 오른쪽 Ctrl만 눌렀다 떼면(한자 키로 쓰는 경우) 뗄 때 눌렀다 뗀 것으로 보낸다 */
static void test_rctrl_tap(void)
{
    start();
    expect(feed(0, RCTRL, 0, 0), HOTKEY_NONE, 0);
    expect_out(0, 0, 0);
    expect_no_tap();
    expect(feed(1, 0, 0, 0), HOTKEY_NONE, 0);
    expect_tap(RCTRL, 0, 0);
    expect_out(0, 0, 0);
    /* 다음 입력에는 남지 않는다 */
    feed(2, 0, K_T, 0);
    expect_no_tap();
    expect_out(0, K_T, 0);
}

/* 오른쪽 Ctrl에 단축키가 아닌 키를 누르면 그때 Ctrl을 함께 보내고 평소처럼 동작한다 */
static void test_rctrl_with_plain_key(void)
{
    start();
    feed(0, RCTRL, 0, 0);
    expect_out(0, 0, 0);
    feed(1, RCTRL, K_T, 0);
    expect_out(RCTRL, K_T, 0);
    expect_no_tap();
    feed(2, RCTRL, 0, 0);
    expect_out(RCTRL, 0, 0);
    /* 한 번 보낸 뒤에는 Shift를 더해도 그대로 보낸다 */
    feed(3, SELECT, 0, 0);
    expect_out(SELECT, 0, 0);
    feed(4, 0, 0, 0);
    expect_out(0, 0, 0);
    expect_no_tap();
}

/* 조합키를 하나씩 누르고 숫자를 누른 뒤 하나씩 떼도, 상대 기기에는 아무것도 가지 않는다 */
static void test_chord_step_by_step(void)
{
    start();
    feed(0, RCTRL, 0, 0);
    expect_out(0, 0, 0);
    feed(1, RCTRL | RSHIFT, 0, 0);
    expect_out(0, 0, 0);
    expect(feed(2, RCTRL | RSHIFT, K_2, 0), HOTKEY_SWITCH_SLOT, 1);
    expect_out(0, 0, 0);
    feed(3, RCTRL | RSHIFT, 0, 0);
    expect_out(0, 0, 0);
    /* Ctrl을 먼저 떼도 Shift는 뗄 때까지 보내지 않는다 */
    feed(4, RSHIFT, 0, 0);
    expect_out(0, 0, 0);
    expect_no_tap();
    feed(5, 0, 0, 0);
    expect_out(0, 0, 0);
    expect_no_tap();
    /* 그 뒤의 Shift는 보통 Shift다 */
    feed(6, RSHIFT, K_2, 0);
    expect_out(RSHIFT, K_2, 0);
}

/* 지우기 조합의 Alt도 쥐고 있는다 */
static void test_forget_chord_step_by_step(void)
{
    start();
    feed(0, RCTRL, 0, 0);
    feed(1, RCTRL | LALT, 0, 0);
    expect_out(0, 0, 0);
    feed(2, FORGET, 0, 0);
    expect_out(0, 0, 0);
    feed(3, FORGET, K_1, 0);
    expect_out(0, 0, 0);
    expect(hotkey_tick(&h, 3 + HOLD), HOTKEY_FORGET_SLOT, 0);
    feed(4 + HOLD, 0, 0, 0);
    expect_out(0, 0, 0);
    expect_no_tap();
}

/* Shift를 오른쪽 Ctrl보다 먼저 눌렀으면 Shift는 이미 전달됐다. Ctrl만 쥐고 있는다. */
static void test_shift_before_rctrl(void)
{
    start();
    feed(0, LSHIFT, 0, 0);
    expect_out(LSHIFT, 0, 0);
    feed(1, SELECT, 0, 0);
    expect_out(LSHIFT, 0, 0);
    expect(feed(2, SELECT, K_1, 0), HOTKEY_SWITCH_SLOT, 0);
    expect_out(LSHIFT, 0, 0);
    feed(3, 0, 0, 0);
    expect_out(0, 0, 0);
    expect_no_tap();
}

/* 오른쪽 Ctrl + Shift를 키 없이 눌렀다 떼면, Ctrl을 뗄 때 쥐고 있던 것을 눌렀다 뗀 것으로 보낸다 */
static void test_chord_tap_without_key(void)
{
    /* Shift를 먼저 뗀 경우: Shift는 보낸 적이 없으니 Ctrl만 보낸다 */
    start();
    feed(0, RCTRL, 0, 0);
    feed(1, SELECT, 0, 0);
    feed(2, RCTRL, 0, 0);
    expect_out(0, 0, 0);
    expect_no_tap();
    feed(3, 0, 0, 0);
    expect_tap(RCTRL, 0, 0);
    expect_out(0, 0, 0);

    /* Ctrl을 먼저 뗀 경우: 둘 다 눌린 것을 보내고, 아직 누르고 있는 Shift는 이어서 보낸다 */
    start();
    feed(0, SELECT, 0, 0);
    feed(1, LSHIFT, 0, 0);
    expect_tap(SELECT, 0, 0);
    expect_out(LSHIFT, 0, 0);
    feed(2, 0, 0, 0);
    expect_out(0, 0, 0);
    expect_no_tap();
}

/* 단축키를 쓴 뒤 오른쪽 Ctrl을 누른 채 다른 키를 눌러도 조합키는 보내지 않는다 */
static void test_plain_key_after_hotkey(void)
{
    start();
    expect(feed(0, SELECT, K_1, 0), HOTKEY_SWITCH_SLOT, 0);
    feed(1, SELECT, 0, 0);
    /* 조합키 없이 글자만 가면 엉뚱한 입력이 되므로, 그 키도 뗄 때까지 보내지 않는다 */
    feed(2, SELECT, K_T, 0);
    expect_out(0, 0, 0);
    /* 이어서 다른 슬롯으로 바꿀 수 있다 */
    feed(3, SELECT, 0, 0);
    expect(feed(4, SELECT, K_3, 0), HOTKEY_SWITCH_SLOT, 2);
    expect_out(0, 0, 0);
}

/* 오른쪽 Ctrl을 떼는 것과 다른 키를 누르는 것이 한 리포트에 오면, 눌렀다 뗌에는 그 키를 넣지 않는다 */
static void test_tap_excludes_new_key(void)
{
    start();
    feed(0, RCTRL, 0, 0);
    feed(1, 0, K_T, 0);
    expect_tap(RCTRL, 0, 0);
    expect_out(0, K_T, 0);

    /* 먼저 누르고 있던 키는 눌렀다 뗌에도 그대로 있다 */
    start();
    feed(0, 0, K_A, 0);
    feed(1, RCTRL, K_A, 0);
    expect_out(0, K_A, 0);
    feed(2, 0, K_A, K_T);
    expect_tap(RCTRL, K_A, 0);
    expect_out(0, K_A, K_T);
}

/* Shift 둘을 하나씩 떼어도 남는 것이 없다 */
static void test_both_shifts_released_one_by_one(void)
{
    start();
    feed(0, RCTRL, 0, 0);
    feed(1, RCTRL | LSHIFT | RSHIFT, 0, 0);
    expect(feed(2, RCTRL | LSHIFT | RSHIFT, K_1, 0), HOTKEY_SWITCH_SLOT, 0);
    feed(3, RCTRL | RSHIFT, K_1, 0);
    expect_out(0, 0, 0);
    feed(4, RSHIFT, 0, 0);
    expect_out(0, 0, 0);
    feed(5, 0, 0, 0);
    expect_out(0, 0, 0);
    expect_no_tap();
    feed(6, LSHIFT, K_T, 0);
    expect_out(LSHIFT, K_T, 0);
}

/* 단축키가 될 수 없는 조합키(왼쪽 Ctrl, 한/영, GUI)가 더해지면 쥐고 있던 것을 보낸다 */
static void test_breaking_modifier(void)
{
    const uint8_t breakers[] = {LCTRL, RALT, LGUI};
    for (size_t i = 0; i < sizeof(breakers); i++) {
        start();
        feed(0, SELECT, 0, 0);
        expect_out(0, 0, 0);
        feed(1, SELECT | breakers[i], 0, 0);
        expect_out(SELECT | breakers[i], 0, 0);
        feed(2, 0, 0, 0);
        expect_out(0, 0, 0);
        expect_no_tap();
    }
}

/* 왼쪽 Ctrl과 다른 조합키는 건드리지 않는다 */
static void test_other_modifiers_untouched(void)
{
    start();
    feed(0, LCTRL, 0, 0);
    expect_out(LCTRL, 0, 0);
    feed(1, LCTRL | LSHIFT, 0, 0);
    expect_out(LCTRL | LSHIFT, 0, 0);
    feed(2, LALT, 0, 0);
    expect_out(LALT, 0, 0);
    feed(3, 0, 0, 0);
    expect_no_tap();
}

/* "모름" 리포트에서도 쥐고 있는 조합키는 보내지 않는다 */
static void test_rollover_error_while_withheld(void)
{
    start();
    feed(0, SELECT, 0, 0);
    const uint8_t error[KEYMAP_REPORT_LEN] = {SELECT, 0, 1, 1, 1, 1, 1, 1};
    const uint8_t want[KEYMAP_REPORT_LEN] = {0, 0, 1, 1, 1, 1, 1, 1};
    hotkey_feed(&h, 1, error, out);
    assert(memcmp(out, want, sizeof(want)) == 0);
    expect_no_tap();
}

int main(void)
{
    test_plain_keys_pass();
    test_switch_slot();
    test_either_shift();
    test_slot_out_of_range();
    test_wrong_modifiers();
    test_set_type();
    test_key_held_before_chord();
    test_other_keys_kept();
    test_forget_needs_hold();
    test_forget_released_early();
    test_forget_tick_before_press();
    test_forget_cancelled();
    test_forget_second_digit();
    test_press_again();
    test_slot_count_clamped();
    test_forget_ignores_letters();
    test_switch_then_alt();
    test_rollover_error();
    test_in_place();
    test_rctrl_tap();
    test_rctrl_with_plain_key();
    test_chord_step_by_step();
    test_forget_chord_step_by_step();
    test_shift_before_rctrl();
    test_chord_tap_without_key();
    test_plain_key_after_hotkey();
    test_tap_excludes_new_key();
    test_both_shifts_released_one_by_one();
    test_breaking_modifier();
    test_other_modifiers_untouched();
    test_rollover_error_while_withheld();
    printf("hotkey: 모든 시험 통과\n");
    return 0;
}
