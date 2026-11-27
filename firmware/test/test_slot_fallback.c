/* 슬롯 넘어가기 규칙의 단위 시험. 실행 방법은 firmware/README.md 참고. */
#include <assert.h>
#include <stdio.h>

#include "slot_fallback.h"

#define SLOTS 3
#define LOST_MS 300000
#define TRY_MS 30000
#define GRACE_MS SLOT_FALLBACK_LINK_GRACE_MS
#define ALL 0x7u
#define STAY SLOT_FALLBACK_STAY

static slot_fallback_t f;

static void start(void)
{
    slot_fallback_init(&f, SLOTS, LOST_MS, TRY_MS);
}

/* 연결이 맺어지지 않은 상태(link_up == connected)로 한 번 부른다 */
static int step(uint64_t now, int slot, bool connected, uint32_t mask)
{
    return slot_fallback_step(&f, now, slot, connected, connected, mask);
}

/* 슬롯 slot에서 연결됐다가 시각 1에 끊기고, 기한이 돼서 첫 전환을 요청받는 데까지 간다 */
static int lose(int slot, uint32_t mask)
{
    start();
    assert(step(0, slot, true, mask) == STAY);
    assert(step(1, slot, false, mask) == STAY);
    assert(f.state == SLOT_FALLBACK_WAITING);
    assert(step(LOST_MS, slot, false, mask) == STAY);
    return step(1 + LOST_MS, slot, false, mask);
}

/* 연결된 적 없는 슬롯에서는 아무리 기다려도 넘어가지 않는다 */
static void test_never_connected(void)
{
    start();
    assert(step(0, 2, false, ALL) == STAY);
    assert(step(LOST_MS * 10, 2, false, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);
}

/* 이슈 3번의 예시: 슬롯 3이 끊기면 5분 뒤 슬롯 1, 실패하면 슬롯 2, 실패하면 슬롯 3으로 돌아온다 */
static void test_full_cycle(void)
{
    assert(lose(2, ALL) == 0);

    /* 30초는 전환이 끝난 것을 본 때부터 센다 */
    const uint64_t t1 = LOST_MS + 2000;
    assert(step(t1, 0, false, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_TRYING);
    assert(step(t1 + TRY_MS - 1, 0, false, ALL) == STAY);
    assert(step(t1 + TRY_MS, 0, false, ALL) == 1);

    const uint64_t t2 = t1 + TRY_MS + 5;
    assert(step(t2, 1, false, ALL) == STAY);
    assert(step(t2 + TRY_MS - 1, 1, false, ALL) == STAY);
    assert(step(t2 + TRY_MS, 1, false, ALL) == 2); /* 원래 슬롯으로 */

    /* 돌아온 뒤에는 다시 돌지 않는다 */
    const uint64_t t3 = t2 + TRY_MS + 5;
    assert(step(t3, 2, false, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);
    assert(step(t3 + LOST_MS * 10, 2, false, ALL) == STAY);

    /* 다시 연결됐다가 끊기면 처음부터 다시 동작한다 */
    const uint64_t t4 = t3 + LOST_MS * 10;
    assert(step(t4, 2, true, ALL) == STAY);
    assert(step(t4 + 1, 2, false, ALL) == STAY);
    assert(step(t4 + 1 + LOST_MS, 2, false, ALL) == 0);
}

/* 5분 안에 다시 연결되면 넘어가지 않고, 다음에 끊기면 5분을 처음부터 센다 */
static void test_reconnect_in_time(void)
{
    start();
    step(0, 1, true, ALL);
    step(10, 1, false, ALL);
    assert(step(LOST_MS - 100, 1, true, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);
    assert(step(LOST_MS, 1, false, ALL) == STAY);
    assert(step(LOST_MS * 2 - 1, 1, false, ALL) == STAY);
    assert(step(LOST_MS * 2, 1, false, ALL) == 0);
}

/* 시도한 슬롯에서 연결되면 거기 머문다. 거기서 끊기면 그 슬롯이 원래 슬롯이 된다. */
static void test_stays_where_connected(void)
{
    assert(lose(2, ALL) == 0);
    assert(step(2 + LOST_MS, 0, false, ALL) == STAY);
    assert(step(3 + LOST_MS, 0, true, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);
    assert(step(LOST_MS * 5, 0, true, ALL) == STAY);

    const uint64_t t = LOST_MS * 5 + 1;
    assert(step(t, 0, false, ALL) == STAY);
    assert(step(t + LOST_MS, 0, false, ALL) == 1); /* 슬롯 1이 원래 슬롯이므로 슬롯 2부터 */
}

/* 전환을 확인하는 바로 그때 이미 연결돼 있어도 머문다 */
static void test_connected_right_after_switch(void)
{
    assert(lose(2, ALL) == 0);
    assert(step(2 + LOST_MS, 0, true, ALL) == STAY);
    assert(step(3 + LOST_MS, 0, true, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);
    assert(f.was_connected);
}

/* 쓰지 않는 슬롯은 건너뛴다 */
static void test_skips_unused(void)
{
    assert(lose(0, 0x5u) == 2); /* 슬롯 1, 3만 쓴다 */
    assert(step(2 + LOST_MS, 2, false, 0x5u) == STAY);
    assert(step(2 + LOST_MS + TRY_MS, 2, false, 0x5u) == 0);
}

/* 다른 슬롯이 없으면 그대로 있고, 다시 세지도 않는다 */
static void test_no_other_slot(void)
{
    assert(lose(1, 0x2u) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);
    assert(step(LOST_MS * 3, 1, false, 0x2u) == STAY);
}

/* 기다리는 중에 사용자가 다른 슬롯으로 바꾸면 그만둔다 */
static void test_manual_switch_while_waiting(void)
{
    start();
    step(0, 2, true, ALL);
    step(1, 2, false, ALL);
    slot_fallback_user_selected(&f, true);
    assert(step(100, 1, false, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);
    assert(step(LOST_MS * 2, 1, false, ALL) == STAY);

    /* 알려 주지 않아도 슬롯이 달라진 것을 보고 그만둔다 */
    start();
    step(0, 2, true, ALL);
    step(1, 2, false, ALL);
    assert(step(100, 1, false, ALL) == STAY);
    assert(step(LOST_MS * 2, 1, false, ALL) == STAY);
}

/* 기다리는 중에 같은 슬롯을 다시 고른 것은 무시한다 */
static void test_same_slot_tap_while_waiting(void)
{
    start();
    step(0, 2, true, ALL);
    step(1, 2, false, ALL);
    slot_fallback_user_selected(&f, false);
    assert(f.state == SLOT_FALLBACK_WAITING);
    assert(step(1 + LOST_MS, 2, false, ALL) == 0);
}

/* 다른 슬롯을 시도하는 중에 사용자가 슬롯을 고르면(같은 슬롯이어도) 그만두고 거기 머문다 */
static void test_user_select_while_trying(void)
{
    assert(lose(2, ALL) == 0);
    assert(step(2 + LOST_MS, 0, false, ALL) == STAY);
    slot_fallback_user_selected(&f, false); /* 지금 시도 중인 슬롯 1을 누름 */
    assert(step(LOST_MS * 4, 0, false, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);

    assert(lose(2, ALL) == 0);
    assert(step(2 + LOST_MS, 0, false, ALL) == STAY);
    slot_fallback_user_selected(&f, true); /* 슬롯 2로 바꿈 */
    assert(step(LOST_MS * 4, 1, false, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);
}

/* 전환이 실패하면 같은 슬롯을 다시 요청하고, 성공하면 이어 간다 */
static void test_switch_retry(void)
{
    assert(lose(2, ALL) == 0);
    assert(step(2 + LOST_MS, 2, false, ALL) == 0); /* 여전히 슬롯 3: 다시 요청 */
    assert(step(3 + LOST_MS, 0, false, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_TRYING);
}

/* 전환이 계속 실패하면 그 슬롯을 건너뛰고 다음 슬롯으로, 마지막엔 원래 슬롯에 있는다 */
static void test_switch_keeps_failing(void)
{
    assert(lose(2, ALL) == 0); /* 1번째 요청 */
    uint64_t t = 2 + LOST_MS;
    for (int i = 2; i <= SLOT_FALLBACK_SWITCH_ATTEMPTS; i++) {
        assert(step(t++, 2, false, ALL) == 0);
    }
    assert(step(t++, 2, false, ALL) == 1); /* 슬롯 1을 포기하고 슬롯 2로 */
    for (int i = 2; i <= SLOT_FALLBACK_SWITCH_ATTEMPTS; i++) {
        assert(step(t++, 2, false, ALL) == 1);
    }
    /* 더 시도할 슬롯이 없고 이미 원래 슬롯이다 */
    assert(step(t++, 2, false, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);
    assert(step(t + LOST_MS * 2, 2, false, ALL) == STAY);
}

/* 중간 슬롯으로의 전환만 실패해도 원래 슬롯으로 돌아온다 */
static void test_mid_cycle_failure_returns_to_origin(void)
{
    assert(lose(2, ALL) == 0);
    uint64_t t = 2 + LOST_MS;
    assert(step(t, 0, false, ALL) == STAY);
    t += TRY_MS;
    assert(step(t++, 0, false, ALL) == 1);
    for (int i = 2; i <= SLOT_FALLBACK_SWITCH_ATTEMPTS; i++) {
        assert(step(t++, 0, false, ALL) == 1); /* 슬롯 2로의 전환이 계속 실패 */
    }
    assert(step(t++, 0, false, ALL) == 2); /* 원래 슬롯으로 */
    assert(step(t++, 2, false, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);
}

/* 원래 슬롯으로 돌아가는 전환이 계속 실패하면 지금 슬롯에서 멈춘다 */
static void test_return_keeps_failing(void)
{
    assert(lose(1, 0x3u) == 0);
    uint64_t t = 2 + LOST_MS;
    assert(step(t, 0, false, 0x3u) == STAY);
    t += TRY_MS;
    assert(step(t++, 0, false, 0x3u) == 1); /* 돌아가기 1번째 */
    for (int i = 2; i <= SLOT_FALLBACK_SWITCH_ATTEMPTS; i++) {
        assert(step(t++, 0, false, 0x3u) == 1);
    }
    assert(step(t++, 0, false, 0x3u) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);
    assert(step(t + LOST_MS * 2, 0, false, 0x3u) == STAY);
}

/* 도는 사이 원래 슬롯의 등록이 지워지면 돌아가지 않는다 */
static void test_origin_unpaired_mid_cycle(void)
{
    assert(lose(2, ALL) == 0);
    uint64_t t = 2 + LOST_MS;
    assert(step(t, 0, false, ALL) == STAY);
    t += TRY_MS;
    assert(step(t, 0, false, 0x1u) == STAY); /* 슬롯 2, 3이 지워짐 */
    assert(f.state == SLOT_FALLBACK_WATCHING);
}

/* 도는 사이 후보 슬롯의 등록이 지워지면 그 슬롯은 건너뛴다 */
static void test_candidate_unpaired_mid_cycle(void)
{
    assert(lose(2, ALL) == 0);
    uint64_t t = 2 + LOST_MS;
    assert(step(t, 0, false, ALL) == STAY);
    t += TRY_MS;
    assert(step(t, 0, false, 0x5u) == 2); /* 슬롯 2가 지워짐: 바로 원래 슬롯으로 */
}

/* 기한이 됐을 때 연결이 맺어져 암호화 중이면 조금 더 기다린다 */
static void test_link_grace(void)
{
    start();
    step(0, 2, true, ALL);
    step(1, 2, false, ALL);
    const uint64_t deadline = 1 + LOST_MS;
    assert(slot_fallback_step(&f, deadline, 2, true, false, ALL) == STAY);
    assert(slot_fallback_step(&f, deadline + GRACE_MS - 1, 2, true, false, ALL) == STAY);
    /* 암호화가 끝나면 머문다 */
    assert(slot_fallback_step(&f, deadline + GRACE_MS - 1, 2, true, true, ALL) == STAY);
    assert(f.state == SLOT_FALLBACK_WATCHING);

    /* 끝내 암호화되지 않으면 넘어간다 */
    start();
    step(0, 2, true, ALL);
    step(1, 2, false, ALL);
    assert(slot_fallback_step(&f, deadline + GRACE_MS - 1, 2, true, false, ALL) == STAY);
    assert(slot_fallback_step(&f, deadline + GRACE_MS, 2, true, false, ALL) == 0);
}

/* 초기화하면 연결된 적 없음으로 본다 */
static void test_reset(void)
{
    start();
    step(0, 0, true, ALL);
    slot_fallback_reset(&f);
    assert(step(1, 0, false, ALL) == STAY);
    assert(step(LOST_MS * 2, 0, false, ALL) == STAY);
}

/* 슬롯이 32개여도 마지막 슬롯까지 본다 */
static void test_many_slots(void)
{
    slot_fallback_init(&f, 32, LOST_MS, TRY_MS);
    const uint32_t mask = 0x80000001u;
    step(0, 0, true, mask);
    step(1, 0, false, mask);
    assert(step(1 + LOST_MS, 0, false, mask) == 31);
}

int main(void)
{
    test_never_connected();
    test_full_cycle();
    test_reconnect_in_time();
    test_stays_where_connected();
    test_connected_right_after_switch();
    test_skips_unused();
    test_no_other_slot();
    test_manual_switch_while_waiting();
    test_same_slot_tap_while_waiting();
    test_user_select_while_trying();
    test_switch_retry();
    test_switch_keeps_failing();
    test_mid_cycle_failure_returns_to_origin();
    test_return_keeps_failing();
    test_origin_unpaired_mid_cycle();
    test_candidate_unpaired_mid_cycle();
    test_link_grace();
    test_reset();
    test_many_slots();
    printf("slot_fallback: 모든 시험 통과\n");
    return 0;
}
