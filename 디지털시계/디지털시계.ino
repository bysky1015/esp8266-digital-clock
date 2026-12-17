#include <ESP8266WiFi.h>
#include <ESP8266WiFiMulti.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <EEPROM.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <time.h>

// ==========================================
// 1. 핀 및 하드웨어 설정 (NodeMCU / Wemos D1 mini)
// ==========================================
constexpr uint8_t LCD_SDA_PIN = D1;
constexpr uint8_t LCD_SCL_PIN = D2;
constexpr uint8_t LCD_ADDR    = 0x27;
constexpr uint8_t LCD_COLS    = 16;
constexpr uint8_t LCD_ROWS    = 2;

constexpr uint8_t DHT_PIN     = D5;
constexpr uint8_t DHT_TYPE    = DHT11;

constexpr uint8_t BUZZER_PIN    = D6;
constexpr uint8_t FLASH_BTN_PIN = 0;  // NodeMCU FLASH 버튼 (GPIO0 / D3, 누르면 LOW)
// 수동 부저(Passive)면 true, 능동 부저(Active)면 false로 설정하세요.
constexpr bool USE_PASSIVE_BUZZER = true;

// ==========================================
// 2. Wi-Fi 및 NTP(한국 시간 KST, UTC+9) 설정
// ==========================================
ESP8266WiFiMulti wifiMulti;
ESP8266WebServer server(80);

struct WifiCredential {
  const char* ssid;
  const char* password;
};

const WifiCredential WIFI_LIST[] = {
  {"403CLASS", "403CLASS"},
  {"박종우", "07201015"}
};

constexpr long GMT_OFFSET_SEC      = 9 * 3600;  // KST = UTC+9
constexpr int  DAYLIGHT_OFFSET_SEC = 0;

// ==========================================
// 3. 알람 설정 및 EEPROM 저장 구조체
// ==========================================
constexpr uint8_t EEPROM_MAGIC = 0xA5;

struct AlarmPersist {
  uint8_t magic;
  bool    enabled;
  uint8_t hour;
  uint8_t minute;
};

struct AlarmConfig {
  bool     enabled          = true;   // 알람 활성화 여부
  uint8_t  hour             = 15;     // 알람 시 (0~23)
  uint8_t  minute           = 50;     // 알람 분 (0~59)
  uint32_t durationMs       = 30000;  // 알람 최대 울림 시간 (30초)
  bool     ringing          = false;  // 현재 울리는 중인지
  int      lastTriggeredDay = -1;     // 같은 날/분에 중복 울림 방지 (tm_yday)
  uint8_t  lastTriggeredMin = 255;
  unsigned long ringStartMs = 0;
};

AlarmConfig alarmCfg;

struct TimerConfig {
  bool          active         = false;
  bool          ringing        = false;
  unsigned long endMs          = 0;
  unsigned long ringStartMs    = 0;
  uint32_t      ringDurationMs = 30000;
};

TimerConfig timerCfg;

// ==========================================
// 4. 객체 및 상태 변수
// ==========================================
LiquidCrystal_I2C lcd(LCD_ADDR, LCD_COLS, LCD_ROWS);
DHT dht(DHT_PIN, DHT_TYPE);

float currentTemp = NAN;
float currentHumi = NAN;

unsigned long lastSensorReadMs = 0;
unsigned long lastDisplayMs    = 0;
unsigned long lastWifiCheckMs  = 0;
unsigned long testBeepUntilMs  = 0;

constexpr unsigned long SENSOR_INTERVAL_MS     = 2000;
constexpr unsigned long DISPLAY_INTERVAL_MS    = 500;
constexpr unsigned long WIFI_CHECK_INTERVAL_MS = 10000;

// ==========================================
// 5. 웹 UI HTML (PROGMEM)
// ==========================================
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="ko">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>ESP8266 디지털 시계</title>
  <style>
    :root {
      --bg: #0f172a;
      --card: #1e293b;
      --text: #f8fafc;
      --muted: #94a3b8;
      --accent: #38bdf8;
      --danger: #ef4444;
      --ok: #22c55e;
    }
    * { box-sizing: border-box; }
    body {
      margin: 0;
      font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
      background: var(--bg);
      color: var(--text);
      display: flex;
      justify-content: center;
      padding: 24px 16px;
    }
    .wrap { width: 100%; max-width: 440px; }
    h1 { font-size: 1.35rem; margin: 0 0 16px; text-align: center; }
    .card {
      background: var(--card);
      border-radius: 14px;
      padding: 18px;
      margin-bottom: 14px;
      box-shadow: 0 8px 24px rgba(0,0,0,0.25);
    }
    .clock {
      font-size: 2.3rem;
      font-weight: 700;
      letter-spacing: 1px;
      text-align: center;
    }
    .date {
      text-align: center;
      color: var(--muted);
      margin-top: 4px;
      font-size: 0.95rem;
    }
    .metrics {
      display: grid;
      grid-template-columns: 1fr 1fr;
      gap: 10px;
      margin-top: 14px;
    }
    .metric {
      background: rgba(255,255,255,0.04);
      border-radius: 10px;
      padding: 12px;
      text-align: center;
    }
    .metric .label { font-size: 0.8rem; color: var(--muted); }
    .metric .val { font-size: 1.35rem; font-weight: 600; margin-top: 4px; }
    .row {
      display: flex;
      align-items: center;
      justify-content: space-between;
      margin-bottom: 14px;
    }
    label { font-size: 0.95rem; }
    input[type="time"] {
      background: #0f172a;
      color: var(--text);
      border: 1px solid #334155;
      border-radius: 8px;
      padding: 8px 12px;
      font-size: 1.1rem;
    }
    input[type="checkbox"] {
      width: 20px;
      height: 20px;
      accent-color: var(--accent);
    }
    .btns {
      display: grid;
      grid-template-columns: 1fr 1fr;
      gap: 10px;
    }
    button {
      border: none;
      border-radius: 10px;
      padding: 12px;
      font-size: 0.95rem;
      font-weight: 600;
      cursor: pointer;
      color: #0f172a;
      background: var(--accent);
    }
    button.full { grid-column: 1 / -1; }
    button.danger { background: var(--danger); color: #fff; }
    button.secondary { background: #475569; color: #fff; }
    .badge {
      display: inline-block;
      padding: 3px 9px;
      border-radius: 999px;
      font-size: 0.8rem;
      font-weight: 600;
    }
    .timer-disp {
      font-size: 2rem;
      font-weight: 700;
      text-align: center;
      margin: 6px 0 12px;
      letter-spacing: 1px;
      color: var(--accent);
    }
    .timer-inputs {
      display: flex;
      align-items: center;
      gap: 8px;
    }
    .timer-inputs input[type="number"] {
      width: 68px;
      background: #0f172a;
      color: var(--text);
      border: 1px solid #334155;
      border-radius: 8px;
      padding: 8px 10px;
      font-size: 1rem;
      text-align: center;
    }
    .presets {
      display: grid;
      grid-template-columns: repeat(4, 1fr);
      gap: 8px;
      margin-bottom: 12px;
    }
    .presets button {
      padding: 7px 4px;
      font-size: 0.85rem;
      background: #334155;
      color: var(--text);
    }
    .badge.on { background: rgba(34,197,94,0.2); color: var(--ok); }
    .badge.off { background: rgba(148,163,184,0.2); color: var(--muted); }
    .badge.ring { background: rgba(239,68,68,0.25); color: #fca5a5; }
    .msg {
      text-align: center;
      font-size: 0.88rem;
      color: var(--accent);
      min-height: 20px;
      margin-top: 10px;
    }
    .meta {
      text-align: center;
      font-size: 0.8rem;
      color: var(--muted);
    }
    details.help summary {
      cursor: pointer;
      font-weight: 600;
      font-size: 0.95rem;
      color: var(--accent);
      list-style: none;
      display: flex;
      justify-content: space-between;
      align-items: center;
    }
    details.help summary::-webkit-details-marker { display: none; }
    details.help ul {
      margin: 12px 0 0;
      padding-left: 18px;
      font-size: 0.86rem;
      line-height: 1.6;
      color: var(--muted);
    }
    details.help li { margin-bottom: 6px; }
    details.help b { color: var(--text); }
  </style>
</head>
<body>
  <div class="wrap">
    <h1>ESP8266 디지털 시계</h1>

    <div class="card">
      <div class="clock" id="time">--:--:--</div>
      <div class="date" id="date">----</div>
      <div class="metrics">
        <div class="metric">
          <div class="label">온도</div>
          <div class="val" id="temp">--.- °C</div>
        </div>
        <div class="metric">
          <div class="label">습도</div>
          <div class="val" id="humi">--.- %</div>
        </div>
      </div>
    </div>

    <div class="card">
      <div class="row">
        <span>알람 상태</span>
        <span id="alarmBadge" class="badge off">확인 중</span>
      </div>
      <div class="row">
        <label for="alarmEnabled">알람 사용</label>
        <input type="checkbox" id="alarmEnabled">
      </div>
      <div class="row">
        <label for="alarmTime">알람 시간</label>
        <input type="time" id="alarmTime" value="15:50">
      </div>
      <div class="btns">
        <button class="full" onclick="saveAlarm()">알람 저장</button>
        <button class="danger" onclick="stopAlarm()">알람 중지</button>
        <button class="secondary" onclick="testBuzzer()">부저 테스트</button>
      </div>
      <div class="msg" id="msg"></div>
    </div>

    <div class="card">
      <div class="row">
        <span>타이머 상태</span>
        <span id="timerBadge" class="badge off">대기 중</span>
      </div>
      <div class="timer-disp" id="timerDisplay">00:00</div>
      <div class="row">
        <label>시간 설정</label>
        <div class="timer-inputs">
          <input type="number" id="timerMin" min="0" max="999" value="3">
          <span>분</span>
          <input type="number" id="timerSec" min="0" max="59" value="0">
          <span>초</span>
        </div>
      </div>
      <div class="presets">
        <button type="button" onclick="setPreset(1, 0)">1분</button>
        <button type="button" onclick="setPreset(3, 0)">3분</button>
        <button type="button" onclick="setPreset(5, 0)">5분</button>
        <button type="button" onclick="setPreset(10, 0)">10분</button>
      </div>
      <div class="btns">
        <button onclick="startTimer()">타이머 시작</button>
        <button class="danger" onclick="stopTimer()">타이머 중지</button>
      </div>
    </div>

    <div class="card">
      <details class="help">
        <summary><span>사용 설명 / 도움말</span><span>▼</span></summary>
        <ul>
          <li><b>접속 주소</b>: LCD 부팅 시 표시되는 IP(예: <code>http://10.74.252.195</code>)로 접속하세요.</li>
          <li><b>알람 설정</b>: <b>알람 사용</b> 체크 후 시간을 고르고 <b>알람 저장</b>을 누르면 재부팅 후에도 유지됩니다.</li>
          <li><b>알람/타이머 중지</b>: 웹의 <b>중지</b> 버튼 또는 보드의 <b>FLASH</b> 버튼을 누르면 Wi-Fi 연결을 유지한 채 부저가 멈추고 알람이 해제됩니다. (<code>RST</code> 버튼은 보드 전체가 재부팅됩니다.)</li>
          <li><b>타이머</b>: 프리셋 또는 분/초 입력 후 <b>타이머 시작</b>을 누르면 LCD 둘째 줄에 온습도와 번갈아 남은 시간이 표시됩니다.</li>
          <li><b>부저 테스트</b>: <b>부저 테스트</b> 버튼으로 부저 동작을 바로 확인할 수 있습니다.</li>
        </ul>
      </details>
    </div>

    <div class="meta" id="netInfo">Wi-Fi 정보 불러오는 중...</div>
  </div>

  <script>
    let initializedForm = false;

    function pad(n) { return String(n).padStart(2, '0'); }

    function showMsg(text) {
      const el = document.getElementById('msg');
      el.textContent = text;
      setTimeout(() => { if (el.textContent === text) el.textContent = ''; }, 3000);
    }

    async function fetchStatus() {
      try {
        const res = await fetch('/api/status');
        const d = await res.json();

        document.getElementById('time').textContent = d.time;
        document.getElementById('date').textContent = d.date;
        document.getElementById('temp').textContent = (d.temp !== null ? d.temp.toFixed(1) : '--.-') + ' °C';
        document.getElementById('humi').textContent = (d.humi !== null ? d.humi.toFixed(1) : '--.-') + ' %';
        document.getElementById('netInfo').textContent = `Wi-Fi: ${d.ssid} (${d.ip})`;

        const badge = document.getElementById('alarmBadge');
        if (d.ringing) {
          badge.textContent = `울리는 중 (${pad(d.alarmHour)}:${pad(d.alarmMinute)})`;
          badge.className = 'badge ring';
        } else if (d.alarmEnabled) {
          badge.textContent = `활성화 (${pad(d.alarmHour)}:${pad(d.alarmMinute)})`;
          badge.className = 'badge on';
        } else {
          badge.textContent = '비활성화';
          badge.className = 'badge off';
        }

        if (!initializedForm) {
          document.getElementById('alarmEnabled').checked = d.alarmEnabled;
          document.getElementById('alarmTime').value = `${pad(d.alarmHour)}:${pad(d.alarmMinute)}`;
          initializedForm = true;
        }

        const tBadge = document.getElementById('timerBadge');
        const tDisp = document.getElementById('timerDisplay');
        const rem = d.timerRemaining || 0;
        const mm = Math.floor(rem / 60);
        const ss = rem % 60;
        tDisp.textContent = `${pad(mm)}:${pad(ss)}`;

        if (d.timerRinging) {
          tBadge.textContent = '타이머 종료!';
          tBadge.className = 'badge ring';
        } else if (d.timerActive) {
          tBadge.textContent = '작동 중';
          tBadge.className = 'badge on';
        } else {
          tBadge.textContent = '대기 중';
          tBadge.className = 'badge off';
        }
      } catch (e) {
        console.error(e);
      }
    }

    async function saveAlarm() {
      const timeVal = document.getElementById('alarmTime').value;
      if (!timeVal) return showMsg('시간을 선택해 주세요.');
      const [h, m] = timeVal.split(':');
      const enabled = document.getElementById('alarmEnabled').checked ? '1' : '0';

      const body = new URLSearchParams({ hour: h, minute: m, enabled });
      const res = await fetch('/api/alarm', { method: 'POST', body });
      if (res.ok) {
        showMsg(`알람이 ${h}:${m} (${enabled === '1' ? '켜짐' : '꺼짐'})으로 저장되었습니다.`);
        fetchStatus();
      } else {
        showMsg('저장 실패');
      }
    }

    async function stopAlarm() {
      const res = await fetch('/api/alarm/stop', { method: 'POST' });
      if (res.ok) {
        showMsg('알람을 중지했습니다.');
        fetchStatus();
      }
    }

    async function testBuzzer() {
      const res = await fetch('/api/buzzer/test', { method: 'POST' });
      if (res.ok) showMsg('부저 테스트 울림!');
    }

    function setPreset(m, s) {
      document.getElementById('timerMin').value = m;
      document.getElementById('timerSec').value = s;
    }

    async function startTimer() {
      const m = parseInt(document.getElementById('timerMin').value, 10) || 0;
      const s = parseInt(document.getElementById('timerSec').value, 10) || 0;
      const total = m * 60 + s;
      if (total <= 0) return showMsg('타이머 시간을 1초 이상 설정해 주세요.');

      const body = new URLSearchParams({ seconds: String(total) });
      const res = await fetch('/api/timer/start', { method: 'POST', body });
      if (res.ok) {
        showMsg(`타이머를 ${pad(m)}:${pad(s)}로 시작했습니다.`);
        fetchStatus();
      } else {
        showMsg('타이머 시작 실패');
      }
    }

    async function stopTimer() {
      const res = await fetch('/api/timer/stop', { method: 'POST' });
      if (res.ok) {
        showMsg('타이머를 중지했습니다.');
        fetchStatus();
      }
    }

    fetchStatus();
    setInterval(fetchStatus, 1000);
  </script>
</body>
</html>
)rawliteral";

// ==========================================
// 6. 유틸리티 및 제어 함수
// ==========================================
void setBuzzer(bool on) {
  if (USE_PASSIVE_BUZZER) {
    if (on) {
      tone(BUZZER_PIN, 2000);
    } else {
      noTone(BUZZER_PIN);
    }
  } else {
    digitalWrite(BUZZER_PIN, on ? HIGH : LOW);
  }
}

void saveAlarmToEEPROM() {
  AlarmPersist data{EEPROM_MAGIC, alarmCfg.enabled, alarmCfg.hour, alarmCfg.minute};
  EEPROM.put(0, data);
  EEPROM.commit();
}

void loadAlarmFromEEPROM() {
  AlarmPersist data;
  EEPROM.get(0, data);
  if (data.magic == EEPROM_MAGIC && data.hour < 24 && data.minute < 60) {
    alarmCfg.enabled = data.enabled;
    alarmCfg.hour    = data.hour;
    alarmCfg.minute  = data.minute;
    Serial.printf("EEPROM 알람 불러옴: %02d:%02d (%s)\n",
                  alarmCfg.hour, alarmCfg.minute, alarmCfg.enabled ? "ON" : "OFF");
  } else {
    saveAlarmToEEPROM();
  }
}

void printLcdLine(uint8_t row, const char* text) {
  char buf[LCD_COLS + 1];
  snprintf(buf, sizeof(buf), "%-16s", text);
  lcd.setCursor(0, row);
  lcd.print(buf);
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  for (const auto& cred : WIFI_LIST) {
    wifiMulti.addAP(cred.ssid, cred.password);
  }

  printLcdLine(0, "WiFi Connecting");
  printLcdLine(1, "Please wait...");

  Serial.print("WiFi 연결 시도 중");
  unsigned long startMs = millis();
  while (wifiMulti.run() != WL_CONNECTED && millis() - startMs < 15000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("연결된 Wi-Fi: ");
    Serial.println(WiFi.SSID());
    Serial.print("IP 주소: ");
    Serial.println(WiFi.localIP());

    char line1[17];
    snprintf(line1, sizeof(line1), "IP:%s", WiFi.localIP().toString().c_str());
    printLcdLine(0, "WiFi Connected!");
    printLcdLine(1, line1);
    delay(2500);
  } else {
    Serial.println("Wi-Fi 연결 실패 (백그라운드에서 재시도)");
    printLcdLine(0, "WiFi Failed");
    printLcdLine(1, "Retrying...");
    delay(1000);
  }
}

void syncTimeNTP() {
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, "pool.ntp.org", "time.nist.gov", "time.bora.net");
  Serial.print("NTP 시간 동기화 중");

  time_t now = time(nullptr);
  unsigned long startMs = millis();
  while (now < 1700000000 && millis() - startMs < 10000) {
    delay(300);
    Serial.print(".");
    now = time(nullptr);
  }
  Serial.println();

  if (now >= 1700000000) {
    Serial.println("NTP 시간 동기화 완료");
  } else {
    Serial.println("NTP 시간 동기화 대기 중");
  }
}

void readDHT11() {
  float h = dht.readHumidity();
  float t = dht.readTemperature();

  if (!isnan(h) && !isnan(t)) {
    currentHumi = h;
    currentTemp = t;
  } else {
    Serial.println("DHT11 센서 읽기 실패");
  }
}

void stopAlarm(bool clearAlarm = false) {
  alarmCfg.ringing = false;
  testBeepUntilMs  = 0;
  if (!timerCfg.ringing) {
    setBuzzer(false);
  }
  if (clearAlarm) {
    alarmCfg.enabled = false;
    saveAlarmToEEPROM();
  }
}

uint32_t getTimerRemainingSec() {
  if (!timerCfg.active) return 0;
  long diff = static_cast<long>(timerCfg.endMs - millis());
  if (diff <= 0) return 0;
  return static_cast<uint32_t>((diff + 999) / 1000);
}

void stopTimer() {
  timerCfg.active  = false;
  timerCfg.ringing = false;
  if (!alarmCfg.ringing && testBeepUntilMs == 0) {
    setBuzzer(false);
  }
}

void handleFlashButton() {
  static int lastReading = HIGH;
  static int stableState = HIGH;
  static unsigned long lastDebounceMs = 0;

  int reading = digitalRead(FLASH_BTN_PIN);
  if (reading != lastReading) {
    lastDebounceMs = millis();
    lastReading = reading;
  }

  if (millis() - lastDebounceMs > 50 && reading != stableState) {
    stableState = reading;
    if (stableState == LOW) {
      if (alarmCfg.ringing) {
        stopAlarm(true);
        Serial.println("FLASH 버튼으로 알람 중지 및 해제");
      }
      if (timerCfg.ringing) {
        stopTimer();
        Serial.println("FLASH 버튼으로 타이머 알람 중지");
      }
    }
  }
}

void checkAndUpdateAlarm(const struct tm& timeinfo, bool timeValid) {
  if (!timeValid || !alarmCfg.enabled) {
    if (alarmCfg.ringing) {
      stopAlarm();
    }
  } else {
    bool isTargetTime = (timeinfo.tm_hour == alarmCfg.hour &&
                         timeinfo.tm_min == alarmCfg.minute);
    bool alreadyTriggered = (alarmCfg.lastTriggeredDay == timeinfo.tm_yday &&
                             alarmCfg.lastTriggeredMin == timeinfo.tm_min);

    if (isTargetTime && !alreadyTriggered && !alarmCfg.ringing) {
      alarmCfg.ringing          = true;
      alarmCfg.ringStartMs      = millis();
      alarmCfg.lastTriggeredDay = timeinfo.tm_yday;
      alarmCfg.lastTriggeredMin = timeinfo.tm_min;
      Serial.printf("알람 시작! (%02d:%02d)\n", alarmCfg.hour, alarmCfg.minute);
    }
  }

  unsigned long nowMs = millis();
  if (timerCfg.active && static_cast<long>(timerCfg.endMs - nowMs) <= 0) {
    timerCfg.active      = false;
    timerCfg.ringing     = true;
    timerCfg.ringStartMs = nowMs;
    Serial.println("타이머 종료! 알람 울림 시작");
  }

  if (alarmCfg.ringing) {
    unsigned long elapsed = nowMs - alarmCfg.ringStartMs;
    if (elapsed >= alarmCfg.durationMs) {
      stopAlarm();
      Serial.println("알람 자동 종료");
      return;
    }
    bool beepOn = ((elapsed / 500) % 2) == 0;
    setBuzzer(beepOn);
  } else if (timerCfg.ringing) {
    unsigned long elapsed = nowMs - timerCfg.ringStartMs;
    if (elapsed >= timerCfg.ringDurationMs) {
      stopTimer();
      Serial.println("타이머 알람 자동 종료");
      return;
    }
    bool beepOn = ((elapsed / 250) % 2) == 0;
    setBuzzer(beepOn);
  } else if (testBeepUntilMs > 0) {
    if (nowMs < testBeepUntilMs) {
      setBuzzer(true);
    } else {
      testBeepUntilMs = 0;
      setBuzzer(false);
    }
  }
}

void handleSerialCommands() {
  if (!Serial.available()) return;
  String cmd = Serial.readStringUntil('\n');
  cmd.trim();

  if (cmd.equalsIgnoreCase("STOP")) {
    if (alarmCfg.ringing) {
      stopAlarm(true);
      Serial.println("시리얼 명령으로 알람 중지 및 해제");
    }
    if (timerCfg.ringing) {
      stopTimer();
      Serial.println("시리얼 명령으로 타이머 알람 중지");
    }
  }
}

void updateDisplay(const struct tm& timeinfo, bool timeValid) {
  char line0[17];
  char line1[17];

  if (alarmCfg.ringing) {
    snprintf(line0, sizeof(line0), "!! ALARM %02d:%02d !", alarmCfg.hour, alarmCfg.minute);
  } else if (timerCfg.ringing) {
    snprintf(line0, sizeof(line0), "!! TIMER DONE !!");
  } else if (timeValid) {
    char alarmMark = alarmCfg.enabled ? 'A' : (timerCfg.active ? 'T' : ' ');
    snprintf(line0, sizeof(line0), "%02d/%02d %02d:%02d:%02d %c",
             timeinfo.tm_mon + 1, timeinfo.tm_mday,
             timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec, alarmMark);
  } else {
    snprintf(line0, sizeof(line0), "Time Syncing...");
  }

  bool showTimerLine = timerCfg.active && ((millis() / 2000) % 2 == 1);
  if (showTimerLine) {
    uint32_t rem = getTimerRemainingSec();
    uint32_t mm  = rem / 60;
    uint32_t ss  = rem % 60;
    snprintf(line1, sizeof(line1), "TIMER   %02lu:%02lu",
             static_cast<unsigned long>(mm), static_cast<unsigned long>(ss));
  } else if (!isnan(currentTemp) && !isnan(currentHumi)) {
    snprintf(line1, sizeof(line1), "T:%4.1fC  H:%4.1f%%", currentTemp, currentHumi);
  } else {
    snprintf(line1, sizeof(line1), "DHT11 Reading...");
  }

  printLcdLine(0, line0);
  printLcdLine(1, line1);
}

// ==========================================
// 7. 웹 서버 라우트 핸들러
// ==========================================
void setupWebServer() {
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html", INDEX_HTML);
  });

  server.on("/api/status", HTTP_GET, []() {
    time_t now = time(nullptr);
    struct tm timeinfo;
    localtime_r(&now, &timeinfo);
    bool timeValid = (now >= 1700000000);

    char timeStr[16] = "--:--:--";
    char dateStr[24] = "시간 동기화 중";
    if (timeValid) {
      snprintf(timeStr, sizeof(timeStr), "%02d:%02d:%02d",
               timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
      snprintf(dateStr, sizeof(dateStr), "%04d-%02d-%02d",
               timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday);
    }

    String tempStr = isnan(currentTemp) ? "null" : String(currentTemp, 1);
    String humiStr = isnan(currentHumi) ? "null" : String(currentHumi, 1);
    String ssidStr = (WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : "Disconnected";
    String ipStr   = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "0.0.0.0";

    uint32_t timerRem = getTimerRemainingSec();
    char json[384];
    snprintf(json, sizeof(json),
             "{\"time\":\"%s\",\"date\":\"%s\",\"temp\":%s,\"humi\":%s,"
             "\"alarmEnabled\":%s,\"alarmHour\":%u,\"alarmMinute\":%u,\"ringing\":%s,"
             "\"timerActive\":%s,\"timerRinging\":%s,\"timerRemaining\":%lu,"
             "\"ssid\":\"%s\",\"ip\":\"%s\"}",
             timeStr, dateStr, tempStr.c_str(), humiStr.c_str(),
             alarmCfg.enabled ? "true" : "false",
             alarmCfg.hour, alarmCfg.minute,
             alarmCfg.ringing ? "true" : "false",
             timerCfg.active ? "true" : "false",
             timerCfg.ringing ? "true" : "false",
             static_cast<unsigned long>(timerRem),
             ssidStr.c_str(), ipStr.c_str());

    server.send(200, "application/json", json);
  });

  server.on("/api/alarm", HTTP_POST, []() {
    if (!server.hasArg("hour") || !server.hasArg("minute")) {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"missing hour/minute\"}");
      return;
    }

    int h = server.arg("hour").toInt();
    int m = server.arg("minute").toInt();
    if (h < 0 || h > 23 || m < 0 || m > 59) {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"invalid time\"}");
      return;
    }

    bool en = server.hasArg("enabled") ? (server.arg("enabled") == "1" || server.arg("enabled") == "true") : true;

    alarmCfg.hour             = static_cast<uint8_t>(h);
    alarmCfg.minute           = static_cast<uint8_t>(m);
    alarmCfg.enabled          = en;
    alarmCfg.lastTriggeredDay = -1;
    alarmCfg.lastTriggeredMin = 255;

    if (!en && alarmCfg.ringing) {
      stopAlarm();
    }

    saveAlarmToEEPROM();
    Serial.printf("웹에서 알람 설정 변경: %02d:%02d (%s)\n",
                  alarmCfg.hour, alarmCfg.minute, alarmCfg.enabled ? "ON" : "OFF");

    server.send(200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/alarm/stop", HTTP_POST, []() {
    stopAlarm(true);
    Serial.println("웹에서 알람 중지 및 해제");
    server.send(200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/buzzer/test", HTTP_POST, []() {
    if (!alarmCfg.ringing && !timerCfg.ringing) {
      testBeepUntilMs = millis() + 800;
    }
    Serial.println("웹에서 부저 테스트");
    server.send(200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/timer/start", HTTP_POST, []() {
    if (!server.hasArg("seconds")) {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"missing seconds\"}");
      return;
    }
    long sec = server.arg("seconds").toInt();
    if (sec < 1 || sec > 86400) {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"invalid seconds\"}");
      return;
    }
    timerCfg.active  = true;
    timerCfg.ringing = false;
    timerCfg.endMs   = millis() + static_cast<unsigned long>(sec) * 1000UL;
    Serial.printf("타이머 시작: %ld초\n", sec);
    server.send(200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/timer/stop", HTTP_POST, []() {
    stopTimer();
    Serial.println("웹에서 타이머 중지");
    server.send(200, "application/json", "{\"ok\":true}");
  });

  server.enableCORS(true);
  server.begin();
  Serial.println("HTTP 웹 서버 시작 (포트 80)");

  if (MDNS.begin("clock")) {
    Serial.println("mDNS 시작: http://clock.local");
  }
}

// ==========================================
// 8. setup & loop
// ==========================================
void setup() {
  Serial.begin(115200);
  Serial.println("\n=== ESP8266 디지털 시계 시작 ===");

  EEPROM.begin(64);
  loadAlarmFromEEPROM();

  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(FLASH_BTN_PIN, INPUT_PULLUP);
  setBuzzer(false);

  lcd.init();
  Wire.begin(LCD_SDA_PIN, LCD_SCL_PIN);
  lcd.begin(LCD_COLS, LCD_ROWS);
  lcd.backlight();

  dht.begin();

  connectWiFi();
  syncTimeNTP();
  readDHT11();
  setupWebServer();
}

void loop() {
  unsigned long nowMs = millis();

  server.handleClient();
  MDNS.update();
  handleFlashButton();
  handleSerialCommands();

  if (nowMs - lastWifiCheckMs >= WIFI_CHECK_INTERVAL_MS) {
    lastWifiCheckMs = nowMs;
    if (WiFi.status() != WL_CONNECTED) {
      wifiMulti.run();
    }
  }

  if (nowMs - lastSensorReadMs >= SENSOR_INTERVAL_MS) {
    lastSensorReadMs = nowMs;
    readDHT11();
  }

  time_t now = time(nullptr);
  struct tm timeinfo;
  localtime_r(&now, &timeinfo);
  bool timeValid = (now >= 1700000000);

  checkAndUpdateAlarm(timeinfo, timeValid);

  if (nowMs - lastDisplayMs >= DISPLAY_INTERVAL_MS) {
    lastDisplayMs = nowMs;
    updateDisplay(timeinfo, timeValid);
  }
}
