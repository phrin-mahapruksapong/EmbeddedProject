// =====================================================================
//  tasks.h – the FreeRTOS tasks (E1); DisplayTask lives in display.h
//
//   Task           prio  trigger            job
//   SafetyTask      5    button sem / 100ms override button, countdown, servo, LEDs
//   RxTask          4    qRx (ESP-NOW)      validate packets, ACK, node statistics
//   SenseTask       4    every 1 s          PIR / MQ-2 / DHT22 -> qSample
//   InferenceTask   3    qSample            features, AI model, burner states, alerts
//   CloudTask       2    qCloud / 20 ms     Wi-Fi, MQTT/TLS, backlog, LINE, OTA start
//   DisplayTask     1    every 0.5 s        OLED status screen (display.h); nothing depends on it
//
//  Why: stopping the stove must never wait for anything (highest); sensing and
//  receiving must not miss data; inference tolerates a few ms; network calls can
//  block for seconds, so they run lowest and hold no lock the others need.
// =====================================================================
#pragma once
#include <stdarg.h>
#include "gw_types.h"
#include "sensors.h"
#include "actuators.h"
#include "link.h"
#include "ai.h"
#include "cloud.h"

static volatile BurnerState gWorst = ST_WARMUP;
static volatile uint32_t gOverrideUntil = 0;     // after the user cancels, no new countdown until then
static volatile uint8_t gCountdownNode = 0;     // what started the countdown: burner id, 0 = gas leak

// ---------------------------------------------------------------- alerts
// node = burner the alert is about (0 = whole kitchen). Rate limiting is per (type, burner).
void alertf(const char *type, uint8_t node, const char *fmt, ...) {
  Alert a;
  snprintf(a.key, sizeof(a.key), "%s%u", type, node);
  a.critical = !strncmp(type, "danger", 6) || !strcmp(type, "off") || !strcmp(type, "stopped") || !strcmp(type, "gas");
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(a.text, sizeof(a.text), fmt, ap);
  va_end(ap);
  if (n >= (int)sizeof(a.text)) {               // truncated: never leave half a UTF-8 character
    size_t end = sizeof(a.text) - 1;
    while (end > 0 && ((uint8_t)a.text[end] & 0xC0) == 0x80) end--;
    a.text[end] = 0;
  }
  // English line for the Serial Monitor (Thai shows up as broken characters there)
  const char *t = type;
  if (!strcmp(t, "danger") && node == 0)  snprintf(a.en, sizeof(a.en), "GAS LEAK -> closing gas valve in %d s (button = cancel)", (int)gCountdownLeft);
  else if (!strcmp(t, "danger"))          snprintf(a.en, sizeof(a.en), "burner %u DANGER -> closing gas in %d s (button = cancel)", node, (int)gCountdownLeft);
  else if (!strcmp(t, "danger_nc"))       snprintf(a.en, sizeof(a.en), "burner %u DANGER, no auto shut-off (%s)", node, gKnob == KNOB_OFF ? "gas already off" : "user cancelled");
  else if (!strcmp(t, "abort"))           snprintf(a.en, sizeof(a.en), "back to normal -> shut-off cancelled");
  else if (!strcmp(t, "cancel"))          snprintf(a.en, sizeof(a.en), "button pressed -> shut-off cancelled");
  else if (!strcmp(t, "off"))             { if (node) snprintf(a.en, sizeof(a.en), "GAS VALVE CLOSED (cause: burner %u)", node);
                                            else      snprintf(a.en, sizeof(a.en), "GAS VALVE CLOSED (cause: gas leak)"); }
  else if (!strcmp(t, "stopped"))         snprintf(a.en, sizeof(a.en), "valve move stopped by the button");
  else if (!strcmp(t, "watch"))           snprintf(a.en, sizeof(a.en), "burner %u WATCH: stove on, nobody in the kitchen", node);
  else if (!strcmp(t, "gas"))             snprintf(a.en, sizeof(a.en), "GAS / SMOKE while every burner is off");
  else if (!strcmp(t, "offline"))         snprintf(a.en, sizeof(a.en), "burner %u node OFFLINE", node);
  else if (!strcmp(t, "sensor"))          snprintf(a.en, sizeof(a.en), "burner %u temperature sensor error", node);
  else                                    snprintf(a.en, sizeof(a.en), "%s (burner %u)", type, node);
#if SERIAL_THAI
  Serial.printf("[alert] %s | %s\n", a.en, a.text);
#else
  Serial.printf("[alert] %s\n", a.en);
#endif
  if (xQueueSend(qAlert, &a, 0) != pdTRUE) Serial.println("[alert] queue full, dropped");
}

// ---------------------------------------------------------------- SafetyTask (prio 5)
void safetyTask(void *) {
  uint32_t lastTick = millis();
  for (;;) {
    // 1) override button (given by the ISR)
    if (xSemaphoreTake(semButton, pdMS_TO_TICKS(100)) == pdTRUE) {
      if (gCountdown) {
        gCountdown = false;
        gOverrideUntil = millis() + (gDemo ? 30000UL : 300000UL);
        alertf("cancel", gCountdownNode, "\xE2\x84\xB9\xEF\xB8\x8F ผู้ใช้กดยกเลิกการปิดแก๊สที่เครื่องแล้ว");
      } else {
        Serial.println("[safety] button pressed (no countdown running)");
      }
    }

    // 2) commands from InferenceTask / dashboard
    SafetyCmd c;
    while (xQueueReceive(qSafety, &c, 0) == pdTRUE) {
      if (c.type == SC_START_COUNTDOWN && !gCountdown && gKnob == KNOB_ON && millis() > gOverrideUntil) {
        gCountdownNode = c.node;
        gCountdownLeft = gDemo ? DEMO_COUNTDOWN_S : COUNTDOWN_S;
        gCountdown = true;
        if (c.node == 0)
          alertf("danger", 0, "\xF0\x9F\x9A\xA8 ตรวจพบแก๊สรั่ว ระบบจะปิดวาล์วแก๊สใน %d วินาที กดปุ่มที่เครื่องเพื่อยกเลิก", gCountdownLeft);
        else
          alertf("danger", c.node, "\xF0\x9F\x94\xA5 เตา %u ผิดปกติ (หม้ออาจแห้งหรือมีควัน) ไม่มีคนในครัว ระบบจะปิดแก๊สทั้ง 2 เตาใน %d วินาที กดปุ่มที่เครื่องเพื่อยกเลิก",
                 c.node, gCountdownLeft);
      } else if (c.type == SC_ABORT_COUNTDOWN && gCountdown) {
        gCountdown = false;
        alertf("abort", gCountdownNode, "\xE2\x9C\x94\xEF\xB8\x8F กลับสู่ภาวะปกติแล้ว ยกเลิกการปิดแก๊สอัตโนมัติ");
      } else if (c.type == SC_RESET_KNOB) {
        if (gDemo && !gCountdown) { Serial.println("[safety] demo reset: knob back to ON"); moveKnob(false); }
        else Serial.println("[safety] knob reset refused (only in demo mode, never during a countdown)");
      }
    }

    // 3) countdown, once per second
    if (millis() - lastTick >= 1000) {
      lastTick = millis();
      if (gCountdown && --gCountdownLeft <= 0) {
        gCountdown = false;
        bool ok = moveKnob(true);
        if (ok && gCountdownNode == 0) alertf("off", 0, "\xE2\x9C\x85 ปิดวาล์วแก๊สแล้ว (สาเหตุ: แก๊สรั่ว) เปิดหน้าต่างและตรวจสอบห้องครัว");
        else if (ok) alertf("off", gCountdownNode, "\xE2\x9C\x85 ปิดแก๊สแล้ว ทั้ง 2 เตา (สาเหตุ: เตา %u) กรุณาตรวจสอบห้องครัว", gCountdownNode);
        else    alertf("stopped", gCountdownNode, "\xE2\x9A\xA0\xEF\xB8\x8F การหมุนปิดแก๊สถูกหยุดด้วยปุ่ม");
      }
    }
    updateIndicators(gWorst);
  }
}

// ---------------------------------------------------------------- RxTask (prio 4)
void rxTask(void *) {
  RxItem it;
  for (;;) {
    if (xQueueReceive(qRx, &it, portMAX_DELAY) == pdTRUE) handlePacket(it);
  }
}

// ---------------------------------------------------------------- SenseTask (prio 4)
void senseTask(void *) {
  TickType_t wake = xTaskGetTickCount();
  GwSample s;
  for (;;) {
    readGatewaySensors(s);
    xSemaphoreTake(gMtx, portMAX_DELAY);
    gSample = s;
    xSemaphoreGive(gMtx);
    xQueueOverwrite(qSample, &s);
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(SAMPLE_PERIOD_MS));
  }
}

// ---------------------------------------------------------------- InferenceTask (prio 3)
static void onStateChange(uint8_t id, BurnerState from, BurnerState to, const GwSample &s) {
  Serial.printf("[ai] burner %u: %s -> %s\n", id, STATE_NAME[from], STATE_NAME[to]);
  if (to == ST_WATCH)
    alertf("watch", id, "\xE2\x9A\xA0\xEF\xB8\x8F เตา %u เปิดอยู่ ไม่มีคนในครัวมา %.0f นาที", id,
           s.idleMin * (gDemo ? DEMO_IDLE_MULT : 1.0f));
  else if (to == ST_OFFLINE && from != ST_WARMUP)
    alertf("offline", id, "\xF0\x9F\x93\xB4 เซนเซอร์เตา %u ขาดการเชื่อมต่อ", id);
  else if (to == ST_SENSOR_ERR)
    alertf("sensor", id, "\xF0\x9F\x9B\xA0\xEF\xB8\x8F เซนเซอร์อุณหภูมิของเตา %u อ่านค่าไม่ได้", id);
}

static void checkGasLeak(const GwSample &s, bool anyFlame) {
  static uint8_t hold = 0;
  if (!s.mq2Ready) return;
  if (!anyFlame && s.mq2Ratio > GAS_LEAK_RATIO) {
    if (++hold >= GAS_LEAK_HOLD_S && !gGasLeak) {
      gGasLeak = true;
      alertf("gas", 0, "\xF0\x9F\x9A\xA8 ตรวจพบแก๊สหรือควันขณะเตาดับ (MQ-2 = %.1f เท่าของปกติ) เปิดหน้าต่าง", s.mq2Ratio);
    }
#if GAS_LEAK_CLOSES_VALVE
    if (gGasLeak) { SafetyCmd c = {SC_START_COUNTDOWN, 0}; xQueueSend(qSafety, &c, 0); }   // ignored if already running / off / cancelled
#endif
  } else {
    hold = 0;
    if (gGasLeak && s.mq2Ratio < GAS_LEAK_RATIO * 0.8f) {
      gGasLeak = false;
      if (gCountdown && gCountdownNode == 0) { SafetyCmd c = {SC_ABORT_COUNTDOWN, 0}; xQueueSend(qSafety, &c, 0); }
    }
  }
}

void inferenceTask(void *) {
  GwSample s;
  for (;;) {
    if (xQueueReceive(qSample, &s, pdMS_TO_TICKS(2000)) != pdTRUE) continue;
    uint32_t now = millis();
    bool anyFlame = false;
    BurnerState worst = ST_WARMUP;
    Snapshot snap = {};
    snap.epoch = epochNow();
    snap.upS = now / 1000;
    snap.room_t = s.room_t; snap.hum = s.hum; snap.idleMin = s.idleMin;
    snap.mq2Raw = s.mq2Raw; snap.mq2Ratio = s.mq2Ratio; snap.pir = s.pirNow;
    snap.knob = gKnob; snap.demo = gDemo; snap.demoK = gDemoK;

    for (uint8_t id = 1; id <= MAX_NODES; id++) {
      NodeInfo &n = gNodes[id];
      xSemaphoreTake(gMtx, portMAX_DELAY);
      bool seen = n.seen;
      ReadingMsg r = n.last;
      uint32_t rxMs = n.lastRxMs, rx = n.rxCount, lost = n.lostCount;
      xSemaphoreGive(gMtx);
      if (!seen) continue;

      BurnerState prev = n.state, next;
      bool online = (int32_t)(millis() - rxMs) < (int32_t)NODE_TIMEOUT_MS;   // signed: rxMs may be newer than `now`
      if (!online) {
        next = ST_OFFLINE;
        n.ring.reset();
        n.dangerStreak = 0;
      } else if (r.status & ST_MLX_ERROR) {
        next = ST_SENSOR_ERR;
        n.ring.reset();
        n.dangerStreak = 0;
      } else {
        if (r.flame) anyFlame = true;
        // replayed curves are already in real stove units -> never scale them
        float k = (gDemo && !(r.status & ST_REPLAY)) ? gDemoK : 1.0f;
        n.panForAi = s.room_t + (r.pan_t - s.room_t) * k;          // k = 1 outside demo
        float idle = s.idleMin * (gDemo ? DEMO_IDLE_MULT : 1.0f);
        pushFeatureRow(n.ring, n.panForAi, s.room_t, r.flame, idle, s.mq2Ratio);
        if (n.ring.full()) {
          uint32_t us = classify(n.ring, n.prob);
          int best = 0;
          for (int c = 1; c < 3; c++) if (n.prob[c] > n.prob[best]) best = c;
          next = (BurnerState)(ST_SAFE + best);
          // Sanity guard: a burner whose flame is off and whose pan is near room temperature cannot be
          // boiling dry. Without it the (mock-trained) model calls DANGER on smoke/gas alone, which is
          // the gas-leak rule's job. Real pan_t, not the demo-scaled value; replay always has flame = 1.
          if (next != ST_SAFE && !r.flame && (r.pan_t - s.room_t) < COLD_PAN_DELTA_C) next = ST_SAFE;
          // saturate: a uint8_t would wrap to 0 after 255 s of DANGER
          n.dangerStreak = (next == ST_DANGER) ? (n.dangerStreak < 255 ? n.dangerStreak + 1 : 255) : 0;
          n.calmStreak = (next != ST_DANGER) ? (n.calmStreak < 255 ? n.calmStreak + 1 : 255) : 0;
          n.latencyMs = millis() - rxMs;                            // packet arrival -> decision
          static uint32_t lastPrint = 0;
          if (millis() - lastPrint > 10000) { lastPrint = millis(); Serial.printf("[ai] inference %lu us (%s)\n", us, modelName()); }
        } else {
          next = ST_WARMUP;
        }
        if (gCsvLog)   // raw values for data collection (NOT scaled, real idle time)
          Serial.printf("LOG,%u,%lu,%lu,%.2f,%.2f,%.1f,%u,%u,%.3f,%d,%.3f,%s,%lu,%lu,%lu\n", id, (unsigned long)snap.epoch,
                        (unsigned long)now, r.pan_t, s.room_t, s.hum, r.flame, s.pirNow, s.idleMin, s.mq2Raw, s.mq2Ratio,
                        STATE_NAME[next], (unsigned long)rx, (unsigned long)lost, (unsigned long)n.latencyMs);
      }
      // the user re-lit the burner after an automatic shut-off -> knob is ON again
      if (gKnob == KNOB_OFF && online && r.flame && !n.lastFlame) {
        gKnob = KNOB_ON;
        Serial.printf("[ai] burner %u flame back on after shut-off: gas valve considered ON\n", id);
      }
      n.lastFlame = online && r.flame;
      if (next != prev) onStateChange(id, prev, next, s);
      n.state = next;

      // closed loop: the servo is the main gas valve, so ANY burner in DANGER can close it
      {
        if (n.dangerStreak >= DANGER_CONSEC) {
          // DANGER confirmed but the countdown cannot start (user cancelled recently, or the
          // knob is already OFF): the countdown alert will not be sent, so warn here instead.
          // While the knob is MOVING the "off"/"stopped" alert follows anyway.
          bool blocked = (gKnob == KNOB_OFF) || (gKnob == KNOB_ON && millis() <= gOverrideUntil);
          if (n.dangerStreak == DANGER_CONSEC && blocked && !gCountdown)
            alertf("danger_nc", id, "\xF0\x9F\x94\xA5 เตา %u ผิดปกติ ไม่มีคนในครัว ระบบไม่ได้ปิดแก๊สอัตโนมัติ (%s) กรุณาไปตรวจสอบทันที", id,
                   gKnob == KNOB_OFF ? "แก๊สถูกปิดไปแล้ว" : "ผู้ใช้เพิ่งกดยกเลิก");
          SafetyCmd c = {SC_START_COUNTDOWN, id};
          xQueueSend(qSafety, &c, 0);
        }
        // (cancelling a running countdown is decided once for all burners, after this loop)
      }
      if (next >= ST_SAFE && next <= ST_DANGER && next > worst) worst = next;   // most severe burner

      NodeSnap &ns = snap.n[id - 1];
      ns.online = online; ns.state = next; ns.flame = r.flame; ns.status = r.status;
      ns.pan_t = r.pan_t; ns.panAi = n.panForAi;
      memcpy(ns.p, n.prob, sizeof(ns.p));
      ns.rx = rx; ns.lost = lost; ns.latMs = n.latencyMs;
    }
    gWorst = worst;
    // A burner countdown is cancelled only when EVERY burner has been non-DANGER for ABORT_CONSEC
    // results in a row (offline / sensor-error burners cannot confirm DANGER, so they count as calm).
    if (gCountdown && gCountdownNode != 0) {
      bool allCalm = true;
      for (uint8_t id = 1; id <= MAX_NODES; id++) {
        NodeInfo &n = gNodes[id];
        if (!n.seen || n.state == ST_OFFLINE || n.state == ST_SENSOR_ERR || n.state == ST_WARMUP) continue;
        if (n.state == ST_DANGER || n.calmStreak < ABORT_CONSEC) allCalm = false;
      }
      if (allCalm) { SafetyCmd c = {SC_ABORT_COUNTDOWN, gCountdownNode}; xQueueSend(qSafety, &c, 0); }
    }
    checkGasLeak(s, anyFlame);
    snap.gasLeak = gGasLeak;
    if (xQueueSend(qCloud, &snap, 0) != pdTRUE) Serial.println("[ai] cloud queue full");
  }
}

// ---------------------------------------------------------------- CloudTask (prio 2)
void cloudTask(void *) {
  mqttBegin();
  backlogBegin();
  Snapshot snap;
  for (;;) {
    wifiMaintain();
    otaMaintain();
    bool up = mqttMaintain();
    while (xQueueReceive(qCloud, &snap, 0) == pdTRUE) {
      if (up && gBacklogCount == 0 && publishLive(snap)) continue;
      backlogPush(snap);                         // offline or publish failed -> keep it (E4)
    }
    if (up) backlogFlush();
    processAlerts();
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}
