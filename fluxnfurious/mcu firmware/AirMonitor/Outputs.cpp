#include "Outputs.h"

Outputs::Outputs(uint8_t fanPin, uint8_t ledRedPin, uint8_t ledGreenPin, bool ledCommonAnode)
  : _fanPin(fanPin), _red(ledRedPin), _green(ledGreenPin), _anode(ledCommonAnode),
    _fan(FAN_OFF), _led(LED_OFF), _changed(true) {}

void Outputs::begin() {
  digitalWrite(_fanPin, LOW);  pinMode(_fanPin, OUTPUT);
  pinMode(_red, OUTPUT);
  pinMode(_green, OUTPUT);
  writeLed(false, false);
}

uint8_t Outputs::duty() const {
  switch (_fan) {
    case FAN_SLOW:   return FAN_DUTY_SLOW;
    case FAN_MEDIUM: return FAN_DUTY_MEDIUM;
    case FAN_FAST:   return FAN_DUTY_FAST;
    default:         return 0;
  }
}

uint8_t Outputs::percent() const {
  return (uint8_t)(((uint16_t)duty() * 100U + 127U) / 255U);
}

char Outputs::ledCode() const {
  switch (_led) {
    case LED_GREEN:  return 'G';
    case LED_YELLOW: return 'Y';
    case LED_RED:    return 'R';
    case LED_MAINT:  return 'B';      // blinking green, yellow, red
    default:         return 'O';      // off
  }
}

void Outputs::setFan(FanLevel level) {
  if (level != _fan) { _fan = level; _changed = true; }
}

void Outputs::setLed(LedColor color) {
  if (color != _led) { _led = color; _changed = true; }
}

// A LED that is "on" is HIGH for a common cathode LED and LOW for a common anode LED
void Outputs::writeLed(bool red, bool green) {
  digitalWrite(_red,   (red   != _anode) ? HIGH : LOW);
  digitalWrite(_green, (green != _anode) ? HIGH : LOW);
}

void Outputs::update(unsigned long now) {
  analogWrite(_fanPin, duty());       // 0 and 255 become plain LOW / HIGH (no timer needed)

  bool red = false, green = false;
  switch (_led) {
    case LED_GREEN:  green = true; break;
    case LED_YELLOW: red = green = true; break;
    case LED_RED:    red = true; break;
    case LED_MAINT: {                 // blinks green, yellow, red, one after the other (600 ms each)
      unsigned long t = now % 1800UL;
      if (t % 600UL < 450UL) {        // lit for 450 ms, dark for the last 150 ms of each colour
        if (t < 600UL)       green = true;                 // green
        else if (t < 1200UL) red = green = true;           // yellow
        else                 red = true;                   // red
      }
      break;
    }
    default: break;
  }
  writeLed(red, green);
}

bool Outputs::takeChanged() {
  bool c = _changed;
  _changed = false;
  return c;
}

void Outputs::printStatus(Print &out) const {
  out.write('%');
  out.print((uint8_t)_fan);
  out.write(',');
  out.print(percent());
  out.write(',');
  out.write(ledCode());
  out.println();
}
