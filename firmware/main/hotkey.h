#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "keymap.h"

/*
 * 키보드 단축키로 어댑터를 조작한다. 화면이 없어도 슬롯을 고르고 지울 수 있게 하려는 것이다.
 *
 *   오른쪽 Ctrl + Shift + 1~3            그 슬롯으로 전환
 *   오른쪽 Ctrl + Shift + W / M / I / A  지금 슬롯의 기기 종류를 Win / Mac / iOS / Android로
 *   오른쪽 Ctrl + 왼쪽 Alt + Shift + 1~3  그 슬롯의 페어링을 지움 (HOTKEY_FORGET_HOLD_MS 동안 누르고 있어야 한다)
 *
 * Shift는 어느 쪽이든 된다. 왼쪽 Ctrl, 오른쪽 Alt(한/영), GUI 키가 함께 눌려 있으면 단축키로 보지 않는다.
 * 그래서 왼쪽 Ctrl로 누르는 프로그램의 단축키는 그대로 상대 기기에 전달된다.
 *
 * 단축키로 쓴 글자·숫자 키는 뗄 때까지 상대 기기에 보내지 않는다.
 *
 * 단축키에 쓴 조합키도 보내지 않는다. 그러려고 오른쪽 Ctrl은 누른 순간에 보내지 않고 쥐고 있다가,
 * 다음에 무엇이 오는지 보고 정한다. 쥐고 있는 동안 누른 Shift와 왼쪽 Alt도 함께 쥔다.
 *
 *   단축키 글자·숫자가 눌림                   쥐고 있던 조합키를 뗄 때까지 보내지 않는다. 오른쪽 Ctrl을 뗄 때까지는
 *                                             그 뒤에 누른 다른 키도 보내지 않는다 (조합키 없이 글자만 가지 않게)
 *   다른 키가 눌림                            그 키와 함께 보내고, 그 뒤로는 평소처럼 전달한다
 *   왼쪽 Ctrl, 한/영, GUI가 눌림              단축키가 될 수 없으므로 바로 보낸다
 *   아무 키도 누르지 않고 오른쪽 Ctrl을 뗌     눌렀다 뗀 것으로 보낸다 (hotkey_take_tap)
 *
 * 조합키를 그대로 보내면 생기는 일: 슬롯을 바꾸면 손을 떼는 것이 전달되지 않아 떠난 기기에 Shift가
 * 눌린 채 남았고, 윈도우 PowerShell은 오른쪽 Ctrl + Shift만으로 화면에 '@'를 찍었다 (2026-12-04).
 *
 * 알려진 한계
 *   - 오른쪽 Ctrl을 누른 채 마우스만 쓰면(Ctrl + 클릭, Ctrl + 휠) Ctrl이 전달되지 않는다. 이 모듈은 키보드
 *     입력만 본다. 오른쪽 Ctrl은 혼자 누르고 있는 동안에는 상대 기기에 보이지 않고, 뗄 때 눌렀다 뗀 것으로만 간다.
 *   - 오른쪽 Ctrl보다 Shift나 왼쪽 Alt를 먼저 누르면 그것은 이미 전달된 뒤다.
 *   - 오른쪽 Ctrl에 다른 키를 눌러 조합키가 전달된 뒤에 Shift와 단축키 글자를 누르면, 단축키는 동작하고
 *     조합키는 전달된 채다. 슬롯을 떠날 때 "모두 뗌"을 보내는 것(ble_kbd.c)이 이것을 정리한다.
 *   - 단축키를 쓴 뒤 오른쪽 Ctrl만 떼고 Shift를 계속 누르고 있으면, 그 Shift는 뗄 때까지 전달되지 않는다.
 *
 * 하드웨어와 무관한 순수 함수라서 PC에서 시험할 수 있다. 여러 태스크에서 부르려면 부르는 쪽이 잠가야 한다.
 */

/* 페어링을 지우려면 이만큼 누르고 있어야 한다. 화면이 없으면 되물을 수 없어서 실수를 이것으로 막는다. */
#define HOTKEY_FORGET_HOLD_MS 1000

typedef enum {
    HOTKEY_NONE = 0,
    HOTKEY_SWITCH_SLOT, /* value: 슬롯 (0부터) */
    HOTKEY_SET_TYPE,    /* value: device_type_t */
    HOTKEY_FORGET_SLOT, /* value: 슬롯 (0부터) */
} hotkey_action_t;

typedef struct {
    hotkey_action_t action;
    int value;
} hotkey_event_t;

typedef struct {
    int slot_count;
    uint8_t prev_keys[KEYMAP_REPORT_LEN - 2]; /* 직전 리포트에서 눌려 있던 키 */
    uint8_t swallowed[KEYMAP_REPORT_LEN - 2]; /* 단축키로 쓴 키. 뗄 때까지 보내지 않는다. 빈 칸은 0 */
    uint8_t prev_sent[KEYMAP_REPORT_LEN - 2]; /* 직전에 상대 기기로 보낸 키 */
    uint8_t prev_mods;                        /* 직전 리포트의 조합키 */
    uint8_t withheld;                         /* 상대 기기에 보내지 않고 쥐고 있는 조합키 */
    bool deciding;                            /* 오른쪽 Ctrl을 쥔 채 다음 입력을 기다리는 중 */
    bool used;                                /* 이번에 오른쪽 Ctrl을 누른 뒤 단축키를 썼다 */
    bool has_tap;                             /* tap에 out보다 먼저 보낼 리포트가 있다 */
    uint8_t tap[KEYMAP_REPORT_LEN];
    uint8_t forget_key;                       /* 지우려고 누르고 있는 숫자 키. 없으면 0 */
    int forget_slot;
    uint64_t forget_since_ms;
} hotkey_t;

/** slot_count는 1~9. 숫자 키 1부터 slot_count까지만 슬롯으로 본다. */
void hotkey_init(hotkey_t *hotkey, int slot_count);

/**
 * 키보드에서 받은 리포트 하나를 처리한다.
 * out에는 상대 기기로 보낼 리포트(단축키로 쓴 키와 쥐고 있는 조합키를 뺀 것)를 쓴다. in과 out은 같은 버퍼여도 된다.
 * 부른 뒤에는 hotkey_take_tap()으로 out보다 먼저 보낼 리포트가 있는지 확인한다.
 * 슬롯 전환과 기기 종류 단축키는 키를 누르는 순간 여기서 돌려준다. 지우기는 hotkey_tick()이 돌려준다.
 */
hotkey_event_t hotkey_feed(hotkey_t *hotkey, uint64_t now_ms, const uint8_t *in, uint8_t *out);

/**
 * 직전의 hotkey_feed()가 "쥐고 있던 조합키를 눌렀다 뗌"을 남겼으면 그 눌린 상태의 리포트를 out에 쓰고
 * true를 돌려준다. 부르는 쪽은 이것을 먼저 보내고, 이어서 hotkey_feed()의 out을 보낸다. 한 번만 꺼낼 수 있다.
 */
bool hotkey_take_tap(hotkey_t *hotkey, uint8_t *out);

/**
 * 주기적으로 부른다. 지우기 단축키를 충분히 오래 누르고 있었으면 HOTKEY_FORGET_SLOT을 한 번 돌려준다.
 * now_ms가 키를 누른 시각보다 이르면(시각을 읽은 뒤에 키가 눌렸으면) 아무것도 돌려주지 않는다.
 */
hotkey_event_t hotkey_tick(hotkey_t *hotkey, uint64_t now_ms);
