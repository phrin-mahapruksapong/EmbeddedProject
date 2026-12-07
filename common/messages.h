// =====================================================================
//  messages.h  –  ESP-NOW packet formats shared by node and gateway
//
//  Arduino only compiles files inside the sketch folder, so an identical
//  copy of this file lives in node/ and gateway/.  Edit THIS file, then run
//  tools/sync_common.sh (or copy it by hand) so both firmwares agree.
// =====================================================================
#pragma once
#include <stdint.h>

#define PROTO_VERSION 1

enum MsgType : uint8_t {
  MSG_READING = 1,    // node -> gateway, once per second
  MSG_ACK     = 2,    // gateway -> node, for every valid reading
};

// Command piggy-backed on the ACK (gateway -> node)
enum NodeCmd : uint8_t {
  CMD_NONE         = 0,
  CMD_REPLAY_START = 1,   // node starts sending recorded replay data as pan_t
  CMD_REPLAY_STOP  = 2,   // back to the real sensor
};

// Node status bits
#define ST_MLX_ERROR   0x01   // MLX90614 missing or read failed
#define ST_REPLAY      0x02   // pan_t comes from the replay table, not the sensor
#define ST_FLAME_RAW   0x04   // raw DO pin level (debug)

typedef struct __attribute__((packed)) {
  uint8_t  type;        // MSG_READING
  uint8_t  version;     // PROTO_VERSION
  uint8_t  node_id;     // 1, 2, ...  – every packet carries it (scalability)
  uint8_t  status;      // ST_* bits
  uint32_t seq;         // +1 per new reading (retries reuse the same seq)
  uint32_t node_ms;     // node millis() at sampling time
  float    pan_t;       // pan / object temperature, deg C
  float    die_t;       // MLX90614 sensor body temperature, deg C
  uint8_t  flame;       // 1 = flame detected
  uint8_t  retries;     // how many re-sends the PREVIOUS reading needed (link quality)
} ReadingMsg;           // 22 bytes

typedef struct __attribute__((packed)) {
  uint8_t  type;        // MSG_ACK
  uint8_t  version;
  uint8_t  node_id;
  uint8_t  cmd;         // NodeCmd
  uint32_t seq;         // seq being acknowledged
} AckMsg;               // 8 bytes

static_assert(sizeof(ReadingMsg) <= 250, "ESP-NOW payload limit");
