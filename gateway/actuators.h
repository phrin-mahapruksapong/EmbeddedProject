// =====================================================================
//  actuators.h – servo on the stove knob, override button (ISR), buzzer, RGB LED
//  Safety: the servo can only turn the knob toward OFF (except the explicit
//  demo reset), every move has a timeout, and the button stops it at once.
// =====================================================================
#pragma once
#include <ESP32Servo.h>
#include "gw_types.h"

static Servo knobServo;

// ---------------------------------------------------------------- button ISR (E2)
void IRAM_ATTR onButton() {
  uint32_t now = millis();
  if (now - gButtonMs < 250) return;          // debounce
  gButtonMs = now;
  BaseType_t woke = pdFALSE;
  xSemaphoreGiveFromISR(semButton, &woke);    // deferred processing in SafetyTask
  portYIELD_FROM_ISR(woke);
}

inline void actuatorsBegin() {
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, BUZZER_ACTIVE_HIGH ? LOW : HIGH);   // silent at boot
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_BUTTON), onButton, FALLING);
  ESP32PWM::allocateTimer(0);
  knobServo.setPeriodHertz(50);
}

// Move the knob. Returns false if the user pressed the button during the move.
// toOff = true  -> turn toward OFF;  false -> back to ON (demo reset only)
inline bool moveKnob(bool toOff) {
  gKnob = KNOB_MOVING;
  xSemaphoreTake(semButton, 0);               // clear an old press
  knobServo.attach(PIN_SERVO, 500, 2400);
  bool stopped = false;
#if SERVO_CONTINUOUS
  int dir = toOff ? SERVO_CLOSE_SIGN : -SERVO_CLOSE_SIGN;
  knobServo.writeMicroseconds(SERVO_STOP_US + dir * SERVO_SPEED_US);
  uint32_t limit = SERVO_TURN_MS;
#else
  knobServo.write(toOff ? SERVO_OFF_ANGLE : SERVO_ON_ANGLE);
  uint32_t limit = SERVO_MOVE_MS;
#endif
  uint32_t t0 = millis();
  while (millis() - t0 < limit) {             // timeout = safe stop
    if (xSemaphoreTake(semButton, pdMS_TO_TICKS(10)) == pdTRUE) { stopped = true; break; }
  }
#if SERVO_CONTINUOUS
  knobServo.writeMicroseconds(SERVO_STOP_US);
  vTaskDelay(pdMS_TO_TICKS(80));
#endif
  knobServo.detach();                         // no holding torque, no creeping
  gKnob = (toOff && !stopped) ? KNOB_OFF : KNOB_ON;
  return !stopped;
}

// ---------------------------------------------------------------- buzzer + RGB LED
inline void rgb(uint8_t r, uint8_t g, uint8_t b) {
  rgbLedWrite(PIN_RGB, r, g, b);     // core 3.x (older cores: neopixelWrite)
}

inline void buzzer(bool on) { digitalWrite(PIN_BUZZER, (on == (bool)BUZZER_ACTIVE_HIGH) ? HIGH : LOW); }

static volatile uint32_t gBuzzTestUntil = 0;     // serial 'z' = 1 s buzzer test

// Called every 100 ms by SafetyTask.
// Buzzer patterns (silent otherwise, so it never beeps for nothing):
//   countdown running      0.3 s on / 0.3 s off   "the stove will be turned off - press the button"
//   gas leak               fast 0.1 s beeps
//   DANGER, no countdown   one short beep every 2 s (e.g. burner without motor, or user cancelled)
inline void updateIndicators(BurnerState worst) {
  static uint8_t tick = 0;
  tick++;
  bool slow = (tick / 3) % 2;
  bool fast = tick % 2;
  bool on = false;
  if (millis() < gBuzzTestUntil)    on = true;
  else if (gCountdown)              on = slow;
  else if (gGasLeak)                on = fast;
  else if (worst == ST_DANGER)      on = (tick % 20) < 2;
  buzzer(on);

  if (gGasLeak && slow)             rgb(40, 0, 40);
  else if (worst == ST_DANGER)      rgb(40, 0, 0);
  else if (worst == ST_WATCH)       rgb(30, 18, 0);
  else if (worst == ST_SAFE)        rgb(0, 25, 0);
  else                              rgb(0, 0, 25);        // warm-up / no data
}
