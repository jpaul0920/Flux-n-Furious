#include "SensorHub.h"

SensorHub::SensorHub(uint8_t pmsRx, uint8_t pmsTx, uint8_t pmsSw,
                     uint8_t sgpSw, uint8_t dhtVcc, uint8_t dhtPin)
  : _pmsRx(pmsRx), _pmsSw(pmsSw), _sgpSw(sgpSw), _dhtVcc(dhtVcc), _dhtPin(dhtPin),
    _pmsSerial(pmsRx, pmsTx), _pms(_pmsSerial), _dht(dhtPin, DHT22),
    _pwrMask(0), _sgpOk(false),
    _sgpInitPending(false), _dhtInitPending(false),
    _sgpReadyAt(0), _dhtReadyAt(0), _pmsOnAt(0), _lastSgp(0),
    _checkActive(false), _checkTarget('A'), _checkUntil(0) {
  clearReadings();
}

void SensorHub::begin() {
  pinMode(_pmsSw, OUTPUT); digitalWrite(_pmsSw, LOW);
  pinMode(_sgpSw, OUTPUT); digitalWrite(_sgpSw, HIGH);
  pinMode(_dhtVcc, OUTPUT); digitalWrite(_dhtVcc, LOW);
  powerOnAll();
}

void SensorHub::clearReadings() {
  _cur.pm1 = _cur.pm25 = _cur.pm10 = _cur.eco2 = _cur.tvoc = VAL_NA_U16;
  _cur.temp10 = _cur.hum10 = VAL_NA_I16;
}

int16_t SensorHub::floatToTenths(float f) {
  if (isnan(f)) return VAL_NA_I16;
  return (int16_t)(f * 10.0f + (f >= 0.0f ? 0.5f : -0.5f));
}

void SensorHub::setPower(uint8_t bit, bool on) {
  if (on == ((_pwrMask & bit) != 0)) return;
  unsigned long now = millis();

  if (bit == 1) { // PMS7003 (HIGH = on)
    if (on) {
      digitalWrite(_pmsSw, HIGH);
      _pmsSerial.begin(9600);
      _pmsOnAt = now;
    } else {
      digitalWrite(_pmsSw, LOW);
      _pmsSerial.end();
      pinMode(_pmsRx, INPUT);
      digitalWrite(_pmsRx, LOW);
      _cur.pm1 = _cur.pm25 = _cur.pm10 = VAL_NA_U16;
    }
  } else if (bit == 2) { // SGP30 (LOW = on)
    if (on) {
      digitalWrite(_sgpSw, LOW);
      _sgpInitPending = true;
      _sgpReadyAt = now + 250UL; // non-blocking 250ms wait
    } else {
      digitalWrite(_sgpSw, HIGH);
      _sgpInitPending = false;
      _sgpOk = false;
      _cur.eco2 = _cur.tvoc = VAL_NA_U16;
    }
  } else if (bit == 4) { // DHT22 (HIGH = on)
    if (on) {
      digitalWrite(_dhtVcc, HIGH);
      _dhtInitPending = true;
      _dhtReadyAt = now + 1500UL; // non-blocking 1500ms wait
    } else {
      digitalWrite(_dhtVcc, LOW);
      _dhtInitPending = false;
      pinMode(_dhtPin, OUTPUT);
      digitalWrite(_dhtPin, LOW);
      _cur.temp10 = _cur.hum10 = VAL_NA_I16;
    }
  }

  if (on) _pwrMask |= bit;
  else    _pwrMask &= (uint8_t)~bit;
}

void SensorHub::applyPower(uint8_t mask) {
  for (uint8_t bit = 1; bit <= 4; bit <<= 1) {
    setPower(bit, (mask & bit) != 0);
  }
}

void SensorHub::powerOffAll() {
  applyPower(0);
  _checkActive = false;
}

void SensorHub::powerOnAll() {
  applyPower(7);
  _lastSgp = 0;
}

void SensorHub::pollPms() {
  if (!(_pwrMask & 1)) return;
  PMS::DATA d;
  if (_pms.read(d)) {
    _cur.pm1  = d.PM_AE_UG_1_0;
    _cur.pm25 = d.PM_AE_UG_2_5;
    _cur.pm10 = d.PM_AE_UG_10_0;
  }
}

void SensorHub::readDht() {
  if (!(_pwrMask & 4) || _dhtInitPending) return;
  _cur.hum10  = floatToTenths(_dht.readHumidity());
  _cur.temp10 = floatToTenths(_dht.readTemperature());
}

void SensorHub::update(unsigned long now) {
  // Handle non-blocking sensor initialization
  if (_sgpInitPending && (long)(now - _sgpReadyAt) >= 0) {
    _sgpInitPending = false;
    _sgpOk = _sgp.begin();
  }
  if (_dhtInitPending && (long)(now - _dhtReadyAt) >= 0) {
    _dhtInitPending = false;
    _dht.begin();
  }

  // Continuous PMS polling
  pollPms();

  // 1 Hz SGP30 polling
  if (_sgpOk && (now - _lastSgp >= 1000UL)) {
    _lastSgp = now;
    if (_sgp.IAQmeasure()) {
      _cur.eco2 = _sgp.eCO2;
      _cur.tvoc = _sgp.TVOC;
    }
  }
}

void SensorHub::startCheck(char which) {
  _checkTarget = which;
  _checkActive = true;
  unsigned long now = millis();

  bool tP = (which == 'A' || which == 'P');
  bool tG = (which == 'A' || which == 'G');
  bool tD = (which == 'A' || which == 'D');

  if (tP) {
    setPower(1, true);
    _cur.pm1 = _cur.pm25 = _cur.pm10 = VAL_NA_U16;
  }
  if (tG) {
    setPower(2, true);
    _cur.eco2 = _cur.tvoc = VAL_NA_U16;
  }
  if (tD) {
    setPower(4, true);
    _cur.temp10 = _cur.hum10 = VAL_NA_I16;
  }

  _checkUntil = now + 3000UL;
  if (tP && (long)((_pmsOnAt + 8000UL) - _checkUntil) > 0) {
    _checkUntil = _pmsOnAt + 8000UL;
  }
}

bool SensorHub::isCheckDone(unsigned long now) {
  if (!_checkActive) return false;

  bool tP = (_checkTarget == 'A' || _checkTarget == 'P');
  bool tG = (_checkTarget == 'A' || _checkTarget == 'G');
  bool tD = (_checkTarget == 'A' || _checkTarget == 'D');

  // Wait for any pending init timers to finish
  if ((tG && _sgpInitPending) || (tD && _dhtInitPending)) return false;

  // Wait for PMS frame or timeout
  if (tP && _cur.pm25 == VAL_NA_U16 && (long)(now - _checkUntil) < 0) {
    return false;
  }

  // Grab SGP30 & DHT22 once ready
  if (tG && _sgpOk && _sgp.IAQmeasure()) {
    _cur.eco2 = _sgp.eCO2;
    _cur.tvoc = _sgp.TVOC;
  }
  if (tD) {
    _dht.read(true);
    readDht();
  }

  _checkActive = false;
  return true;
}

void SensorHub::printCheckResult(Print &out) {
  bool tP = (_checkTarget == 'A' || _checkTarget == 'P');
  bool tG = (_checkTarget == 'A' || _checkTarget == 'G');
  bool tD = (_checkTarget == 'A' || _checkTarget == 'D');

  out.print(F("@C,"));
  if (tP) { printU16Val(out, _cur.pm1, true); printU16Val(out, _cur.pm25, true); printU16Val(out, _cur.pm10, true); }
  else out.print(F("X,X,X,"));
  if (tG) { printU16Val(out, _cur.eco2, true); printU16Val(out, _cur.tvoc, true); }
  else out.print(F("X,X,"));
  if (tD) { printFixed1(out, _cur.temp10, true); printFixed1(out, _cur.hum10, false); }
  else out.print(F("X,X"));
  out.println();
}

void SensorHub::printU16Val(Print &out, uint16_t v, bool comma) {
  if (v == VAL_NA_U16) out.print(F("NA"));
  else { out.print(v); out.print(F(".0")); }
  if (comma) out.write(',');
}

void SensorHub::printFixed1(Print &out, int16_t v, bool comma) {
  if (v == VAL_NA_I16) out.print(F("NA"));
  else {
    if (v < 0) { out.write('-'); v = -v; }
    out.print(v / 10);
    out.write('.');
    out.print(v % 10);
  }
  if (comma) out.write(',');
}

void SensorHub::printReading(Print &out, const Reading &r) {
  printU16Val(out, r.pm1,    true);
  printU16Val(out, r.pm25,   true);
  printU16Val(out, r.pm10,   true);
  printU16Val(out, r.eco2,   true);
  printU16Val(out, r.tvoc,   true);
  printFixed1(out, r.temp10, true);
  printFixed1(out, r.hum10,  false);
}