#include "host_detect.h"

#include <stddef.h>
#include <string.h>

/* GAP Appearance: 위쪽 10비트가 계열, 아래 6비트가 세부 종류다 */
#define APPEARANCE_CATEGORY(value) ((value) >> 6)
#define CATEGORY_PHONE 1
#define CATEGORY_COMPUTER 2
#define APPEARANCE_TABLET 0x0087

static bool starts_with(const char *text, const char *prefix)
{
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

/* "Apple" 또는 "Apple Inc."처럼 Apple 뒤가 끝이거나 공백인 이름만 애플로 본다 */
static bool is_apple(const char *manufacturer)
{
    return starts_with(manufacturer, "Apple") && (manufacturer[5] == '\0' || manufacturer[5] == ' ');
}

int host_detect_type(const host_info_t *info)
{
    if (info == NULL) {
        return HOST_DETECT_UNKNOWN;
    }
    if (is_apple(info->manufacturer)) {
        if (starts_with(info->model, "iPhone") || starts_with(info->model, "iPad") || starts_with(info->model, "iPod")) {
            return DEVICE_TYPE_IOS;
        }
        /* 모델을 모르는 애플 기기도 맥으로 본다. 맥과 iOS는 키 변환이 같고 아이콘만 다르다. */
        return DEVICE_TYPE_MAC;
    }
    if (!info->has_appearance) {
        return HOST_DETECT_UNKNOWN;
    }
    if (info->appearance == APPEARANCE_TABLET || APPEARANCE_CATEGORY(info->appearance) == CATEGORY_PHONE) {
        return DEVICE_TYPE_ANDROID;
    }
    if (APPEARANCE_CATEGORY(info->appearance) == CATEGORY_COMPUTER) {
        return DEVICE_TYPE_WINDOWS;
    }
    /* 안드로이드 폰은 Appearance를 0으로 두고 제조사와 모델을 알려 주지 않았다 */
    if (info->appearance == 0 && info->manufacturer[0] == '\0' && info->model[0] == '\0') {
        return DEVICE_TYPE_ANDROID;
    }
    return HOST_DETECT_UNKNOWN;
}
