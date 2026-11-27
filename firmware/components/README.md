# components

## usb

ESP-IDF v5.5.3의 `components/usb`를 복사한 것이다 (`host_test`, `test_apps` 제외).
프로젝트 안에 같은 이름의 컴포넌트가 있으면 ESP-IDF의 것 대신 이것이 빌드된다.

원본과 다른 곳은 두 가지다 (`esp32-kbd-bridge patch`로 검색).

### 1. 필터가 거절한 장치의 포트를 끈다 (`enum.c`)

- **문제**: 열거 필터 콜백(`enum_filter_cb`)이 장치를 거절하면 `enum_cancel()`이 단계만 CANCEL로 바꾸고,
  바로 다음에 `set_next_stage()`가 CANCEL을 이미 끝난 단계로 보고 IDLE로 넘어간다.
  그래서 `stage_cancel()`이 실행되지 않아 부모 허브 포트가 꺼지지 않고, 그 허브의 나머지 포트가 처리되지 않는다.
- **고친 내용**: 거절할 때 `stage_cancel()`을 바로 실행한다.

### 2. 열거에 실패한 장치를 다시 시도한다 (`ext_port.c`, `enum.c`)

- **문제**: 허브에 꽂힌 장치의 열거가 실패하면(예: 전원을 켠 직후 `CHECK_SHORT_DEV_DESC FAILED`)
  원본은 그 포트를 끄고, 장치를 뽑았다 꽂기 전까지 다시 시도하지 않는다.
  3포트 허브(`1a86:8098`)에 FC750R과 유니파잉 수신기를 함께 꽂으면 시작할 때 수신기에서 이 실패가 자주 난다.
- **고친 내용**: 포트가 꺼진 뒤에도 장치가 꽂혀 있으면 포트를 다시 리셋해 열거를 처음부터 한다.
  장치 하나당 최대 3번(`EXT_PORT_ENUM_RETRIES`)이며, 열거에 성공하거나 새 장치가 꽂히면 횟수를 0으로 되돌린다.
- **필터가 거절한 장치는 다시 시도하지 않는다.** `enum.c`가 거절을 취소하는 동안만
  `enum_cancel_is_filter_reject`를 참으로 두고, `ext_port.c`의 `port_disable()`이 그 값을 포트에 기록한다.
  둘 다 USB 호스트 라이브러리 태스크에서 이어서 실행되므로 잠금은 필요 없다.

ESP-IDF 버전을 올릴 때는 이 폴더를 새 버전의 `components/usb`로 다시 복사하고 패치를 다시 적용한다.
ESP-IDF에서 이 문제가 고쳐졌다면 이 폴더를 지우면 된다.
