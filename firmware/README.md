# 펌웨어

USB 키보드 입력을 블루투스 키보드 입력으로 그대로 전달한다. 기기 하나만 연결하는 첫 버전이다.

```
USB 키보드 ──> usb_kbd ──(8바이트 리포트)──> ble_kbd ──> 상대 기기
```

## 구성

| 파일 | 역할 |
|---|---|
| `main/main.c` | 시작 코드. USB 입력을 블루투스로 넘기고, 전송이 실패하면 다시 시도한다 |
| `main/usb_kbd.c` | USB 호스트. 부트 프로토콜 키보드만 열고 8바이트 리포트를 넘긴다 |
| `main/ble_kbd.c` | 블루투스 HID 키보드 (NimBLE). 이름은 `KBD Bridge`, 번호 없는 페어링 |
| `main/esp_hid_gap.c`, `.h` | ESP-IDF 예제 `examples/bluetooth/esp_hid_device`에서 그대로 가져온 파일 |

## 빌드와 올리기

ESP-IDF v5.5.3 기준이다.

```bash
. ~/esp/esp-idf/export.sh
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodemXXXX flash monitor
```

보드의 `COM`(UART) 포트를 Mac에 연결한다. 키보드는 전원이 공급되는 허브를 거쳐 다른 USB-C 포트에 연결한다.

## 알려진 한계

- 기기 하나만 연결한다.
- 동시에 6키까지 인식한다 (부트 프로토콜).
- Caps Lock 등 표시등 상태를 키보드로 전달하지 않는다.
- 미디어 키 등 보조 인터페이스의 입력을 전달하지 않는다.
- 번호 없는 페어링이라, 페어링 대기 중에는 근처의 누구나 연결할 수 있다. 페어링 모드 버튼이나 시간 제한을 나중에 넣는다.
- 블루투스 전송 버퍼가 바닥나면 ESP-IDF 내부 assert로 보드가 재시작될 수 있다 (코드 검토에서 지적됨, 실제로 겪지는 않음).
