/* 키 변환 단위 시험. 실행 방법은 firmware/README.md 참고. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "keymap.h"

static void expect(device_type_t type, const uint8_t in[8], const uint8_t want[8], bool want_changed)
{
    uint8_t out[8];
    const bool changed = keymap_convert(type, in, out);
    assert(changed == want_changed);
    assert(memcmp(out, want, 8) == 0);
}

int main(void)
{
    const uint8_t idle[8] = {0};
    const uint8_t right_alt[8] = {0x40, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t lang1[8] = {0, 0, 0x90, 0, 0, 0, 0, 0};
    const uint8_t ctrl_space[8] = {0x01, 0, 0x2C, 0, 0, 0, 0, 0};
    const uint8_t letter_a[8] = {0x02, 0, 0x04, 0, 0, 0, 0, 0}; /* Shift+A */

    /* 윈도우와 안드로이드는 아무것도 바꾸지 않는다 */
    expect(DEVICE_TYPE_WINDOWS, right_alt, right_alt, false);
    expect(DEVICE_TYPE_WINDOWS, lang1, lang1, false);
    expect(DEVICE_TYPE_ANDROID, right_alt, right_alt, false);
    expect(DEVICE_TYPE_ANDROID, lang1, lang1, false);

    /* 맥과 아이패드는 한/영(오른쪽 Alt 또는 LANG1)을 Ctrl+Space로 바꾼다 */
    expect(DEVICE_TYPE_MAC, right_alt, ctrl_space, true);
    expect(DEVICE_TYPE_MAC, lang1, ctrl_space, true);
    expect(DEVICE_TYPE_IPAD, right_alt, ctrl_space, true);
    expect(DEVICE_TYPE_IPAD, lang1, ctrl_space, true);

    /* 다른 키는 건드리지 않는다 */
    expect(DEVICE_TYPE_MAC, idle, idle, false);
    expect(DEVICE_TYPE_MAC, letter_a, letter_a, false);

    /* 다른 키와 함께 눌러도 그 키는 남는다. Space는 빈자리에 들어간다 */
    const uint8_t a_and_alt[8] = {0x42, 0, 0x04, 0, 0, 0, 0, 0};
    const uint8_t a_ctrl_space[8] = {0x03, 0, 0x04, 0x2C, 0, 0, 0, 0};
    expect(DEVICE_TYPE_MAC, a_and_alt, a_ctrl_space, true);

    /* LANG1이 있던 자리가 비고 그 자리에 Space가 들어간다 */
    const uint8_t a_lang1[8] = {0, 0, 0x04, 0x90, 0, 0, 0, 0};
    const uint8_t a_space[8] = {0x01, 0, 0x04, 0x2C, 0, 0, 0, 0};
    expect(DEVICE_TYPE_MAC, a_lang1, a_space, true);

    /* 이미 Space를 누르고 있으면 하나만 둔다 */
    const uint8_t space_alt[8] = {0x40, 0, 0x2C, 0, 0, 0, 0, 0};
    expect(DEVICE_TYPE_MAC, space_alt, ctrl_space, true);

    /* 6키가 다 찬 상태에서 오른쪽 Alt: Space를 넣을 자리가 없으면 Ctrl도 누르지 않는다 */
    const uint8_t full_alt[8] = {0x40, 0, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09};
    const uint8_t full[8] = {0x00, 0, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09};
    expect(DEVICE_TYPE_MAC, full_alt, full, true);

    /* 같은 버퍼로 넘겨도 된다 */
    uint8_t in_place[8];
    memcpy(in_place, right_alt, 8);
    assert(keymap_convert(DEVICE_TYPE_MAC, in_place, in_place));
    assert(memcmp(in_place, ctrl_space, 8) == 0);

    /* 이름 */
    assert(strcmp(device_type_name(DEVICE_TYPE_WINDOWS), "Win") == 0);
    assert(strcmp(device_type_name(DEVICE_TYPE_ANDROID), "Android") == 0);
    assert(strcmp(device_type_name(DEVICE_TYPE_COUNT), "?") == 0);
    assert(strcmp(device_type_name((device_type_t)-1), "?") == 0);

    puts("keymap: all tests passed");
    return 0;
}
