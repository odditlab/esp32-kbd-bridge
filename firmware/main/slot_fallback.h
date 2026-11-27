#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * 연결이 끊긴 채로 오래 있으면 다른 슬롯으로 넘어가는 규칙.
 *
 * 휴대폰처럼 들고 나가는 기기는 수신 거리를 벗어나 끊길 수 있다. 그 슬롯에서 계속 기다리는 대신,
 * 정해진 시간이 지나면 쓰고 있는 다른 슬롯을 번호순으로 하나씩 시도한다.
 *
 *   1. 연결돼 있다가 끊기면 그 슬롯(원래 슬롯)에서 lost_wait_ms 동안 다시 연결되기를 기다린다.
 *   2. 그래도 안 되면 원래 슬롯을 뺀 쓰고 있는 슬롯을 번호순으로 try_wait_ms씩 시도한다.
 *   3. 어느 슬롯에서든 연결되면 거기 머문다.
 *   4. 모두 실패하면 원래 슬롯으로 돌아가 계속 기다린다. 다시 돌지 않는다.
 *
 * 연결된 적이 없는 슬롯에서는 동작하지 않는다 (전원을 켠 직후, 사용자가 방금 바꾼 슬롯).
 * 사용자가 슬롯을 바꾸면 진행 중이던 것을 그만둔다.
 *
 * 전환이 실패하면 몇 번 다시 시도하고, 그래도 안 되면 그 슬롯을 건너뛴다.
 * 기한이 됐을 때 상대 기기가 막 연결해 암호화하는 중이면 잠깐 더 기다린다.
 *
 * 여기에는 규칙만 있다. 실제 전환은 부르는 쪽이 한다. ESP-IDF에 의존하지 않는 순수 C다.
 */

/** slot_fallback_step()이 "지금 슬롯에 그대로 있는다"는 뜻으로 돌려주는 값 */
#define SLOT_FALLBACK_STAY (-1)

typedef enum {
    SLOT_FALLBACK_WATCHING, /* 평소. 연결이 끊기는지 본다 */
    SLOT_FALLBACK_WAITING,  /* 끊겼다. 원래 슬롯에서 다시 연결되기를 기다린다 */
    SLOT_FALLBACK_SWITCHING, /* 전환을 요청했다. 실제로 바뀌었는지 다음에 확인한다 */
    SLOT_FALLBACK_TRYING,   /* 다른 슬롯에서 연결을 기다린다 */
} slot_fallback_state_t;

/** 전환이 실패했을 때 같은 슬롯으로 다시 요청하는 횟수 (처음 요청 포함) */
#define SLOT_FALLBACK_SWITCH_ATTEMPTS 3

/** 기한이 됐는데 연결이 맺어져 암호화를 기다리는 중이면 더 기다려 주는 시간 */
#define SLOT_FALLBACK_LINK_GRACE_MS 10000

typedef struct {
    int slot_count;
    uint64_t lost_wait_ms;
    uint64_t try_wait_ms;

    slot_fallback_state_t state;
    int last_slot;        /* 지난번에 본 슬롯. 바뀌었으면 누군가 전환한 것이다 */
    bool was_connected;   /* last_slot에서 연결된 적이 있는지 */
    int origin;           /* 끊긴 슬롯 */
    int trying;           /* 지금 시도하는(또는 마지막으로 시도한) 슬롯 */
    bool returning;       /* SWITCHING에서: 원래 슬롯으로 돌아가는 전환인지 */
    int attempts;         /* SWITCHING에서: 같은 슬롯으로 전환을 요청한 횟수 */
    uint64_t deadline_ms; /* 지금 단계를 끝내는 시각 */
} slot_fallback_t;

/** 처음 상태로 만든다. slot_count는 슬롯의 수(32 이하)다. */
void slot_fallback_init(slot_fallback_t *fallback, int slot_count, uint64_t lost_wait_ms, uint64_t try_wait_ms);

/** 진행 중이던 것을 그만두고, 지금 슬롯을 "연결된 적 없음"으로 본다 (페어링을 지웠을 때 등). */
void slot_fallback_reset(slot_fallback_t *fallback);

/**
 * 사용자가 슬롯을 골랐을 때 부른다. switched는 슬롯이 실제로 바뀌었는지다.
 * 다른 슬롯을 시도하던 중이면 그만두고 지금 슬롯에 머문다. 원래 슬롯에서 기다리던 중에
 * 같은 슬롯을 다시 고른 것은 무시한다.
 */
void slot_fallback_user_selected(slot_fallback_t *fallback, bool switched);

/**
 * 주기적으로 부른다.
 *
 * @param now_ms      현재 시각 (계속 늘어나는 값)
 * @param slot        지금 슬롯
 * @param link_up     지금 슬롯에 연결이 맺어져 있는지 (암호화 전이라도 true)
 * @param connected   지금 슬롯에 암호화된 연결이 있어 입력을 보낼 수 있는지
 * @param usable_mask 쓰고 있는 슬롯. 비트 n이 1이면 슬롯 n을 시도해도 된다
 * @return 전환할 슬롯, 또는 SLOT_FALLBACK_STAY. 슬롯을 돌려주면 부르는 쪽이 그 슬롯으로 전환한다.
 *         전환이 실패했으면 다음에 부를 때 slot이 그대로이므로 같은 슬롯을 다시 돌려준다.
 */
int slot_fallback_step(slot_fallback_t *fallback, uint64_t now_ms, int slot, bool link_up, bool connected,
                       uint32_t usable_mask);
