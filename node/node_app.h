// Node application code. Kept in a header so the Arduino IDE does not try to
// auto-generate prototypes for it (that step breaks on some C++ syntax).
#pragma once
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Wire.h>
#include <Adafruit_MLX90614.h>
#include "config.h"
#include "messages.h"
#include "replay_data.h"

static const uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

Adafruit_MLX90614 mlx;
bool     mlxOk = false;

uint8_t  gatewayMac[6];
bool     gatewayKnown = false;
uint8_t  channel = START_CHANNEL;

volatile uint32_t lastAckSeq = 0;      // written in the ESP-NOW callback
volatile uint8_t  pendingCmd = CMD_NONE;
volatile bool     ackFromNewMac = false;
uint8_t           ackMac[6];

uint32_t seq = 0;
uint32_t statSent = 0, statDelivered = 0, statRetries = 0;
uint8_t  lastRetries = 0;
uint16_t consecutiveFails = 0;

bool     replayOn = false;
uint32_t replayIdx = 0;

// ---------------------------------------------------------------- ESP-NOW
// Core 3.x signature. (Core 2.x used: const uint8_t *mac, const uint8_t *data, int len)
void onEspNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != sizeof(AckMsg)) return;
  const AckMsg *a = (const AckMsg *)data;
  if (a->type != MSG_ACK || a->node_id != NODE_ID) return;
  lastAckSeq = a->seq;
  if (a->cmd != CMD_NONE) pendingCmd = a->cmd;
  if (!gatewayKnown) {
    memcpy(ackMac, info->src_addr, 6);
    ackFromNewMac = true;
  }
}

void addPeer(const uint8_t *mac) {
  if (esp_now_is_peer_exist(mac)) esp_now_del_peer(mac);
  esp_now_peer_info_t p = {};
  memcpy(p.peer_addr, mac, 6);
  p.channel = 0;            // 0 = use the current radio channel
  p.encrypt = false;
  esp_now_add_peer(&p);
}

void setChannel(uint8_t ch) {
  channel = ch;
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
}

// Send one reading and wait for its ACK; returns number of attempts used, 0 = failed
uint8_t sendWithRetry(const ReadingMsg &m) {
  const uint8_t *dest = gatewayKnown ? gatewayMac : BROADCAST;
  for (uint8_t attempt = 1; attempt <= MAX_RETRIES + 1; attempt++) {
    esp_now_send(dest, (const uint8_t *)&m, sizeof(m));
    uint32_t t0 = millis();
    while (millis() - t0 < ACK_TIMEOUT_MS) {
      if (lastAckSeq == m.seq) return attempt;
      delay(1);
    }
  }
  return 0;
}

// Gateway lost: try every channel once with the same reading
bool huntChannel(ReadingMsg &m) {
  Serial.println("[node] searching for gateway on channels 1-13 ...");
  gatewayKnown = false;
  for (uint8_t ch = 1; ch <= 13; ch++) {
    setChannel(ch);
    if (sendWithRetry(m)) {
      Serial.printf("[node] gateway found on channel %u\n", ch);
      return true;
    }
  }
  setChannel(START_CHANNEL);
  return false;
}

// ---------------------------------------------------------------- sensors
bool initMlx() {
  mlxOk = mlx.begin(MLX90614_I2CADDR, &Wire);
  Serial.printf("[node] MLX90614 %s\n", mlxOk ? "OK" : "NOT FOUND (check SDA/SCL/VIN)");
  return mlxOk;
}

bool readMlx(float &obj, float &die) {
  if (!mlxOk && !initMlx()) return false;
  obj = mlx.readObjectTempC();
  die = mlx.readAmbientTempC();
  // The library returns about -273 C when the I2C read fails
  if (isnan(obj) || obj < -40 || obj > 380 || isnan(die) || die < -40 || die > 125) {
    mlxOk = false;
    return false;
  }
  return true;
}

bool readFlame() {
  int v = digitalRead(PIN_FLAME);
  return FLAME_ACTIVE_LOW ? (v == LOW) : (v == HIGH);
}

// polled every loop pass (~5 ms); see FLAME_MIN_HITS / FLAME_HOLD_MS in config.h
static uint16_t flameHits = 0;
static uint32_t flameSeenMs = 0;
static bool flameSeen = false;
inline void pollFlame() { if (readFlame() && flameHits < 60000) flameHits++; }
bool flameThisPeriod() {
  if (flameHits >= FLAME_MIN_HITS) { flameSeen = true; flameSeenMs = millis(); }
  flameHits = 0;
  if (flameSeen && millis() - flameSeenMs > FLAME_HOLD_MS) flameSeen = false;
  return flameSeen;
}

// ---------------------------------------------------------------- setup / loop
void nodeSetup() {
  Serial.begin(115200);
  delay(300);
  Serial.printf("\n[node] Smart Stove Guard node %d starting\n", NODE_ID);

  pinMode(PIN_FLAME, INPUT);
  Wire.begin(PIN_SDA, PIN_SCL);
  initMlx();

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
#if CONFIG_IDF_TARGET_ESP32C3
  WiFi.setTxPower(WIFI_POWER_8_5dBm);   // known fix for weak-antenna C3 Super Mini batches
#endif
  Serial.printf("[node] my MAC: %s\n", WiFi.macAddress().c_str());
  setChannel(START_CHANNEL);

  if (esp_now_init() != ESP_OK) {
    Serial.println("[node] ESP-NOW init failed, restarting");
    delay(1000);
    ESP.restart();
  }
  esp_now_register_recv_cb(onEspNowRecv);
  addPeer(BROADCAST);
}

void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'r') { replayOn = !replayOn; replayIdx = 0; Serial.printf("[node] replay %s\n", replayOn ? "ON" : "OFF"); }
    if (c == 's') Serial.printf("[node] sent=%lu delivered=%lu retries=%lu ch=%u gw=%s\n",
                                statSent, statDelivered, statRetries, channel, gatewayKnown ? "known" : "searching");
  }
}

void nodeLoop() {
  handleSerial();

  // learn the gateway MAC from the first ACK
  if (ackFromNewMac) {
    ackFromNewMac = false;
    memcpy(gatewayMac, ackMac, 6);
    addPeer(gatewayMac);
    gatewayKnown = true;
    Serial.printf("[node] gateway %02X:%02X:%02X:%02X:%02X:%02X on channel %u\n",
                  gatewayMac[0], gatewayMac[1], gatewayMac[2], gatewayMac[3], gatewayMac[4], gatewayMac[5], channel);
  }

  // commands from the gateway
  if (pendingCmd != CMD_NONE) {
    uint8_t c = pendingCmd; pendingCmd = CMD_NONE;
    if (c == CMD_REPLAY_START && !replayOn) { replayOn = true;  replayIdx = 0; Serial.println("[node] replay ON (from gateway)"); }
    if (c == CMD_REPLAY_STOP  &&  replayOn) { replayOn = false;               Serial.println("[node] replay OFF (from gateway)"); }
  }

  pollFlame();
  static uint32_t lastSample = 0;
  if (millis() - lastSample < SAMPLE_PERIOD_MS) { delay(5); return; }
  lastSample = millis();

  ReadingMsg m = {};
  m.type = MSG_READING;
  m.version = PROTO_VERSION;
  m.node_id = NODE_ID;
  m.seq = ++seq;
  m.node_ms = millis();
  m.retries = lastRetries;

  float obj = NAN, die = NAN;
  if (!readMlx(obj, die)) m.status |= ST_MLX_ERROR;
  m.pan_t = obj;
  m.die_t = die;
  m.flame = flameThisPeriod();
  if (digitalRead(PIN_FLAME)) m.status |= ST_FLAME_RAW;

  if (replayOn) {
    m.status |= ST_REPLAY;
    m.status &= ~ST_MLX_ERROR;
    m.pan_t = REPLAY_PAN[replayIdx];
    m.flame = 1;
    if (++replayIdx >= REPLAY_LEN) { replayOn = false; Serial.println("[node] replay finished"); }
  }

  statSent++;
  uint8_t attempts = sendWithRetry(m);
  if (attempts == 0 && ++consecutiveFails >= FAILS_BEFORE_HUNT) {
    consecutiveFails = 0;
    attempts = huntChannel(m) ? 1 : 0;
  }
  if (attempts) {
    statDelivered++;
    consecutiveFails = 0;
    lastRetries = attempts - 1;
    statRetries += attempts - 1;
  }

  Serial.printf("seq=%lu pan=%.1f die=%.1f flame=%d st=0x%02X %s (%lu/%lu delivered)\n",
                m.seq, m.pan_t, m.die_t, m.flame, m.status,
                attempts ? "ACK" : "LOST", statDelivered, statSent);
}
