#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "keymap.h"

/* 문자열 버퍼 길이 (끝의 0 포함). 더 긴 값은 잘라서 담는다. */
#define HOST_INFO_TEXT_LEN 32

/** 기기 종류를 알 수 없을 때 host_detect_type()이 돌려주는 값. */
#define HOST_DETECT_UNKNOWN (-1)

/**
 * 상대 기기가 블루투스로 알려 준 자기 정보. 읽지 못한 항목은 비어 있다.
 * appearance는 GAP Appearance(0x2A01), manufacturer는 제조사 이름(0x2A29), model은 모델 번호(0x2A24)다.
 */
typedef struct {
    bool has_appearance;
    uint16_t appearance;
    char manufacturer[HOST_INFO_TEXT_LEN];
    char model[HOST_INFO_TEXT_LEN];
} host_info_t;

/**
 * 상대 기기의 정보로 기기 종류를 짐작한다. device_type_t 값 또는 HOST_DETECT_UNKNOWN을 돌려준다.
 *
 * - 제조사가 Apple이면: 모델이 iPhone, iPad, iPod로 시작하면 iOS, 그 밖에는 맥.
 * - Apple이 아니면: Appearance가 컴퓨터 계열이면 윈도우(태블릿은 안드로이드), 전화 계열이면 안드로이드.
 *   Appearance가 0이고 제조사와 모델을 알려 주지 않으면 안드로이드.
 * - 그 밖에는 알 수 없음.
 *
 * 실제 기기 세 대(맥미니, 윈도우 PC, 갤럭시 폰)에서 본 값에 맞춘 규칙이라 다른 기기에서는 틀릴 수 있다.
 * 틀리면 사용자가 설정 화면에서 고른다.
 */
int host_detect_type(const host_info_t *info);
