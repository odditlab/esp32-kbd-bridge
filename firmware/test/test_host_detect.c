/* 기기 종류 짐작 규칙의 단위 시험. 실행 방법은 firmware/README.md 참고. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "host_detect.h"

static host_info_t make(bool has_appearance, uint16_t appearance, const char *manufacturer, const char *model)
{
    host_info_t info = {.has_appearance = has_appearance, .appearance = appearance};
    strncpy(info.manufacturer, manufacturer, sizeof(info.manufacturer) - 1);
    strncpy(info.model, model, sizeof(info.model) - 1);
    return info;
}

static int detect(bool has_appearance, uint16_t appearance, const char *manufacturer, const char *model)
{
    const host_info_t info = make(has_appearance, appearance, manufacturer, model);
    return host_detect_type(&info);
}

int main(void)
{
    /* 실제로 본 값: 맥미니, 윈도우 PC, 갤럭시 폰 (2026-11-30) */
    assert(detect(true, 0x0280, "Apple Inc.", "Mac16,10") == DEVICE_TYPE_MAC);
    assert(detect(true, 0x0080, "", "") == DEVICE_TYPE_WINDOWS);
    assert(detect(true, 0x0000, "", "") == DEVICE_TYPE_ANDROID);

    /* 애플: 모델 이름으로 가른다 */
    assert(detect(true, 0x0040, "Apple Inc.", "iPhone14,2") == DEVICE_TYPE_IOS);
    assert(detect(true, 0x0087, "Apple Inc.", "iPad13,4") == DEVICE_TYPE_IOS);
    assert(detect(false, 0, "Apple Inc.", "iPod9,1") == DEVICE_TYPE_IOS);
    assert(detect(false, 0, "Apple Inc.", "MacBookPro18,3") == DEVICE_TYPE_MAC);
    assert(detect(false, 0, "Apple Inc.", "iMac21,1") == DEVICE_TYPE_MAC);
    /* 애플인데 모델을 모르면 맥으로 본다 (맥과 iOS는 키 변환이 같다) */
    assert(detect(true, 0x0280, "Apple Inc.", "") == DEVICE_TYPE_MAC);
    assert(detect(false, 0, "Apple", "") == DEVICE_TYPE_MAC);
    /* 애플 기기는 Appearance가 컴퓨터여도 윈도우로 보지 않는다 */
    assert(detect(true, 0x0080, "Apple Inc.", "Macmini9,1") == DEVICE_TYPE_MAC);

    /* 애플이 아님: Appearance로 가른다 */
    assert(detect(true, 0x0081, "", "") == DEVICE_TYPE_WINDOWS);  /* 데스크톱 */
    assert(detect(true, 0x0083, "Microsoft", "Surface") == DEVICE_TYPE_WINDOWS); /* 노트북 */
    assert(detect(true, 0x0087, "", "") == DEVICE_TYPE_ANDROID);  /* 태블릿 */
    assert(detect(true, 0x0040, "", "") == DEVICE_TYPE_ANDROID);  /* 전화 */
    assert(detect(true, 0x0040, "samsung", "SM-A516N") == DEVICE_TYPE_ANDROID);

    /* 알 수 없음 */
    assert(detect(false, 0, "", "") == HOST_DETECT_UNKNOWN);           /* 아무것도 읽지 못함 */
    assert(detect(true, 0x00C0, "", "") == HOST_DETECT_UNKNOWN);       /* 시계 */
    assert(detect(true, 0x0000, "Acme", "X1") == HOST_DETECT_UNKNOWN); /* 정보는 있는데 종류를 모름 */
    assert(detect(false, 0, "Applesauce Ltd", "") == HOST_DETECT_UNKNOWN); /* Apple로 시작만 하는 다른 이름 */
    assert(host_detect_type(NULL) == HOST_DETECT_UNKNOWN);

    printf("host_detect: 모두 통과\n");
    return 0;
}
