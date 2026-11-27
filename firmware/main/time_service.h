#pragma once

#include "esp_err.h"

/**
 * 블루투스 Current Time Service(0x1805)를 등록한다. 상대 기기가 Current Time 특성(0x2A2B)에
 * 지금 시각을 써 넣으면 화면의 시계가 맞춰진다. 암호화된 연결(등록된 기기)에서만 읽고 쓸 수 있다.
 *
 * HID 서비스가 등록된 뒤, 블루투스 호스트를 시작하기 전에 부른다. 맨 뒤에 등록해야 이미 등록된
 * 기기가 기억하는 HID 핸들이 바뀌지 않는다.
 */
esp_err_t time_service_register(void);
