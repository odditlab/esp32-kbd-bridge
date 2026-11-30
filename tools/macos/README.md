# 맥에서 시간 맞추기

[kbdbridge-timesync.swift](kbdbridge-timesync.swift)는 맥의 현재 시각을 블루투스로 `KBD Bridge`에 보내는 작은 프로그램이다. 보드에는 전원이 꺼져도 가는 시계가 없어서, 전원을 켠 뒤에는 누군가 시각을 알려 줘야 한다. 맥은 스스로 시각을 알려 주지 않아서(2026-11-30 확인) 이 프로그램이 필요하다.

> 맥미니 한 대에서 동작을 확인했다 (2026-11-30, macOS 26.5, Swift 6.3, 버전 1). 직접 실행해서 시각이 전송되고 보드의 로그에 `시각 맞춤`이 찍혔다. 로그인할 때와 10분마다 자동으로 실행하는 것(`install.sh`)은 아직 확인하지 않았다.

## 필요한 것

- `KBD Bridge`가 이 맥에 등록(페어링)돼 있고 연결된 상태일 것
- 시간 서비스가 들어간 펌웨어
- Xcode 명령줄 도구 (`swiftc`). 없으면 터미널에서 `xcode-select --install`

## 만들기

```bash
tools/macos/build.sh
```

`tools/macos/KbdBridgeTimeSync.app`이 만들어진다. 창도 Dock 아이콘도 없는 앱이다. 맥은 "왜 블루투스를 쓰는지" 적힌 설명서(`Info.plist`)가 딸린 프로그램에만 블루투스를 허용하기 때문에 앱 모양으로 묶는다.

## 한 번 실행해 보기

```bash
open -W -n tools/macos/KbdBridgeTimeSync.app --stdout /tmp/kbdbridge-timesync.txt --stderr /tmp/kbdbridge-timesync.txt
```

```bash
cat /tmp/kbdbridge-timesync.txt
```

처음 실행하면 맥이 "KBD Bridge Time Sync가 블루투스를 사용하려고 합니다"라고 묻는다. 허용한다. 물어보는 동안 15초가 지나면 시간 초과로 끝나므로, 허용한 뒤 한 번 더 실행한다.

잘 되면 다음처럼 나오고, 화면의 시계가 맞춰진다.

```
kbdbridge-timesync version 1 (2026-11-30)
Found 'KBD Bridge', id DDE33C4D-BB23-6020-FC68-C61FD6E287BC
Time sent to 'KBD Bridge': 2026-11-30 23:39:13
```

터미널에서 `tools/macos/KbdBridgeTimeSync.app/Contents/MacOS/kbdbridge-timesync`를 직접 실행해도 된다. 그때는 맥이 터미널 앱에 블루투스를 허용할지 묻는다.

### 메시지별 뜻

| 메시지 | 뜻 | 할 일 |
|---|---|---|
| `Time sent to 'KBD Bridge': ...` | 성공 | 없음 |
| `No connected 'KBD Bridge' found.` | 등록된 `KBD Bridge`가 없거나 지금 이 맥에 연결돼 있지 않다 | 화면에서 이 맥의 슬롯을 선택해 연결한다 |
| `This program is not allowed to use Bluetooth.` | 블루투스 권한을 허용하지 않았다 | 시스템 설정 > 개인정보 보호 및 보안 > 블루투스에서 허용한다 |
| `Bluetooth is turned off.` | 맥의 블루투스가 꺼져 있다 | 켠다 |
| `no Current Time Service.` | 맥이 시간 서비스를 찾지 못했다 | 펌웨어가 예전 것인지 확인한다. 아니면 블루투스 설정에서 `KBD Bridge`를 지우고 다시 연결한다 |
| `writing the time failed: ...` | 서비스는 찾았지만 쓰지 못했다 | 메시지 전체를 적어 둔다 |
| `Timed out after 15 seconds.` | 15초 안에 끝나지 않았다. 권한을 묻는 창이 떠 있을 때도 이렇게 끝난다 | 권한을 허용하고 다시 실행한다 |

끝날 때의 코드: 0 = 시각을 보냄, 1 = 연결된 장치가 없음, 3 = 장치는 찾았지만 쓰지 못함, 4 = 블루투스가 꺼져 있거나 권한이 없음.

## 자동으로 실행하기

```bash
tools/macos/install.sh
```

로그인할 때와 그 뒤 10분마다 시각을 보낸다.

- 앱을 `~/Library/Application Support/KbdBridge/`에 복사하고, `~/Library/LaunchAgents/com.odditlab.kbdbridge.timesync.plist`를 만든다.
- 연결돼 있지 않을 때는 아무것도 하지 않고 끝난다.
- 오류는 `~/Library/Logs/kbdbridge-timesync.log`에 남는다.
- 처음에는 블루투스 권한을 다시 물을 수 있다. 다시 만들어(`build.sh`) 설치하면 앱의 서명이 바뀌어 또 묻는다.
- 지우려면: `tools/macos/uninstall.sh`

## 동작 원리

- 펌웨어는 블루투스 표준 Current Time Service(`0x1805`)를 제공한다. Current Time 특성(`0x2A2B`)에 10바이트의 날짜와 시각을 써 넣으면 시계가 맞춰진다.
- 맥은 `KBD Bridge`에 키보드로 이미 연결돼 있다. 프로그램은 맥이 연결해 둔 장치 가운데 이름이 `KBD Bridge`인 것을 찾아, 그 연결을 빌려 시각을 쓴다. 키보드 연결은 끊기지 않는다.
- 등록된 기기만 쓸 수 있다 (암호화된 연결이 필요하다).
- 시간대는 다루지 않는다. 맥에 보이는 현지 시각을 그대로 보낸다.
- 윈도우용은 [tools/windows](../windows/README.md)에 있다.
