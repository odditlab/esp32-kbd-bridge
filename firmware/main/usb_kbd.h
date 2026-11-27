#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "hid_mouse_parser.h"

/* USB 키보드 부트 프로토콜 입력 리포트의 길이: 조합키 1 + 예약 1 + 키 6 */
#define USB_KBD_REPORT_LEN 8

/**
 * 키보드 입력 리포트가 들어올 때마다 불린다.
 * report는 USB_KBD_REPORT_LEN 바이트이며, 콜백이 끝나면 유효하지 않다.
 */
typedef void (*usb_kbd_report_cb_t)(const uint8_t *report);

/** 마우스 입력(버튼 상태와 이동량)이 들어올 때마다 불린다. */
typedef void (*usb_mouse_event_cb_t)(const hid_mouse_event_t *event);

/**
 * 키보드의 표시등을 켜고 끈다. leds는 HID 표시등 비트이고, Caps Lock(0x02)과 Scroll Lock(0x04)만 쓴다.
 * 연결된 모든 키보드에 적용되고, 나중에 꽂는 키보드에도 적용된다.
 * 요청만 남기고 바로 돌아오므로 어느 태스크에서 불러도 된다.
 */
void usb_kbd_set_leds(uint8_t leds);

/**
 * USB 호스트와 HID 드라이버를 시작한다.
 * 이후 키보드나 마우스가 꽂히면 자동으로 열고, 입력을 콜백으로 넘긴다.
 * 키보드와 마우스 인터페이스를 함께 가진 장치(무선 수신기 등)는 마우스만 쓴다.
 */
esp_err_t usb_kbd_start(usb_kbd_report_cb_t keyboard_cb, usb_mouse_event_cb_t mouse_cb);
