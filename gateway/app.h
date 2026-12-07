// =====================================================================
//  app.h – setup, Arduino loop (OTA + serial console)
// =====================================================================
#pragma once
#include "tasks.h"
#include "display.h"

inline void printStatus() {
  Serial.printf("\n=== Stove Guard gateway %s | up %lus | model: %s ===\n", FW_VERSION, millis() / 1000, modelName());
  Serial.printf("wifi %s ch%u rssi %d | mqtt %s | backlog %lu | demo %s k=%.1f | knob %s | countdown %s %d\n",
                WiFi.status() == WL_CONNECTED ? "OK" : "DOWN", gWifiChannel, WiFi.RSSI(),
                mqtt.connected() ? "OK" : "DOWN", (unsigned long)gBacklogCount, gDemo ? "ON" : "off", gDemoK,
                KNOB_NAME[gKnob], gCountdown ? "RUNNING" : "-", gCountdownLeft);
  Serial.printf("room %.1fC hum %.0f%% | pir %u idle %.1f min | mq2 %d ratio %.2f %s\n",
                gSample.room_t, gSample.hum, gSample.pirNow, gSample.idleMin, gSample.mq2Raw, gSample.mq2Ratio,
                gGasLeak ? "GAS LEAK" : "");
  for (int i = 1; i <= MAX_NODES; i++) {
    NodeInfo &n = gNodes[i];
    if (!n.seen) continue;
    uint32_t tot = n.rxCount + n.lostCount;
    Serial.printf("node %d: %-10s pan %.1f (ai %.1f) flame %u | P[safe %.2f watch %.2f danger %.2f] | rx %lu lost %lu dup %lu pdr %.1f%% lat %lums\n",
                  i, STATE_NAME[n.state], n.last.pan_t, n.panForAi, n.last.flame, n.prob[0], n.prob[1], n.prob[2],
                  n.rxCount, n.lostCount, n.dupCount, tot ? 100.0 * n.rxCount / tot : 0.0, n.latencyMs);
  }
}

inline void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    switch (c) {
      case 's': printStatus(); break;
      case 'l': gCsvLog = !gCsvLog; Serial.printf("CSV log %s (format: LOG,node,epoch,ms,pan_t,room_t,hum,flame,pir,idle_min,mq2,mq2_ratio,state,rx,lost,lat_ms)\n", gCsvLog ? "ON" : "OFF"); break;
      case 'd': gDemo = !gDemo; Serial.printf("demo mode %s\n", gDemo ? "ON" : "OFF"); break;
      case 'r': sendNodeCmd(1, CMD_REPLAY_START); Serial.println("replay start -> node 1"); break;
      case 'x': sendNodeCmd(1, CMD_REPLAY_STOP); Serial.println("replay stop -> node 1"); break;
      case 'b': xSemaphoreGive(semButton); break;
      case 'k': { SafetyCmd sc = {SC_RESET_KNOB, 0}; xQueueSend(qSafety, &sc, 0); } break;
      case 't': modelSelfTest(); break;
      case 'z': gBuzzTestUntil = millis() + 1000; Serial.println("buzzer test (1 s)"); break;
      case 'c': mq2StartCalibration(); Serial.println("MQ-2 recalibration (keep sensor in clean air)"); break;
    }
  }
}

inline void appSetup() {
  Serial.begin(115200);
  delay(500);
  Serial.printf("\n[boot] Smart Stove Guard gateway %s, model: %s, PSRAM %s\n",
                FW_VERSION, modelName(), psramFound() ? "yes" : "NO (check Tools > PSRAM)");
#if !USE_EDGE_IMPULSE
  modelSelfTest();
#endif

  gMtx      = xSemaphoreCreateMutex();
  semButton = xSemaphoreCreateBinary();
  qRx       = xQueueCreate(16, sizeof(RxItem));
  qSample   = xQueueCreate(1, sizeof(GwSample));      // overwrite = always the newest sample
  qSafety   = xQueueCreate(8, sizeof(SafetyCmd));
  qCloud    = xQueueCreate(8, sizeof(Snapshot));
  qAlert    = xQueueCreate(10, sizeof(Alert));

  actuatorsBegin();
  sensorsBegin();
  rgb(0, 0, 25);

  wifiBegin();          // must come before ESP-NOW: fixes the radio channel
  linkBegin();

  //                    function       name      stack  arg  prio core
  xTaskCreatePinnedToCore(safetyTask,    "safety",  6144, NULL, 5, NULL, 1);   // alertf: 400 B Alert + printf
  xTaskCreatePinnedToCore(rxTask,        "rx",      4096, NULL, 4, NULL, 1);
  xTaskCreatePinnedToCore(senseTask,     "sense",   4096, NULL, 4, NULL, 1);
  xTaskCreatePinnedToCore(inferenceTask, "infer",  16384, NULL, 3, NULL, 1);
  xTaskCreatePinnedToCore(cloudTask,     "cloud",  12288, NULL, 2, NULL, 0);
  xTaskCreatePinnedToCore(displayTask,   "display", 4096, NULL, 1, NULL, 0);
  Serial.println("[boot] tasks started - type 's' for status");
}

inline void appLoop() {
  otaHandle();
  handleSerial();
  delay(10);
}
