/* 글자를 키 입력으로 바꾸는 부분의 단위 시험. 실행 방법은 firmware/README.md 참고. */
#include <assert.h>
#include <stdio.h>

#include "keystroke.h"

static void expect(char c, uint8_t want_modifier, uint8_t want_key)
{
    uint8_t modifier = 0xFF;
    uint8_t key = 0xFF;
    assert(keystroke_for_char(c, &modifier, &key));
    assert(modifier == want_modifier && key == want_key);
}

int main(void)
{
    const uint8_t shift = KEYSTROKE_MOD_LEFT_SHIFT;

    /* 영문자 */
    expect('a', 0, 0x04);
    expect('r', 0, KEYSTROKE_KEY_R);
    expect('z', 0, 0x1D);
    expect('A', shift, 0x04);
    expect('Z', shift, 0x1D);

    /* 숫자: 1~9 다음에 0이 온다 */
    expect('1', 0, 0x1E);
    expect('9', 0, 0x26);
    expect('0', 0, 0x27);

    /* 주소에 쓰이는 기호 */
    expect(':', shift, 0x33);
    expect('/', 0, 0x38);
    expect('.', 0, 0x37);
    expect('-', 0, 0x2D);
    expect('_', shift, 0x2D);
    expect('#', shift, 0x20);
    expect('?', shift, 0x38);
    expect('=', 0, 0x2E);
    expect('&', shift, 0x24);
    expect('%', shift, 0x22);

    /* 지원하지 않는 글자 */
    uint8_t modifier;
    uint8_t key;
    assert(!keystroke_for_char('\n', &modifier, &key));
    assert(!keystroke_for_char('\\', &modifier, &key));
    assert(!keystroke_for_char((char)0xEA, &modifier, &key)); /* 한글의 첫 바이트 */

    assert(keystroke_can_type("https://github.com/odditlab/esp32-kbd-bridge/blob/main/tools/windows/README.md"));
    assert(keystroke_can_type(""));
    assert(!keystroke_can_type("https://example.com/\xED\x95\x9C"));

    puts("keystroke: all tests passed");
    return 0;
}
