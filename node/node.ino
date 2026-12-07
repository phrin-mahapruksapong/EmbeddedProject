// =====================================================================
//  Smart Stove Guard – SENSOR NODE firmware
//  Board : ESP32-C3 Super Mini (also builds for ESP32-S3 / ESP32)
//  Core  : Arduino-ESP32 3.x
//
//  Every second: read MLX90614 (pan temperature) + flame sensor, send a
//  ReadingMsg to the gateway over ESP-NOW, wait for an ACK, retry up to
//  MAX_RETRIES times (E4).  The node finds the gateway by itself:
//    * it broadcasts until the first ACK arrives, then learns the gateway MAC
//    * it hops Wi-Fi channels 1..13 until the gateway answers, because the
//      gateway's radio is locked to the hotspot channel
//  Replay mode (demo): the gateway can tell the node (inside the ACK) to send a
//  recorded pan-temperature curve from replay_data.h instead of the sensor.
//
//  Serial commands (115200):  r = toggle replay locally,  s = print stats
// =====================================================================
#include "node_app.h"

void setup() { nodeSetup(); }
void loop()  { nodeLoop(); }
