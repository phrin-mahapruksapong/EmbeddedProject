// =====================================================================
//  node/config.h  –  per-node settings.  Change NODE_ID for each board.
// =====================================================================
#pragma once

#define NODE_ID            1        // 1 = burner 1, 2 = burner 2 (must be unique)
#define SAMPLE_PERIOD_MS   1000     // one reading per second
#define ACK_TIMEOUT_MS     60       // wait this long for an ACK before retrying
#define MAX_RETRIES        3        // re-sends per reading (E4)
#define FAILS_BEFORE_HUNT  8        // consecutive lost readings -> search Wi-Fi channels again
#define START_CHANNEL      1        // first channel to try (set to your hotspot's channel to connect faster)

// Most IR flame modules pull DO LOW when they see a flame. Check yours:
// cover the sensor -> read the Serial log -> point a TV remote at it.
#define FLAME_ACTIVE_LOW   1
// A flame flickers, so the DO pin blinks. The node checks it every ~5 ms and reports flame = 1
// if it saw the flame at least FLAME_MIN_HITS times in the last second, then keeps reporting 1
// for FLAME_HOLD_MS after the last such second (so one dark moment does not drop it to 0).
#define FLAME_MIN_HITS     3
#define FLAME_HOLD_MS      2000

// ---------------- pins (picked automatically from the board you compile for) -------------
#if CONFIG_IDF_TARGET_ESP32C3          // ESP32-C3 Super Mini
  #define PIN_SDA    6
  #define PIN_SCL    7
  #define PIN_FLAME  4
#elif CONFIG_IDF_TARGET_ESP32S3        // spare ESP32-S3 used as a node
  #define PIN_SDA    8
  #define PIN_SCL    9
  #define PIN_FLAME  4
#else                                  // classic ESP32 DevKit V1
  #define PIN_SDA    21
  #define PIN_SCL    22
  #define PIN_FLAME  27
#endif
