#pragma once

#include <stdint.h>
#include "esp_err.h"

/* USB 키보드 부트 프로토콜 입력 리포트의 길이: 조합키 1 + 예약 1 + 키 6 */
#define USB_KBD_REPORT_LEN 8

/**
 * 키보드 입력 리포트가 들어올 때마다 불린다.
 * report는 USB_KBD_REPORT_LEN 바이트이며, 콜백이 끝나면 유효하지 않다.
 */
typedef void (*usb_kbd_report_cb_t)(const uint8_t *report);

/**
 * USB 호스트와 HID 드라이버를 시작한다.
 * 이후 키보드가 꽂히면 자동으로 열고, 입력을 cb로 넘긴다.
 */
esp_err_t usb_kbd_start(usb_kbd_report_cb_t cb);
