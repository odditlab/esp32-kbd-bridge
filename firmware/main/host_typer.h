#pragma once

#include "esp_err.h"

/**
 * 연결된 윈도우 PC에서 주소를 연다: Win+R로 실행 창을 띄우고, 주소를 글자로 쳐 넣고, Enter를 누른다.
 *
 * 요청만 남기고 바로 돌아온다. 실제 입력은 따로 만든 태스크가 2~3초에 걸쳐 보낸다.
 * url은 계속 남아 있는 문자열이어야 한다 (상수 문자열). 영문자, 숫자, 주소에 쓰이는 기호만 쓸 수 있다.
 *
 * 돌려주는 값:
 *   ESP_ERR_INVALID_ARG   칠 수 없는 글자가 들어 있음
 *   ESP_ERR_INVALID_STATE 연결돼 있지 않거나, 앞선 요청을 아직 보내는 중
 *   ESP_ERR_NO_MEM        태스크를 만들지 못함
 *
 * 주의: 상대 기기가 지금 무엇을 하고 있는지는 알 수 없다. 실행 창이 뜨지 않으면 주소가 다른 창에
 * 입력되고, 입력 상태가 한글이면 주소가 깨진다. 사용자가 확인한 뒤에만 부른다.
 */
esp_err_t host_typer_open_url_on_windows(const char *url);
