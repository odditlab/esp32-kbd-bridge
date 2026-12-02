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
 * 단축키로 쓴 글자·숫자 키는 뗄 때까지 상대 기기에 보내지 않는다. 먼저 눌린 Ctrl, Shift, Alt는 그대로 보낸다.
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
    uint8_t forget_key;                       /* 지우려고 누르고 있는 숫자 키. 없으면 0 */
    int forget_slot;
    uint64_t forget_since_ms;
} hotkey_t;

/** slot_count는 1~9. 숫자 키 1부터 slot_count까지만 슬롯으로 본다. */
void hotkey_init(hotkey_t *hotkey, int slot_count);

/**
 * 키보드에서 받은 리포트 하나를 처리한다.
 * out에는 상대 기기로 보낼 리포트(단축키로 쓴 키를 뺀 것)를 쓴다. in과 out은 같은 버퍼여도 된다.
 * 슬롯 전환과 기기 종류 단축키는 키를 누르는 순간 여기서 돌려준다. 지우기는 hotkey_tick()이 돌려준다.
 */
hotkey_event_t hotkey_feed(hotkey_t *hotkey, uint64_t now_ms, const uint8_t *in, uint8_t *out);

/**
 * 주기적으로 부른다. 지우기 단축키를 충분히 오래 누르고 있었으면 HOTKEY_FORGET_SLOT을 한 번 돌려준다.
 * now_ms가 키를 누른 시각보다 이르면(시각을 읽은 뒤에 키가 눌렸으면) 아무것도 돌려주지 않는다.
 */
hotkey_event_t hotkey_tick(hotkey_t *hotkey, uint64_t now_ms);
