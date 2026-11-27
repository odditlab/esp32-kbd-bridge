#include "slot_fallback.h"

#define NO_SLOT (-1)

void slot_fallback_init(slot_fallback_t *fallback, int slot_count, uint64_t lost_wait_ms, uint64_t try_wait_ms)
{
    fallback->slot_count = slot_count;
    fallback->lost_wait_ms = lost_wait_ms;
    fallback->try_wait_ms = try_wait_ms;
    fallback->last_slot = NO_SLOT;
    slot_fallback_reset(fallback);
}

void slot_fallback_reset(slot_fallback_t *fallback)
{
    fallback->state = SLOT_FALLBACK_WATCHING;
    fallback->was_connected = false;
    fallback->origin = NO_SLOT;
    fallback->trying = NO_SLOT;
    fallback->returning = false;
    fallback->attempts = 0;
    fallback->deadline_ms = 0;
}

void slot_fallback_user_selected(slot_fallback_t *fallback, bool switched)
{
    const bool away = fallback->state == SLOT_FALLBACK_SWITCHING || fallback->state == SLOT_FALLBACK_TRYING;
    if (switched || away) {
        slot_fallback_reset(fallback);
    }
}

/* 진행을 끝내고 지금 슬롯에서 평소처럼 본다 */
static int settle(slot_fallback_t *fallback, int slot, bool connected)
{
    slot_fallback_reset(fallback);
    fallback->last_slot = slot;
    fallback->was_connected = connected;
    return SLOT_FALLBACK_STAY;
}

/* after 다음 번호부터, 원래 슬롯을 뺀 쓰고 있는 슬롯을 찾는다. 없으면 NO_SLOT. */
static int next_candidate(const slot_fallback_t *fallback, int after, uint32_t usable_mask)
{
    for (int slot = after + 1; slot < fallback->slot_count; slot++) {
        if (slot != fallback->origin && (usable_mask & (1u << slot))) {
            return slot;
        }
    }
    return NO_SLOT;
}

/* 다음 슬롯으로, 더 없으면 원래 슬롯으로 전환을 요청한다. 전환할 슬롯을 돌려준다. */
static int advance(slot_fallback_t *fallback, int slot, uint32_t usable_mask)
{
    const int candidate = next_candidate(fallback, fallback->trying, usable_mask);
    if (candidate != NO_SLOT) {
        fallback->state = SLOT_FALLBACK_SWITCHING;
        fallback->trying = candidate;
        fallback->returning = false;
        fallback->attempts = 1;
        return candidate;
    }

    /*
     * 모두 실패했다. 원래 슬롯에서 계속 기다린다. 연결된 적 없음으로 봐서 다시 돌지 않는다.
     * 그 사이 원래 슬롯의 등록이 지워졌으면 돌아가지 않고 지금 슬롯에 있는다.
     */
    const int origin = fallback->origin;
    if (origin == slot || !(usable_mask & (1u << origin))) {
        return settle(fallback, slot, false);
    }
    fallback->state = SLOT_FALLBACK_SWITCHING;
    fallback->returning = true;
    fallback->attempts = 1;
    return origin;
}

/* 요청한 전환이 됐는지 확인한다 */
static int check_switch(slot_fallback_t *fallback, uint64_t now_ms, int slot, uint32_t usable_mask)
{
    const int target = fallback->returning ? fallback->origin : fallback->trying;
    if (slot == target) {
        if (fallback->returning) {
            return settle(fallback, slot, false);
        }
        /* 기한은 전환이 끝난 지금부터 센다. 전환 자체가 몇 초 걸릴 수 있다. */
        fallback->state = SLOT_FALLBACK_TRYING;
        fallback->deadline_ms = now_ms + fallback->try_wait_ms;
        fallback->last_slot = slot;
        return SLOT_FALLBACK_STAY;
    }
    if (fallback->attempts < SLOT_FALLBACK_SWITCH_ATTEMPTS) {
        fallback->attempts++;
        return target;
    }
    /* 계속 실패한다. 돌아가는 중이었으면 지금 슬롯에 있고, 아니면 이 슬롯을 건너뛴다. */
    if (fallback->returning) {
        return settle(fallback, slot, false);
    }
    return advance(fallback, slot, usable_mask);
}

/* 기한이 지났는지. 연결이 맺어져 암호화를 기다리는 중이면 조금 더 기다린다. */
static bool expired(const slot_fallback_t *fallback, uint64_t now_ms, bool link_up)
{
    const uint64_t grace_ms = link_up ? SLOT_FALLBACK_LINK_GRACE_MS : 0;
    return now_ms >= fallback->deadline_ms + grace_ms;
}

int slot_fallback_step(slot_fallback_t *fallback, uint64_t now_ms, int slot, bool link_up, bool connected,
                       uint32_t usable_mask)
{
    if (fallback->state == SLOT_FALLBACK_SWITCHING) {
        return check_switch(fallback, now_ms, slot, usable_mask);
    }

    /* 슬롯이 예상과 다르다: 사용자가 바꿨다. 새 슬롯에서 처음부터 본다. */
    if (slot != fallback->last_slot) {
        slot_fallback_reset(fallback);
        fallback->last_slot = slot;
    }

    switch (fallback->state) {
    case SLOT_FALLBACK_WATCHING:
        if (connected) {
            fallback->was_connected = true;
        } else if (fallback->was_connected) {
            fallback->state = SLOT_FALLBACK_WAITING;
            fallback->origin = slot;
            fallback->deadline_ms = now_ms + fallback->lost_wait_ms;
        }
        return SLOT_FALLBACK_STAY;

    case SLOT_FALLBACK_WAITING:
    case SLOT_FALLBACK_TRYING:
        if (connected) {
            /* 시도하던 슬롯이면 여기 머문다. 여기서 또 끊기면 이 슬롯이 원래 슬롯이 된다. */
            return settle(fallback, slot, true);
        }
        if (!expired(fallback, now_ms, link_up)) {
            return SLOT_FALLBACK_STAY;
        }
        return advance(fallback, slot, usable_mask);

    default:
        return SLOT_FALLBACK_STAY;
    }
}
