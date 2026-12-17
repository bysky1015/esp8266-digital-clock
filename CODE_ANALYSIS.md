# ESP8266 디지털 시계 (`esp8266-digital-clock`) 코드 분석 문서

`https://github.com/bysky1015/esp8266-digital-clock.git` 저장소에서 다운로드한 프로젝트의 펌웨어([디지털시계.ino](file:///C:/Users/2026000491/source/esp8266-digital-clock/디지털시계/디지털시계.ino))와 웹 UI([index.html](file:///C:/Users/2026000491/source/esp8266-digital-clock/index.html)) 구조를 정리한 문서입니다.

---

## 1. 디렉터리 구조

```text
esp8266-digital-clock/
├── 디지털시계/
│   └── 디지털시계.ino   # ESP8266 펌웨어 (912줄)
├── index.html           # 독립 실행 가능한 웹 대시보드 (387줄)
└── README.md            # 기본 프로젝트 안내 문서
```

---

## 2. 하드웨어 및 핀 매핑 (`디지털시계.ino`)

| 장치 | 핀/설정 | 비고 |
| --- | --- | --- |
| I2C LCD (16x2, `0x27`) | `SDA = D1`, `SCL = D2` | `Wire.begin(LCD_SDA_PIN, LCD_SCL_PIN)` 사용 |
| DHT11 온습도 센서 | `DATA = D5` | `2000ms` 주기로 온도·습도 측정 |
| 부저 (`USE_PASSIVE_BUZZER = true`) | `SIG = D6` | 수동 부저 `tone(2000Hz)` / 능동 부저 `HIGH/LOW` 전환 가능 |
| 보드 내장 `FLASH` 버튼 | `GPIO0` (`0`) | `INPUT_PULLUP`, 50ms 디바운스 적용 |

---

## 3. 펌웨어 아키텍처 (`디지털시계.ino`)

### 3.1 네트워크 및 시간 동기화
- **다중 Wi-Fi 접속 (`ESP8266WiFiMulti`)**: `403CLASS`, `박종우` 2개 AP를 등록해 연결 가능한 네트워크로 자동 접속하며, `loop()`에서 `10초`마다 연결 상태를 점검합니다.
- **NTP 시간 동기화**: `configTime(9 * 3600, 0, "pool.ntp.org", "time.nist.gov", "time.bora.net")`로 한국 표준시(KST, `UTC+9`)를 동기화합니다.
- **mDNS & CORS**: `MDNS.begin("clock")`으로 `http://clock.local` 접속을 지원하고, `server.enableCORS(true)`로 로컬 `index.html`(`file://`)에서도 API 호출이 가능하도록 구성되어 있습니다.

### 3.2 상태 저장 (`EEPROM`)
- `EEPROM.begin(64)`을 사용하며 `EEPROM_MAGIC = 0xA5`로 유효성을 검증합니다.
- `AlarmPersist` 구조체(`magic`, `enabled`, `hour`, `minute`)를 저장해 재부팅 후에도 알람 설정이 유지됩니다.

### 3.3 알람 · 타이머 · 부저 제어 (비차단 방식)
모든 부저 울림은 `delay()` 대신 `millis()` 기반으로 동작해 웹 서버 응답이 끊기지 않습니다.

- **알람 (`AlarmConfig`)**
  - 현재 시/분이 설정값과 일치하면 울리며, `lastTriggeredDay`(`tm_yday`)와 `lastTriggeredMin`으로 같은 분 내 중복 울림을 방지합니다.
  - 부저 패턴: `500ms` 간격 비프음, 최대 `30초`(`durationMs`) 후 자동 종료.
- **타이머 (`TimerConfig`)**
  - 설정한 초(`1 ~ 86400초`)가 만료되면 `timerCfg.ringing = true`로 전환됩니다.
  - 부저 패턴: `250ms` 간격 빠른 비프음, 최대 `30초`(`ringDurationMs`) 후 자동 종료.
- **중지 및 해제 (`stopAlarm(bool clearAlarm)`, `stopTimer()`)**
  - 웹(`POST /api/alarm/stop`), 보드 `FLASH` 버튼, 시리얼 `STOP` 명령으로 알람을 중지하면 `clearAlarm = true`로 동작해 `alarmCfg.enabled = false`로 해제되고 EEPROM에도 반영됩니다.
  - `FLASH` 버튼 및 시리얼 `STOP` 명령은 타이머 알람(`timerCfg.ringing`)도 함께 중지합니다.

### 3.4 I2C LCD 출력 규칙 (`updateDisplay`, `500ms` 주기)
- **1행**:
  - 알람 울림 중: `!! ALARM HH:MM !`
  - 타이머 완료 울림 중: `!! TIMER DONE !!`
  - 평상시: `MM/DD HH:MM:SS <상태문자>` (`A`: 알람 켜짐, `T`: 타이머 작동 중, 공백: 대기)
- **2행**:
  - 타이머 작동 중에는 `2초` 간격으로 `TIMER   MM:SS`와 온습도(`T:xx.xC  H:xx.x%`)를 번갈아 표시합니다.

---

## 4. HTTP API 명세

| 메서드 | 경로 | 파라미터 | 설명 |
| --- | --- | --- | --- |
| `GET` | `/` | - | `PROGMEM` 내장 HTML(`INDEX_HTML`) 반환 |
| `GET` | `/api/status` | - | 시간, 날짜, 온습도, 알람/타이머 상태, Wi-Fi/IP JSON 반환 |
| `POST` | `/api/alarm` | `hour`, `minute`, `enabled` | 알람 시간 및 활성화 여부 저장(EEPROM 반영) |
| `POST` | `/api/alarm/stop` | - | 울리는 알람 중지 및 알람 설정 해제 |
| `POST` | `/api/buzzer/test` | - | `800ms` 부저 테스트 비프음 |
| `POST` | `/api/timer/start` | `seconds` (`1~86400`) | 카운트다운 타이머 시작 |
| `POST` | `/api/timer/stop` | - | 타이머 및 타이머 알람 중지 |

---

## 5. 웹 프론트엔드 (`index.html`)

- **실행 환경 자동 분기**: `location.protocol === 'file:'`인 경우 상단에 ESP8266 주소 입력 카드(`localStorage` 키 `clock_host`, 기본값 `http://clock.local`)를 표시하고, ESP8266 웹 서버에서 직접 열면 입력 카드를 숨깁니다.
- **실시간 동기화**: `1초` 주기로 `/api/status`를 폴링해 시계, 온습도, 알람 배지/입력값(`lastServerAlarmKey` 비교로 보드에서 해제해도 자동 동기화), 타이머 남은 시간(`MM:SS`)을 갱신합니다.
- **타이머 편의 기능**: `1분`, `3분`, `5분`, `10분` 프리셋 버튼과 분/초 직접 입력을 지원합니다.
