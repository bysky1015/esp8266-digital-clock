# ESP8266 디지털 시계 & 웹 알람 프로젝트

NodeMCU(ESP8266)에 I2C LCD, DHT11 온습도 센서, 부저를 연결해 현재 시간과 온습도를 출력하고, 웹 브라우저와 보드 버튼으로 알람을 제어할 수 있는 디지털 시계 프로젝트입니다.

## 시연 영상

- YouTube Shorts: https://youtube.com/shorts/ZG4Sud24rgs?si=SrJqo13_YEKm0nlw

---

## 1. 파일 구성

- `디지털시계.ino`: ESP8266 펌웨어 (Wi-Fi/NTP 시간 동기화, DHT11 측정, I2C LCD 출력, 부저 알람, EEPROM 저장, HTTP 웹 서버 및 CORS 지원)
- `index.html`: PC/모바일 브라우저에서 바로 열어 시계 상태 확인 및 알람을 제어할 수 있는 웹 UI
- `README.md`: 프로젝트 구성 및 작업 내역 정리 문서

---

## 2. 하드웨어 및 핀 배선

- **보드**: ESP8266 (NodeMCU / Wemos D1 mini, `esp8266:esp8266:nodemcuv2`)
- **I2C 16x2 LCD** (주소 `0x27`)
  - `SDA` → `D2`
  - `SCL` → `D1`
- **DHT11 온습도 센서**
  - `DATA` → `D5`
- **부저 (Buzzer)**
  - `SIG` → `D6` (`USE_PASSIVE_BUZZER` 설정으로 수동/능동 부저 전환 가능)
- **보드 내장 버튼**
  - `FLASH` 버튼 (`GPIO0` / `D3`): 알람 중지 및 해제용 입력 (`INPUT_PULLUP`)

---

## 3. 개발 환경 구축 및 트러블슈팅

1. **ESP8266 보드 패키지 및 라이브러리 설치**
   - `arduino-cli`를 통해 `esp8266:esp8266@3.1.2` 코어 설치
   - 라이브러리 설치: `LiquidCrystal I2C@1.1.2`, `DHT sensor library@1.4.7`, `Adafruit Unified Sensor@1.1.15`
2. **시리얼 포트(`COM4`) 인식 문제 해결**
   - 초기 확인 시 `COM3`만 잡혀 업로드 타임아웃(`Failed to connect to ESP8266: Timed out waiting for packet header`)이 발생했으나, `COM3`는 메인보드 내장 포트(`Intel(R) Active Management Technology - SOL(COM3)`)였음.
   - USB 포트 변경 후 `FT232R USB UART` (`USB\VID_0403&PID_6001\A5069RR4`) 장치가 드라이버 미설치(문제 코드 `28`) 상태임을 확인.
   - FTDI 공식 VCP 드라이버 설치 후 `USB Serial Port (COM4)`로 정상 인식되어 펌웨어 업로드 성공.

---

## 4. 구현된 주요 기능

### 4.1 Wi-Fi 및 NTP 시간 동기화
- `ESP8266WiFiMulti`를 사용해 `403CLASS`와 `박종우` 두 Wi-Fi를 등록하고 연결 가능한 네트워크로 자동 접속합니다.
- `configTime`으로 한국 표준시(KST, `UTC+9`)를 NTP 서버(`pool.ntp.org`, `time.nist.gov`, `time.bora.net`)에서 동기화합니다.

### 4.2 I2C LCD 실시간 출력
- 부팅 시 연결된 Wi-Fi의 IP 주소를 2.5초간 표시합니다.
- **1행**: `MM/DD HH:MM:SS A` (알람 활성화 시 우측에 `A` 표시, 알람 울릴 때는 `!! ALARM HH:MM !`)
- **2행**: `T:xx.xC  H:xx.x%` (2초마다 DHT11 온습도 갱신)

### 4.3 웹 브라우저 제어 (`index.html` & HTTP API)
- ESP8266 내장 `ESP8266WebServer`(포트 `80`)와 `MDNS`(`http://clock.local`)를 구동합니다.
- 로컬 `index.html` 파일에서도 API를 호출할 수 있도록 `server.enableCORS(true)`를 적용했습니다.
- 제공 API:
  - `GET /`: 내장 HTML 페이지
  - `GET /api/status`: 현재 날짜/시간, 온도, 습도, 알람 설정 및 울림 상태, Wi-Fi/IP JSON 반환
  - `POST /api/alarm`: 알람 시/분/활성화 여부 저장 (`EEPROM` 영구 저장)
  - `POST /api/alarm/stop`: 알람 중지 및 설정된 알람 해제
  - `POST /api/buzzer/test`: 부저 테스트(0.8초 비프음)

### 4.4 부저 알람 및 중지 동작
- 설정한 시/분이 되면 부저가 0.5초 간격으로 최대 30초간 울립니다.
- **중지 및 해제 방법** (Wi-Fi 연결을 유지한 채 알람만 즉시 멈추고, `alarmCfg.enabled = false`로 설정해 EEPROM에 반영):
  1. 웹 브라우저(`index.html`)에서 **`알람 중지`** 버튼 클릭
  2. ESP8266 보드의 **`FLASH`** 버튼 누르기 (`RST` 버튼과 달리 Wi-Fi가 끊기지 않음)
  3. 시리얼 모니터(`115200 baud`)에서 `STOP` 입력

---

## 5. 사용 방법

1. ESP8266 보드에 전원을 연결하고 부팅 시 LCD에 표시되는 IP 주소를 확인합니다.
2. 같은 Wi-Fi 네트워크에 연결된 기기에서 `index.html`을 열거나 브라우저 주소창에 `http://<IP주소>` 또는 `http://clock.local`을 입력합니다.
3. 로컬 `index.html`을 연 경우 상단 입력창에 IP 주소(또는 `clock.local`)를 입력하고 **`연결`**을 누릅니다.
4. 원하는 알람 시간을 선택하고 **`알람 저장`**을 누르면 설정한 시간에 부저가 울립니다.
