// =====================================================================
//  gw_types.h – shared data types, globals and FreeRTOS handles
// =====================================================================
#pragma once
#include <Arduino.h>
#include "config.h"
#include "messages.h"

// ---------------------------------------------------------------- states
enum BurnerState : uint8_t { ST_WARMUP = 0, ST_SAFE, ST_WATCH, ST_DANGER, ST_OFFLINE, ST_SENSOR_ERR };
static const char *STATE_NAME[] = {"WARMUP", "SAFE", "WATCH", "DANGER", "OFFLINE", "SENSOR_ERR"};

enum KnobState : uint8_t { KNOB_ON = 0, KNOB_MOVING, KNOB_OFF };
static const char *KNOB_NAME[] = {"ON", "MOVING", "OFF"};

// ---------------------------------------------------------------- feature ring (per burner)
#define N_AXES 6        // pan_t, slope, pan_minus_room, flame, idle_min, mq2_ratio
#define WINDOW 90       // seconds (must equal MODEL_WINDOW / Edge Impulse window)
#define SLOPE_LAG 30

struct FeatureRing {
  float    row[WINDOW][N_AXES];
  float    pan[WINDOW];           // pan_t per row (for the 30 s slope)
  uint16_t head = 0;              // next write position
  uint32_t total = 0;             // rows pushed since reset
  void reset() { head = 0; total = 0; }
  bool full() const { return total >= WINDOW; }
  // row k counted from the oldest row in the window (0..WINDOW-1)
  const float *at(uint16_t k) const { return row[(head + k) % WINDOW]; }
};

// ---------------------------------------------------------------- per-node table
struct NodeInfo {
  bool       seen = false;
  bool       online = false;
  uint8_t    mac[6] = {0};
  ReadingMsg last = {};
  uint32_t   lastRxMs = 0;
  uint32_t   lastSeq = 0;
  uint32_t   rxCount = 0, lostCount = 0, dupCount = 0, retrySum = 0;
  uint8_t    cmd = CMD_NONE;      // command to piggy-back on the next ACKs
  uint8_t    cmdRepeat = 0;
  // decision side (inference task only)
  FeatureRing ring;
  BurnerState state = ST_WARMUP;
  float       prob[3] = {0, 0, 0};   // SAFE, WATCH, DANGER
  uint8_t     dangerStreak = 0;
  uint8_t     calmStreak = 0;   // consecutive non-DANGER inferences (abort the countdown only after ABORT_CONSEC)
  float       panForAi = 0;
  uint32_t    latencyMs = 0;         // packet received -> decision made
  bool        lastFlame = false;
};

// ---------------------------------------------------------------- gateway sensor sample
struct GwSample {
  uint32_t ms;
  float    room_t, hum;
  bool     pirNow;
  float    idleMin;        // real minutes since last motion
  int      mq2Raw;
  float    mq2Ratio;
  bool     mq2Ready;
};

// ---------------------------------------------------------------- queues payloads
struct RxItem { uint8_t mac[6]; ReadingMsg msg; uint32_t rxMs; };

enum SafetyCmdType : uint8_t { SC_START_COUNTDOWN = 1, SC_ABORT_COUNTDOWN, SC_RESET_KNOB };
struct SafetyCmd { SafetyCmdType type; uint8_t node; };

// one cloud record per second (fixed size, so it can be buffered offline)
struct NodeSnap {
  uint8_t  online, state, flame, status;
  float    pan_t, panAi, p[3];
  uint32_t rx, lost, latMs;
};
struct Snapshot {
  uint32_t epoch;            // 0 if NTP time not known yet
  uint32_t upS;
  float    room_t, hum, idleMin, mq2Ratio;
  int16_t  mq2Raw;
  uint8_t  pir, knob, demo, gasLeak;
  float    demoK;
  NodeSnap n[MAX_NODES];
};

// key = alert type + burner id (e.g. "watch2"), so each burner is rate-limited separately.
// text is UTF-8: one Thai character = 3 bytes, so the longest message is ~300 bytes.
struct Alert { char key[16]; bool critical; char text[400]; char en[96]; };   // text = Thai (LINE), en = Serial

// ---------------------------------------------------------------- globals
extern NodeInfo       gNodes[MAX_NODES + 1];      // index = node id (0 unused)
extern GwSample       gSample;
extern SemaphoreHandle_t gMtx;                     // protects gNodes + gSample + settings
extern QueueHandle_t  qRx, qSample, qSafety, qCloud, qAlert;
extern SemaphoreHandle_t semButton;
extern volatile uint32_t gLastMotionMs;
extern volatile uint32_t gPirEdges;
extern volatile uint32_t gButtonMs;
extern volatile KnobState gKnob;
extern volatile bool  gCountdown;
extern volatile int   gCountdownLeft;
extern volatile bool  gDemo;
extern volatile float gDemoK;
extern volatile bool  gCsvLog;
extern volatile bool  gGasLeak;
extern volatile uint32_t gBacklogCount;
extern uint8_t        gWifiChannel;
