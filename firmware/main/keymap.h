#pragma once

#include <stdbool.h>
#include <stdint.h>

/* 키보드 부트 프로토콜 리포트: 조합키 1 + 예약 1 + 키 6 */
#define KEYMAP_REPORT_LEN 8

/** 슬롯에 연결하는 상대 기기의 종류. 저장되는 값이므로 순서를 바꾸지 않는다. */
typedef enum {
    DEVICE_TYPE_WINDOWS = 0,
    DEVICE_TYPE_MAC,
    DEVICE_TYPE_IOS, /* 아이폰과 아이패드. 예전 이름은 iPad였고 저장되는 값은 같다 */
    DEVICE_TYPE_ANDROID,
    DEVICE_TYPE_COUNT,
} device_type_t;

/** 화면에 표시하는 짧은 이름 (영문). 범위를 벗어난 값은 "?"다. */
const char *device_type_name(device_type_t type);

/**
 * 키보드에서 받은 리포트를 상대 기기의 종류에 맞게 바꾼다.
 *
 * - 윈도우, 안드로이드: 그대로 보낸다. `한/영` 키를 스스로 처리한다.
 * - 맥, iOS(아이폰, 아이패드): `한/영` 키를 Ctrl+Space(입력 소스 전환 단축키)로 바꾼다.
 *
 * `한/영` 키는 키보드에 따라 오른쪽 Alt 또는 LANG1(0x90)로 들어온다. 둘 다 `한/영`으로 본다.
 * 그래서 맥과 iOS에서는 오른쪽 Alt(오른쪽 Option)를 쓸 수 없다.
 *
 * in과 out은 KEYMAP_REPORT_LEN 바이트이고 같은 버퍼여도 된다.
 * 리포트를 바꿨으면 true를 돌려준다.
 */
bool keymap_convert(device_type_t type, const uint8_t *in, uint8_t *out);
