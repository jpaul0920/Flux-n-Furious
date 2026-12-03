#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <RTClib.h>
#include <avr/sleep.h>
#include <avr/pgmspace.h>
#include "SensorHub.h"
#include "Outputs.h"

#define DEBUG_LOG 0
#if DEBUG_LOG
  #define DBG(s) Serial.println(F(s))
#else
  #define DBG(s) ((void)0)
#endif

//#define SET_RTC_NOW

// ---------- Pins ----------
#define WAKE_PIN    2
#define FAN_PIN     3     // PWM -> IRLZ44N gate (12 V fan). Timer 2, shared with tone() on the buzzer
#define PMS_RX_PIN  4
#define PMS_TX_PIN  A3    // not connected: SoftwareSerial needs a TX pin, so D3 stays free
#define BUZZER_PIN  5
#define LED_RED_PIN   A1
#define LED_GREEN_PIN A2
#define SGP_SWITCH  6
#define PMS_SWITCH  7
#define DHT_VCC     8
#define DHT_PIN     9
#define SD_CS       10
#define SD_POWER    A0

// ---------- Timing ----------
const unsigned long SAMPLE_INTERVAL = 180000UL;
const unsigned long SENSOR_WARMUP   = 30000UL;
const unsigned long FLUSH_MAX_MS    = 20000UL;
const unsigned long ALARM_HOLD_MS   = 10000UL;
const unsigned long MIN_NAP_SECS    = 5;
const unsigned long LIVE_INTERVAL   = 5000UL;
const unsigned long ACK_TIMEOUT     = 10000UL;
const unsigned long RETRY_ONLINE    = 300UL;
const unsigned long RETRY_OFFLINE   = 10000UL;

// ---------- Danger limits ----------
const uint16_t PM1_MAX     = 35,   PM1_CLR     = 32;
const uint16_t PM25_MAX    = 55,   PM25_CLR    = 50;
const uint16_t PM10_MAX    = 150,  PM10_CLR    = 135;
const uint16_t ECO2_MAX    = 2000, ECO2_CLR    = 1800;
const uint16_t TVOC_MAX    = 2200, TVOC_CLR    = 1980;
const int16_t  TEMP_MAX_10 = 350,  TEMP_CLR_10 = 340;
const int16_t  HUM_MAX_10  = 850,  HUM_CLR_10  = 820;

// ---------- Warning limits (yellow LED, medium fan). Must match "warn" in script.js ----------
const uint16_t PM1_WARN     = 25;
const uint16_t PM25_WARN    = 35;
const uint16_t PM10_WARN    = 100;
const uint16_t ECO2_WARN    = 1000;
const uint16_t TVOC_WARN    = 660;
const int16_t  TEMP_WARN_10 = 300;
const int16_t  HUM_WARN_10  = 700;

// false = common cathode LED (long leg to GND, HIGH = on). true = common anode LED (long leg to VCC).
const bool LED_COMMON_ANODE = false;

const unsigned long ALARM_WARMUP_MS = SENSOR_WARMUP;
const unsigned int  BUZZER_HZ       = 2700;
const unsigned long BEEP_ON_MS      = 300UL;
const unsigned long BEEP_OFF_MS     = 700UL;

const char PENDING_FILE_P[] PROGMEM = "PENDING.CSV";
const char SYNC_FILE_P[]    PROGMEM = "SYNC.TXT";

SensorHub sensors(PMS_RX_PIN, PMS_TX_PIN, PMS_SWITCH, SGP_SWITCH, DHT_VCC, DHT_PIN);
RTC_DS3231 rtc;
Outputs outputs(FAN_PIN, LED_RED_PIN, LED_GREEN_PIN, LED_COMMON_ANODE);

// Fan speed and LED colour chosen from the last reading. They stay the same between two readings,
// also while the Arduino naps, so the fan keeps running.
FanLevel autoFan = FAN_MEDIUM;     // medium until the first reading is available
LedColor autoLed = LED_OFF;        // off until the first reading is available
volatile bool wakeFlag = false;
unsigned long napRetryAt = 0;      // after a cancelled nap, wait before trying again

Reading pendingLog = { VAL_NA_U16, VAL_NA_U16, VAL_NA_U16, VAL_NA_U16, VAL_NA_U16, VAL_NA_I16, VAL_NA_I16 };

bool rtcOk = false, sdOk = false, sdInitPending = false;
unsigned long sdReadyAt = 0, lastLive = 0, warmStart = 0;

unsigned long cycleStart = 0, flushStart = 0, holdUntil = 0;
bool cycleSampled = false, flushTried = false;

enum State : uint8_t { IDLE, WAIT_LOG, WAIT_BACKLOG };
enum Mode  : uint8_t { M_AUTO, M_MAINT, M_SLEEP };
State state = IDLE;
Mode  mode  = M_AUTO;
bool  napSleep = false;

uint8_t alarmMask = 0;
unsigned long lastAlarmCheck = 0, lastBeep = 0, testUntil = 0;
bool beeping = false;

bool maintBuz = false;
FanLevel maintFan = FAN_OFF;        // MAINTENANCE: manual fan test (set from the website)
LedColor maintLed = LED_MAINT;      // MAINTENANCE: manual LED test (LED_MAINT = default: blinks green, yellow, red)
unsigned long ackStart = 0, lastBacklogTry = 0;
bool online = false, backlogPending = false;
uint32_t syncOffset = 0, nextOffset = 0;
uint8_t unsaved = 0;

char pendingTs[20];
char rxBuf[28];
uint8_t rxLen = 0;

// ---------- Formatting ----------
void put2d(char *p, uint8_t v) {
  p[0] = '0' + (v / 10);
  p[1] = '0' + (v % 10);
}

void formatTs(char *buf, const DateTime &dt) {
  uint16_t y = dt.year();
  put2d(buf, y / 100); put2d(buf + 2, y % 100);
  buf[4] = '-'; put2d(buf + 5, dt.month());
  buf[7] = '-'; put2d(buf + 8, dt.day());
  buf[10] = 'T'; put2d(buf + 11, dt.hour());
  buf[13] = ':'; put2d(buf + 14, dt.minute());
  buf[16] = ':'; put2d(buf + 17, dt.second());
  buf[19] = '\0';
}

void sendLive() {
  Serial.print(F("~A,"));
  Serial.write(alarmMask ? '1' : '0'); Serial.write(',');
  Serial.print(alarmMask);             Serial.write(',');
  SensorHub::printReading(Serial, sensors.getReading());
  Serial.println();
}

void sendStatus() {
  Serial.print(F("~M,"));
  Serial.print(maintBuz ? 1 : 0);
  Serial.write(',');
  Serial.println(sensors.getPowerMask());
}

void sendOutputs() {                    // %fanLevel,fanPercent,ledCode
  outputs.printStatus(Serial);
}

void announceMode() {
  if (mode == M_AUTO)       { Serial.println(F("!A")); sendOutputs(); }
  else if (mode == M_MAINT) { Serial.println(F("!M")); sendOutputs(); }
}

// ---------- SD helpers (non-blocking power-up) ----------
File openSd_P(const char *nameP, uint8_t openMode) {
  char fn[13]; strcpy_P(fn, nameP);
  return SD.open(fn, openMode);
}
void removeSd_P(const char *nameP) {
  char fn[13]; strcpy_P(fn, nameP);
  SD.remove(fn);
}
bool existsSd_P(const char *nameP) {
  char fn[13]; strcpy_P(fn, nameP);
  return SD.exists(fn);
}

void startSdPowerOn() {
  digitalWrite(SD_POWER, LOW);
  sdOk = false;
  sdInitPending = true;
  sdReadyAt = millis() + 300UL;
}

void clearBacklog() {
  removeSd_P(PENDING_FILE_P);
  removeSd_P(SYNC_FILE_P);
  syncOffset = 0;
  unsaved = 0;
  backlogPending = false;
}

void loadSyncState() {
  syncOffset = 0;
  backlogPending = false;
  File f = openSd_P(SYNC_FILE_P, FILE_READ);
  if (f) {
    while (f.available()) {
      char c = f.read();
      if (c >= '0' && c <= '9') syncOffset = syncOffset * 10 + (c - '0');
      else break;
    }
    f.close();
  }
  if (existsSd_P(PENDING_FILE_P)) {
    File p = openSd_P(PENDING_FILE_P, FILE_READ);
    if (p) {
      uint32_t sz = p.size();
      p.close();
      if (syncOffset > sz) syncOffset = 0;
      if (sz > syncOffset) backlogPending = true;
      else clearBacklog();
    }
  } else {
    removeSd_P(SYNC_FILE_P);
    syncOffset = 0;
  }
}

void updateSdInit(unsigned long now) {
  if (sdInitPending && (long)(now - sdReadyAt) >= 0) {
    sdInitPending = false;
    sdOk = SD.begin(SD_CS);
    if (sdOk) loadSyncState();
  }
}

void saveOffset() {
  removeSd_P(SYNC_FILE_P);
  File f = openSd_P(SYNC_FILE_P, FILE_WRITE);
  if (f) { f.print(syncOffset); f.close(); }
  unsaved = 0;
}

bool appendToSd(const char *ts, const Reading &r) {
  if (!sdOk) return false;
  File f = openSd_P(PENDING_FILE_P, FILE_WRITE);
  if (!f) { sdOk = false; return false; }
  f.print(ts);
  f.write(',');
  SensorHub::printReading(f, r);
  f.write('\n');
  f.close();
  backlogPending = true;
  return true;
}

void saveOffline(const char *ts, const Reading &r) {
  if (appendToSd(ts, r)) DBG("Saved to SD");
  else                   DBG("SD ERROR");
}

// ---------- Alarm / Buzzer ----------
bool overU16(uint16_t v, uint16_t lim, uint16_t clr, uint8_t bit) {
  if (v == VAL_NA_U16) return false;
  return v >= ((alarmMask & bit) ? clr : lim);
}

bool overI16(int16_t v, int16_t lim, int16_t clr, uint8_t bit) {
  if (v == VAL_NA_I16) return false;
  return v >= ((alarmMask & bit) ? clr : lim);
}

void updateAlarm(unsigned long now) {
  if (mode != M_AUTO) return;
  if (now - lastAlarmCheck < 1000UL) return;
  lastAlarmCheck = now;

  const Reading &cur = sensors.getReading();
  uint8_t m = 0;
  if (now - warmStart >= ALARM_WARMUP_MS) {
    if (overU16(cur.pm1,    PM1_MAX,     PM1_CLR,     0x01)) m |= 0x01;
    if (overU16(cur.pm25,   PM25_MAX,    PM25_CLR,    0x02)) m |= 0x02;
    if (overU16(cur.pm10,   PM10_MAX,    PM10_CLR,    0x04)) m |= 0x04;
    if (overU16(cur.eco2,   ECO2_MAX,    ECO2_CLR,    0x08)) m |= 0x08;
    if (overU16(cur.tvoc,   TVOC_MAX,    TVOC_CLR,    0x10)) m |= 0x10;
    if (overI16(cur.temp10, TEMP_MAX_10, TEMP_CLR_10, 0x20)) m |= 0x20;
    if (overI16(cur.hum10,  HUM_MAX_10,  HUM_CLR_10,  0x40)) m |= 0x40;
  }
  alarmMask = m;
}

void updateBuzzer(unsigned long now) {
  if (testUntil) {
    if ((long)(now - testUntil) < 0) return;
    testUntil = 0;
  }
  if (mode == M_MAINT) {
    if (maintBuz && !beeping)      { tone(BUZZER_PIN, BUZZER_HZ); beeping = true; }
    else if (!maintBuz && beeping) { noTone(BUZZER_PIN);          beeping = false; }
    return;
  }
  if (!alarmMask) {
    if (beeping) { noTone(BUZZER_PIN); beeping = false; }
    return;
  }
  if (beeping && now - lastBeep >= BEEP_ON_MS) {
    noTone(BUZZER_PIN); beeping = false; lastBeep = now;
  } else if (!beeping && now - lastBeep >= BEEP_OFF_MS) {
    tone(BUZZER_PIN, BUZZER_HZ); beeping = true; lastBeep = now;
  }
}

// ---------- Fan + status LED ----------
bool atLeastU(uint16_t v, uint16_t lim) { return v != VAL_NA_U16 && v >= lim; }
bool atLeastI(int16_t v, int16_t lim)   { return v != VAL_NA_I16 && v >= lim; }

// Called once per reading (AUTO). Fan: PMS7003 + SGP30 only. LED: every sensor, same levels as the dashboard.
//   LED  green  = everything normal      fan SLOW   = PM and gas readings normal
//   LED  yellow = a reading is in warning  fan MEDIUM = a PM or gas reading is in warning
//   LED  red    = a reading is dangerous fan FAST   = any reading is dangerous (buzzer alarm)
void chooseOutputs() {
  const Reading &r = sensors.getReading();

  bool airWarn = atLeastU(r.pm1, PM1_WARN) || atLeastU(r.pm25, PM25_WARN) || atLeastU(r.pm10, PM10_WARN) ||
                 atLeastU(r.eco2, ECO2_WARN) || atLeastU(r.tvoc, TVOC_WARN);
  bool envWarn = atLeastI(r.temp10, TEMP_WARN_10) || atLeastI(r.hum10, HUM_WARN_10);
  bool anyData = r.pm1 != VAL_NA_U16 || r.pm25 != VAL_NA_U16 || r.pm10 != VAL_NA_U16 ||
                 r.eco2 != VAL_NA_U16 || r.tvoc != VAL_NA_U16 ||
                 r.temp10 != VAL_NA_I16 || r.hum10 != VAL_NA_I16;

  if (alarmMask)               { autoFan = FAN_FAST;   autoLed = LED_RED;    }
  else if (airWarn)            { autoFan = FAN_MEDIUM; autoLed = LED_YELLOW; }
  else if (envWarn)            { autoFan = FAN_SLOW;   autoLed = LED_YELLOW; }
  else if (anyData)            { autoFan = FAN_SLOW;   autoLed = LED_GREEN;  }
  else                         { autoFan = FAN_MEDIUM; autoLed = LED_OFF;    }   // sensors gave no data
}

// What the fan and the LED must do now, depending on the mode
void applyOutputs(unsigned long now) {
  FanLevel fan = FAN_OFF;
  LedColor led = LED_OFF;

  switch (mode) {
    case M_AUTO:
      // While the buzzer sounds, tone() uses timer 2 and the fan PWM cannot run, so the fan is
      // at 100 % (a steady HIGH level) during every alarm.
      fan = (alarmMask || beeping) ? FAN_FAST : autoFan;
      led = autoLed;
      break;
    case M_MAINT:                           // manual tests from the website. Default: fan off, LED blinks green, yellow, red
      fan = maintFan;
      led = maintLed;
      // While the buzzer is on, timer 2 belongs to tone(): the fan can only be off or at 100 %
      if ((maintBuz || beeping || testUntil) && fan != FAN_OFF) fan = FAN_FAST;
      break;
    case M_SLEEP:                           // SLEEP: everything off. A nap between two readings is still AUTO.
      if (napSleep) { fan = autoFan; led = autoLed; }
      break;
  }

  outputs.setFan(fan);
  outputs.setLed(led);
  outputs.update(now);
  if (outputs.takeChanged()) sendOutputs();
}

// ---------- Logging & Backlog ----------
void logReading() {
  char ts[20];
  formatTs(ts, rtc.now());
  const Reading &cur = sensors.getReading();

  if (backlogPending || state == WAIT_BACKLOG) {
    saveOffline(ts, cur);
  } else {
    memcpy(pendingTs, ts, 20);
    pendingLog = cur;
    Serial.write('$');
    Serial.print(pendingTs);
    Serial.write(',');
    SensorHub::printReading(Serial, pendingLog);
    Serial.println();
    state = WAIT_LOG;
    ackStart = millis();
  }
}

void sendNextBacklog() {
  if (!sdOk) return;
  File f = openSd_P(PENDING_FILE_P, FILE_READ);
  if (!f) { clearBacklog(); return; }
  if (syncOffset >= f.size()) {
    f.close(); clearBacklog(); return;
  }

  f.seek(syncOffset);
  uint8_t n = 0, commas = 0;
  char ch19 = 0;
  while (f.available()) {
    int c = f.read();
    if (c == '\n') break;
    if (c == '\r') continue;
    if (n < 19) pendingTs[n] = (char)c;
    else if (n == 19) ch19 = (char)c;
    if (c == ',') commas++;
    if (n < 255) n++;
  }
  nextOffset = f.position();

  if (n < 20 || ch19 != ',' || commas != 7) {
    f.close(); syncOffset = nextOffset; return;
  }
  pendingTs[19] = '\0';

  f.seek(syncOffset);
  Serial.write('$');
  while (f.available()) {
    int c = f.read();
    if (c == '\n') break;
    if (c != '\r') Serial.write((uint8_t)c);
  }
  Serial.println();
  f.close();

  state = WAIT_BACKLOG;
  ackStart = millis();
}

void finishAttempt(bool ok) {
  if (state == WAIT_LOG) {
    if (ok) {
      online = true;
    } else {
      online = false;
      flushTried = true;
      saveOffline(pendingTs, pendingLog);
    }
  } else if (state == WAIT_BACKLOG) {
    if (ok) {
      online = true;
      syncOffset = nextOffset;
      if (++unsaved >= 5) saveOffset();
    } else {
      online = false;
    }
    lastBacklogTry = millis();
  }
  state = IDLE;
}

// ---------- AUTO cycle ----------
void startCycle() {
  cycleStart = millis();
  warmStart = cycleStart;
  cycleSampled = false;
  flushTried = false;
  holdUntil = 0;
}

bool runCycle(unsigned long now) {
  if (!cycleSampled) {
    if (state == IDLE && now - cycleStart >= SENSOR_WARMUP) {
      sensors.readDht();
      lastAlarmCheck = 0;
      updateAlarm(now);
      chooseOutputs();                  // fan speed + LED colour for this reading
      cycleSampled = true;
      sendLive();
      sendOutputs();
      logReading();
      flushStart = now;
      flushTried = false;
      lastBacklogTry = now - RETRY_OFFLINE;
    }
    return false;
  }

  bool flushDone = (state == IDLE) &&
                   (!backlogPending || (flushTried && !online) || (now - flushStart >= FLUSH_MAX_MS));
  if (!flushDone) return false;

  if (alarmMask) {
    if (!holdUntil) holdUntil = now + ALARM_HOLD_MS;
    if ((long)(now - holdUntil) < 0) return false;
  }
  return true;
}

// ---------- Mode & ESP Commands ----------
void setMode(Mode m) {
  if (m != mode) {
    mode = m;
    maintBuz = false;
    maintFan = FAN_OFF;
    maintLed = LED_MAINT;
    alarmMask = 0;
    noTone(BUZZER_PIN);
    beeping = false;

    if (m == M_MAINT) {
      sensors.powerOffAll();
    } else if (m == M_AUTO) {
      sensors.powerOnAll();
      sensors.clearReadings();
      autoFan = FAN_MEDIUM;             // until the first reading of this AUTO session
      autoLed = LED_OFF;
      warmStart = millis();
      startCycle();
    }
    lastLive = 0;
  }
  announceMode();
}

void handleCmd(const char *c) {
  switch (c[0]) {
    case 'A': setMode(M_AUTO);  break;
    case 'M': setMode(M_MAINT); break;
    case 'S': napSleep = false; mode = M_SLEEP; break;
    case 'B': if (mode == M_MAINT) { maintBuz = (c[1] == '1'); sendStatus(); } break;
    case 'W': if (mode == M_MAINT) { sensors.applyPower((c[1] - '0') & 7); sendStatus(); } break;
    case 'F': if (mode == M_MAINT) {                 // fan test: >F0 off, >F1 slow, >F2 medium, >F3 fast
                uint8_t l = c[1] - '0';
                if (l <= 3) maintFan = (FanLevel)l;
              } break;
    case 'L': if (mode == M_MAINT) {                 // LED test: >LO off, >LG green, >LY yellow, >LR red, >LB blink
                switch (c[1]) {
                  case 'O': maintLed = LED_OFF;    break;
                  case 'G': maintLed = LED_GREEN;  break;
                  case 'Y': maintLed = LED_YELLOW; break;
                  case 'R': maintLed = LED_RED;    break;
                  case 'B': maintLed = LED_MAINT;  break;
                }
              } break;
    case 'T': if (mode == M_MAINT) {
                tone(BUZZER_PIN, BUZZER_HZ, 400);
                testUntil = millis() + 400UL;
                beeping = false;
              } break;
    case 'R': if (mode == M_MAINT) { sensors.startCheck(c[1] ? c[1] : 'A'); } break;
  }
}

void handleLine(char *s) {
  if (s[0] == '>') { handleCmd(s + 1); return; }
  bool ok;
  const char *ts;
  if (strncmp_P(s, PSTR("#OK,"), 4) == 0)        { ok = true;  ts = s + 4; }
  else if (strncmp_P(s, PSTR("#FAIL,"), 6) == 0) { ok = false; ts = s + 6; }
  else return;
  if (state == IDLE || strcmp(ts, pendingTs) != 0) return;
  finishAttempt(ok);
}

void pollEsp() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') {
      rxBuf[rxLen] = '\0';
      rxLen = 0;
      handleLine(rxBuf);
    } else if (c != '\r') {
      if (rxLen < sizeof(rxBuf) - 1) rxBuf[rxLen++] = c;
      else rxLen = 0;
    }
  }
}

// ---------- SLEEP ----------
void wakeISR() {
  detachInterrupt(digitalPinToInterrupt(WAKE_PIN));
  wakeFlag = true;
}

void enterSleep(bool nap) {
  if (digitalRead(WAKE_PIN) == LOW) {     // the ESP-01S is pulsing the wake line: do not sleep now
    mode = M_AUTO;
    if (nap) napRetryAt = millis() + 1000UL;
    else     announceMode();
    return;
  }

  applyOutputs(millis());               // SLEEP: fan and LED off. Nap: they keep their state.

  if (nap) {
    unsigned long awake = millis() - cycleStart;
    unsigned long secs = (awake < SAMPLE_INTERVAL) ? (SAMPLE_INTERVAL - awake) / 1000UL : 0;
    if (secs < MIN_NAP_SECS) secs = MIN_NAP_SECS;
    Serial.print(F("!N,"));
    Serial.println(secs);
  } else {
    Serial.println(F("!S"));
  }
  Serial.flush();

  noTone(BUZZER_PIN);
  digitalWrite(BUZZER_PIN, LOW);
  outputs.update(millis());             // noTone() disconnected the fan PWM: connect it again
  sensors.powerOffAll();
  SPI.end();
  Wire.end();
  digitalWrite(SD_POWER, HIGH);
  pinMode(SD_CS, OUTPUT); digitalWrite(SD_CS, LOW);
  pinMode(11, OUTPUT);    digitalWrite(11, LOW);
  pinMode(13, OUTPUT);    digitalWrite(13, LOW);
  pinMode(12, INPUT);

  ADCSRA = 0;
  wakeFlag = false;
  if (nap) {
    // The fan keeps running between two readings and its PWM comes from timer 2, which stops in
    // POWER-DOWN. So a nap uses IDLE sleep (about 6 mA). Timer 0 (millis) is stopped so that it
    // does not wake the CPU every millisecond.
    set_sleep_mode(SLEEP_MODE_IDLE);
    uint8_t savedTimsk0 = TIMSK0;
    TIMSK0 = 0;
    attachInterrupt(digitalPinToInterrupt(WAKE_PIN), wakeISR, LOW);
    while (!wakeFlag) {
      noInterrupts();
      if (!wakeFlag) {
        sleep_enable();
        interrupts();
        sleep_cpu();
        sleep_disable();
      }
      interrupts();
    }
    TIMSK0 = savedTimsk0;
  } else {
    // SLEEP mode: fan and LED are off, so the lowest power mode is used
    set_sleep_mode(SLEEP_MODE_PWR_DOWN);
    noInterrupts();
    sleep_enable();
    attachInterrupt(digitalPinToInterrupt(WAKE_PIN), wakeISR, LOW);
    sleep_bod_disable();
    interrupts();
    sleep_cpu();
    sleep_disable();
  }

  // ---- Awake again ----
  unsigned long t0 = millis();
  while (digitalRead(WAKE_PIN) == LOW && millis() - t0 < 1000UL) {}

  Wire.begin();
  Wire.setWireTimeout(25000, true);
  sensors.powerOnAll();
  sensors.clearReadings();
  startSdPowerOn();
  if (!nap) {                           // back from SLEEP: new AUTO session
    autoFan = FAN_MEDIUM;
    autoLed = LED_OFF;
  }

  mode = M_AUTO;
  maintBuz = false;
  maintFan = FAN_OFF;
  maintLed = LED_MAINT;
  alarmMask = 0;
  beeping = false;
  testUntil = 0;
  lastLive = 0;
  lastAlarmCheck = 0;
  startCycle();
  announceMode();                       // "!A" + fan and LED status
}

// All pins of the Pro Mini are used (D0-D13, A0-A5), so there is nothing to switch off here.

void setup() {
  Serial.begin(9600);
  pinMode(WAKE_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT); digitalWrite(BUZZER_PIN, LOW);
  pinMode(SD_POWER, OUTPUT);   digitalWrite(SD_POWER, HIGH);
  outputs.begin();                       // fan off, LED off until the first loop

  Wire.begin();
  Wire.setWireTimeout(25000, true);

  rtcOk = rtc.begin();
  if (rtcOk) {
#ifdef SET_RTC_NOW
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
#endif
  }

  sensors.begin();
  startSdPowerOn();
  startCycle();
  announceMode();
  tone(BUZZER_PIN, BUZZER_HZ, 150);
}

void loop() {
  unsigned long now = millis();

  updateSdInit(now);
  sensors.update(now);
  pollEsp();

  now = millis();
  if (state != IDLE && now - ackStart >= ACK_TIMEOUT) {
    finishAttempt(false);
  }

  switch (mode) {
    case M_AUTO:
      if (runCycle(now) && (long)(now - napRetryAt) >= 0) {
        napSleep = true;
        mode = M_SLEEP;
      }
      if (cycleSampled && backlogPending && state == IDLE &&
          now - lastBacklogTry >= (online ? RETRY_ONLINE : RETRY_OFFLINE)) {
        lastBacklogTry = now;
        flushTried = true;
        sendNextBacklog();
      }
      break;

    case M_MAINT:
      if (now - lastLive >= LIVE_INTERVAL) {
        lastLive = now;
        sendStatus();
        sendOutputs();
      }
      if (sensors.isCheckDone(now)) {
        sensors.printCheckResult(Serial);
        sendStatus();
      }
      break;

    case M_SLEEP:
      if (state == IDLE) {
        enterSleep(napSleep);
      }
      break;
  }

  updateAlarm(now);
  updateBuzzer(now);
  applyOutputs(now);
}