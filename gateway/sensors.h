// =====================================================================
//  sensors.h – gateway's own sensors: PIR (interrupt), MQ-2, DHT22
// =====================================================================
#pragma once
#include <DHT.h>
#include "gw_types.h"

static DHT dht(PIN_DHT, DHT22);
static float    mq2Baseline = 0;
static int      mq2CalBuf[30];
static uint8_t  mq2CalN = 0;

// ---------------------------------------------------------------- PIR ISR (E2)
// Only records the time; all processing happens in SenseTask (deferred).
void IRAM_ATTR onPirChange() {
  if (digitalRead(PIN_PIR)) {
    gLastMotionMs = millis();
    gPirEdges++;
  }
}

inline void sensorsBegin() {
  pinMode(PIN_PIR, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_PIR), onPirChange, CHANGE);
  dht.begin();
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_MQ2, ADC_11db);   // ~0-3.1 V range on ESP32-S3
  gLastMotionMs = millis();
}

inline int readMq2Raw() {
  long s = 0;
  for (int i = 0; i < MQ2_SAMPLES; i++) { s += analogRead(PIN_MQ2); delayMicroseconds(200); }
  return s / MQ2_SAMPLES;
}

// Clean-air baseline = median of 30 readings taken after the warm-up.
// Recalibrate from the dashboard ("mq2cal") in fresh air if needed.
inline void mq2StartCalibration() { mq2CalN = 0; mq2Baseline = 0; }

static int cmpInt(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

// Called once per second by SenseTask
inline void readGatewaySensors(GwSample &s) {
  static uint32_t lastDht = 0;
  static float lastT = NAN, lastH = NAN;
  s.ms = millis();

  if (millis() - lastDht >= DHT_PERIOD_MS || isnan(lastT)) {
    lastDht = millis();
    float t = dht.readTemperature(), h = dht.readHumidity();
    if (!isnan(t) && t > -10 && t < 70) lastT = t;      // keep last good value on read errors
    if (!isnan(h)) lastH = h;
  }
  s.room_t = isnan(lastT) ? 30.0f : lastT;              // fallback until the first good read
  s.hum = isnan(lastH) ? 0 : lastH;

  s.pirNow = digitalRead(PIN_PIR);
  if (s.pirNow) gLastMotionMs = millis();
  // Read the ISR-written time BEFORE millis(): if the PIR ISR fires in between, now - last
  // would go negative, wrap to ~71000 min and look like "nobody here for 30 min" to the AI.
  uint32_t lastMotion = gLastMotionMs;
  uint32_t now = millis();
  s.idleMin = (int32_t)(now - lastMotion) > 0 ? (now - lastMotion) / 60000.0f : 0.0f;

  s.mq2Raw = readMq2Raw();
  bool warm = millis() > MQ2_WARMUP_S * 1000UL;
  if (warm && mq2Baseline <= 0) {
    if (mq2CalN < 30) mq2CalBuf[mq2CalN++] = s.mq2Raw;
    if (mq2CalN == 30) {
      qsort(mq2CalBuf, 30, sizeof(int), cmpInt);
      mq2Baseline = max(mq2CalBuf[15], 50);
      Serial.printf("[mq2] baseline = %.0f\n", mq2Baseline);
    }
  }
  s.mq2Ready = mq2Baseline > 0;
  s.mq2Ratio = s.mq2Ready ? s.mq2Raw / mq2Baseline : 1.0f;
}
