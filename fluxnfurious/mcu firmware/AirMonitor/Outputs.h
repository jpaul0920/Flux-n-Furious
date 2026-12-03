#ifndef OUTPUTS_H
#define OUTPUTS_H

#include <Arduino.h>

// 12 V fan on a PWM pin (IRLZ44N low-side switch) and a red / green status LED.
// Yellow = red and green on together.

// Fan speeds as PWM duty (0-255). Many 12 V fans stall below about 30 %, so SLOW is not lower.
// Change these three numbers to tune the speeds.
const uint8_t FAN_DUTY_SLOW   = 90;    // about 35 %
const uint8_t FAN_DUTY_MEDIUM = 165;   // about 65 %
const uint8_t FAN_DUTY_FAST   = 255;   // 100 %

enum FanLevel : uint8_t { FAN_OFF = 0, FAN_SLOW = 1, FAN_MEDIUM = 2, FAN_FAST = 3 };
enum LedColor : uint8_t { LED_OFF, LED_GREEN, LED_YELLOW, LED_RED, LED_MAINT };   // LED_MAINT = blinks green, yellow, red

class Outputs {
public:
  Outputs(uint8_t fanPin, uint8_t ledRedPin, uint8_t ledGreenPin, bool ledCommonAnode);

  void begin();
  void setFan(FanLevel level);
  void setLed(LedColor color);

  // Call often. It writes the fan PWM every time because tone() on the buzzer takes over
  // timer 2 and disconnects the PWM output of pin 3; writing again reconnects it.
  void update(unsigned long now);

  bool takeChanged();                       // true once after the fan level or LED colour changed
  void printStatus(Print &out) const;       // "%<level>,<percent>,<led code>"

  FanLevel fanLevel() const { return _fan; }
  LedColor ledColor() const { return _led; }

private:
  uint8_t _fanPin, _red, _green;
  bool _anode;
  FanLevel _fan;
  LedColor _led;
  bool _changed;

  uint8_t duty() const;
  uint8_t percent() const;
  char ledCode() const;
  void writeLed(bool red, bool green);
};

#endif
