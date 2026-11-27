#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * 글자를 키보드 입력으로 바꾼다 (미국식 자판 기준).
 * 장치가 상대 기기에 글자를 "쳐서" 넣을 때 쓴다. ESP-IDF에 의존하지 않아 PC에서도 시험할 수 있다.
 */

/* 조합키 비트 (HID 키보드 리포트의 첫 바이트) */
#define KEYSTROKE_MOD_LEFT_SHIFT 0x02
#define KEYSTROKE_MOD_LEFT_GUI 0x08 /* 윈도우 키, 맥의 Cmd */

#define KEYSTROKE_KEY_ENTER 0x28
#define KEYSTROKE_KEY_R 0x15

/**
 * 글자 하나를 치는 데 필요한 조합키와 키 코드를 돌려준다.
 * 영문자, 숫자, 주소에 쓰이는 기호를 지원한다. 지원하지 않는 글자면 false.
 */
bool keystroke_for_char(char c, uint8_t *modifier, uint8_t *key);

/** 문자열의 모든 글자를 칠 수 있으면 true */
bool keystroke_can_type(const char *text);
