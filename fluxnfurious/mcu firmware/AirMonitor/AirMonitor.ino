#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <RTClib.h>
#include <avr/sleep.h>
#include <avr/pgmspace.h>
#include "SensorHub.h"

#define DEBUG_LOG 0
#if DEBUG_LOG
  #define DBG(s) Serial.println(F(s))
#else
  #define DBG(s) ((void)0)
#endif

//#define SET_RTC_NOW

// ---------- Pins ----------
#define WAKE_PIN    2
#define PMS_RX_PIN  4
#define PMS_TX_PIN  3
#define BUZZER_PIN  5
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

const unsigned long ALARM_WARMUP_MS = SENSOR_WARMUP;
const unsigned int  BUZZER_HZ       = 2700;
const unsigned long BEEP_ON_MS      = 300UL;
const unsigned long BEEP_OFF_MS     = 700UL;

const char PENDING_FILE_P[] PROGMEM = "PENDING.CSV";
const char SYNC_FILE_P[]    PROGMEM = "SYNC.TXT";

SensorHub sensors(PMS_RX_PIN, PMS_TX_PIN, PMS_SWITCH, SGP_SWITCH, DHT_VCC, DHT_PIN);
RTC_DS3231 rtc;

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

void announceMode() {
  if (mode == M_AUTO)       Serial.println(F("!A"));
  else if (mode == M_MAINT) Serial.println(F("!M"));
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
      cycleSampled = true;
      sendLive();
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
    alarmMask = 0;
    noTone(BUZZER_PIN);
    beeping = false;

    if (m == M_MAINT) {
      sensors.powerOffAll();
    } else if (m == M_AUTO) {
      sensors.powerOnAll();
      sensors.clearReadings();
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
}

void enterSleep(bool nap) {
  if (digitalRead(WAKE_PIN) == LOW) {
    mode = M_AUTO;
    announceMode();
    return;
  }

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
  sensors.powerOffAll();
  SPI.end();
  Wire.end();
  digitalWrite(SD_POWER, HIGH);
  pinMode(SD_CS, OUTPUT); digitalWrite(SD_CS, LOW);
  pinMode(11, OUTPUT);    digitalWrite(11, LOW);
  pinMode(13, OUTPUT);    digitalWrite(13, LOW);
  pinMode(12, INPUT);

  ADCSRA = 0;
  set_sleep_mode(SLEEP_MODE_PWR_DOWN);
  noInterrupts();
  sleep_enable();
  attachInterrupt(digitalPinToInterrupt(WAKE_PIN), wakeISR, LOW);
  sleep_bod_disable();
  interrupts();
  sleep_cpu();
  sleep_disable();

  // ---- Awake again ----
  unsigned long t0 = millis();
  while (digitalRead(WAKE_PIN) == LOW && millis() - t0 < 1000UL) {}

  Wire.begin();
  Wire.setWireTimeout(25000, true);
  sensors.powerOnAll();
  sensors.clearReadings();
  startSdPowerOn();

  mode = M_AUTO;
  maintBuz = false;
  alarmMask = 0;
  beeping = false;
  testUntil = 0;
  lastLive = 0;
  lastAlarmCheck = 0;
  startCycle();
  Serial.println(F("!A"));
}

void disableUnusedPins() {
  pinMode(A1, INPUT_PULLUP);
  pinMode(A2, INPUT_PULLUP);
  pinMode(A3, INPUT_PULLUP);
  DIDR0 |= (1 << ADC1D) | (1 << ADC2D) | (1 << ADC3D);
}

void setup() {
  Serial.begin(9600);
  pinMode(WAKE_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT); digitalWrite(BUZZER_PIN, LOW);
  pinMode(SD_POWER, OUTPUT);   digitalWrite(SD_POWER, HIGH);
  disableUnusedPins();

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
      if (runCycle(now)) {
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
}