#ifndef SENSOR_HUB_H
#define SENSOR_HUB_H

#include <Arduino.h>
#include <SoftwareSerial.h>
#include <Adafruit_SGP30.h>
#include <DHT.h>
#include <PMS.h>

const uint16_t VAL_NA_U16 = 0xFFFF;
const int16_t  VAL_NA_I16 = -32768;

struct Reading {
  uint16_t pm1, pm25, pm10, eco2, tvoc;
  int16_t  temp10, hum10;
};

class SensorHub {
public:
  SensorHub(uint8_t pmsRx, uint8_t pmsTx, uint8_t pmsSw,
            uint8_t sgpSw, uint8_t dhtVcc, uint8_t dhtPin);

  void begin();
  void update(unsigned long now);

  // Power control: bit0 = PMS7003, bit1 = SGP30, bit2 = DHT22
  void setPower(uint8_t bit, bool on);
  void applyPower(uint8_t mask);
  void powerOffAll();
  void powerOnAll();

  void readDht();
  void clearReadings();

  // Non-blocking sensor check (for MAINTENANCE mode)
  void startCheck(char which);
  bool isCheckDone(unsigned long now);
  void printCheckResult(Print &out);

  // Getters
  const Reading& getReading() const { return _cur; }
  uint8_t getPowerMask() const { return _pwrMask; }
  bool isSgpOk() const { return _sgpOk; }

  // Formatting helpers
  static void printU16Val(Print &out, uint16_t v, bool comma);
  static void printFixed1(Print &out, int16_t v, bool comma);
  static void printReading(Print &out, const Reading &r);

private:
  uint8_t _pmsRx, _pmsSw, _sgpSw, _dhtVcc, _dhtPin;

  SoftwareSerial _pmsSerial;
  PMS _pms;
  Adafruit_SGP30 _sgp;
  DHT _dht;

  Reading _cur;
  uint8_t _pwrMask;
  bool _sgpOk;

  // Non-blocking init timers
  bool _sgpInitPending, _dhtInitPending;
  unsigned long _sgpReadyAt, _dhtReadyAt, _pmsOnAt, _lastSgp;

  // Non-blocking maintenance check state
  bool _checkActive;
  char _checkTarget;
  unsigned long _checkUntil;

  static int16_t floatToTenths(float f);
  void pollPms();
};

#endif