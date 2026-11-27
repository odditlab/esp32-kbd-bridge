# components

## usb

ESP-IDF v5.5.3의 `components/usb`를 복사한 것이다 (`host_test`, `test_apps` 제외).
프로젝트 안에 같은 이름의 컴포넌트가 있으면 ESP-IDF의 것 대신 이것이 빌드된다.

원본과 다른 곳은 `enum.c` 한 군데다 (`esp32-kbd-bridge patch`로 검색).

- **문제**: 열거 필터 콜백(`enum_filter_cb`)이 장치를 거절하면 `enum_cancel()`이 단계만 CANCEL로 바꾸고,
  바로 다음에 `set_next_stage()`가 CANCEL을 이미 끝난 단계로 보고 IDLE로 넘어간다.
  그래서 `stage_cancel()`이 실행되지 않아 부모 허브 포트가 꺼지지 않고, 그 허브의 나머지 포트가 처리되지 않는다.
- **고친 내용**: 거절할 때 `stage_cancel()`을 바로 실행한다.

ESP-IDF 버전을 올릴 때는 이 폴더를 새 버전의 `components/usb`로 다시 복사하고 패치를 다시 적용한다.
ESP-IDF에서 이 문제가 고쳐졌다면 이 폴더를 지우면 된다.
