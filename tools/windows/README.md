# 윈도우에서 시간 맞추기

[Sync-KbdBridgeTime.ps1](Sync-KbdBridgeTime.ps1)은 윈도우의 현재 시각을 블루투스로 `KBD Bridge`에 보내는 스크립트다. 보드에는 전원이 꺼져도 가는 시계가 없어서, 전원을 켠 뒤에는 누군가 시각을 알려 줘야 한다.

> 윈도우 PC 한 대에서 동작을 확인했다 (2026-11-28, Windows PowerShell 5.1, 스크립트 버전 3). 직접 실행해서 시각이 전송되고 장치의 시계가 맞춰졌다. 작업 스케줄러로 자동 실행하는 것은 아직 확인하지 않았다.

## 필요한 것

- 윈도우 10(1803 이후) 또는 11
- `KBD Bridge`가 이 PC에 등록(페어링)돼 있고 연결된 상태일 것
- 시간 서비스가 들어간 펌웨어

추가로 설치할 프로그램은 없다. 윈도우에 들어 있는 Windows PowerShell 5.1을 쓴다.

## 한 번 실행해 보기

1. `Sync-KbdBridgeTime.ps1`을 윈도우 PC의 적당한 폴더에 둔다. 예: `C:\Tools\KbdBridge\`
2. 시작 메뉴에서 "Windows PowerShell"을 연다. "PowerShell 7"이 아니다.
3. 다음을 실행한다.

   ```powershell
   powershell.exe -NoProfile -ExecutionPolicy Bypass -File C:\Tools\KbdBridge\Sync-KbdBridgeTime.ps1
   ```

잘 되면 다음처럼 나오고, 화면의 시계가 맞춰진다.

```
Sync-KbdBridgeTime.ps1 version 3 (2026-11-28)
Found 'KBD Bridge', address ECD61B3F3FD3, connected
Time sent to 'KBD Bridge': 2026-11-28 01:27:27
```

첫 줄의 버전으로 어느 스크립트를 실행했는지 알 수 있다. 스크립트를 새로 받았는데 버전이 그대로면 예전 파일을 실행한 것이다.

`-ExecutionPolicy Bypass`는 이번 실행에 한해 스크립트 실행 제한을 건너뛴다. 인터넷에서 받은 스크립트는 윈도우가 기본으로 막기 때문에 필요하다. 붙이고 싶지 않으면 파일을 마우스 오른쪽 버튼으로 눌러 "속성"에서 "차단 해제"를 한 뒤, PC의 실행 정책에 맞게 실행한다.

### 메시지별 뜻

| 메시지 | 뜻 | 할 일 |
|---|---|---|
| `Time sent to 'KBD Bridge': ...` | 성공 | 없음 |
| `No connected 'KBD Bridge' found.` | 등록된 `KBD Bridge`가 없거나 지금 연결돼 있지 않다 | 화면에서 이 PC의 슬롯을 선택해 연결한다 |
| `No Current Time Service on ...` | 윈도우가 시간 서비스를 찾지 못했다 | 블루투스 설정에서 `KBD Bridge`를 제거하고 다시 연결한다. 그래도 안 되면 펌웨어가 예전 것이다 |
| `Writing the time to ... failed` | 서비스는 찾았지만 쓰지 못했다 | 메시지의 status 값을 적어 둔다 |
| `Attempt N of 3 for ... failed while ...: ...` | 블루투스 요청이 오류를 냈거나 15초 안에 끝나지 않았다. `while` 뒤가 실패한 단계, 그 뒤가 실제 오류와 오류 코드다. 세 번까지 다시 시도한다 | 세 번 모두 실패하면 메시지 전체를 적어 둔다. 단계가 `(uncached)`이고 오류가 `0x80070016`이면 아래 "알려진 문제"를 본다 |
| `Run this script with Windows PowerShell 5.1` | PowerShell 7로 실행했다 | `powershell.exe`로 실행한다 |

## 자동으로 실행하기

작업 스케줄러에 등록하면 로그인할 때와 그 뒤 10분마다 시각을 보낸다. Windows PowerShell에서 한 번 실행한다. 경로는 스크립트를 둔 곳으로 바꾼다.

```powershell
$script = 'C:\Tools\KbdBridge\Sync-KbdBridgeTime.ps1'
$action = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument "-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File `"$script`" -Quiet"
$trigger = New-ScheduledTaskTrigger -AtLogOn -User $env:USERNAME
$trigger.Repetition = (New-ScheduledTaskTrigger -Once -At (Get-Date) -RepetitionInterval (New-TimeSpan -Minutes 10)).Repetition
$settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
Register-ScheduledTask -TaskName 'KBD Bridge time sync' -Action $action -Trigger $trigger -Settings $settings
```

- `$settings` 줄은 노트북이 배터리로 동작할 때도 실행되게 한다. 기본값은 배터리에서 실행하지 않는 것이다.
- "액세스가 거부되었습니다"가 나오면 Windows PowerShell을 관리자 권한으로 열어 다시 실행한다.

- 10분마다 창이 잠깐 깜빡일 수 있다. 거슬리면 간격을 늘린다.
- 연결돼 있지 않을 때는 아무것도 하지 않고 끝난다.
- 지우려면: `Unregister-ScheduledTask -TaskName 'KBD Bridge time sync'`

## 알려진 문제

- **장치에 직접 묻는 요청이 `0x80070016`("장치가 명령을 인식하지 않습니다")으로 실패하는 일이 있다.** 연결이 정상이고 다시 연결해도 같았다. 원인은 모른다 ([이슈 16번](https://github.com/odditlab/esp32-kbd-bridge/issues/16)).
- 그래서 스크립트는 윈도우가 기억하는 서비스 목록에서 먼저 찾고(Cached), 거기 없을 때만 장치에 직접 묻는다(Uncached). 한 번 성공한 PC에서는 직접 묻지 않는다.
- 펌웨어를 올려 시간 서비스가 새로 생긴 직후에는 윈도우의 기억에 없어서 직접 물어야 한다. 그때 위 오류가 나면 블루투스 설정에서 `KBD Bridge`를 제거하고 다시 등록한다. 등록할 때 윈도우가 서비스 목록을 새로 읽는다.

## 동작 원리

- 펌웨어는 블루투스 표준 Current Time Service(`0x1805`)를 제공한다. Current Time 특성(`0x2A2B`)에 10바이트의 날짜와 시각을 써 넣으면 시계가 맞춰진다.
- 등록된 기기만 쓸 수 있다 (암호화된 연결이 필요하다).
- 시간대는 다루지 않는다. 윈도우에 보이는 현지 시각을 그대로 보낸다.
- 표준 형식이라 다른 도구로도 쓸 수 있다. 예: 휴대폰의 nRF Connect 앱에서 Current Time 특성에 직접 쓰기.
