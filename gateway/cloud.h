// =====================================================================
//  cloud.h – Wi-Fi, NETPIE2020 over MQTT/TLS (M5, E5), offline backlog (E4),
//            LINE Messaging API alerts (M6), OTA (E6)
//  Everything here runs in CloudTask (lowest priority): it may block on the
//  network without delaying sensing, AI or the servo.
// =====================================================================
#pragma once
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <PubSubClient.h>
#include <ArduinoOTA.h>
#include "ca_certs.h"
#include <esp_wifi.h>
#include <time.h>
#include "gw_types.h"
#include "link.h"
#include "sensors.h"
#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #warning "gateway/secrets.h not found - using secrets.example.h placeholders (no Wi-Fi/cloud)"
  #include "secrets.example.h"
#endif

static WiFiClientSecure mqttNet;
static PubSubClient     mqtt(mqttNet);
static Snapshot        *backlog = nullptr;     // ring buffer, PSRAM if available
static uint32_t         backlogCap = 0, backlogHead = 0;   // gBacklogCount = items stored
static bool             otaStarted = false;
static char             jsonBuf[1400];
static bool             gWifiEverUp = false;

// ---------------------------------------------------------------- Wi-Fi
inline void wifiBegin() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);          // we reconnect ourselves on the known channel
  WiFi.setSleep(false);                  // ESP-NOW + Wi-Fi need the radio awake
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(200);
  if (WiFi.status() == WL_CONNECTED) {
    gWifiChannel = WiFi.channel();
    gWifiEverUp = true;
    Serial.printf("[wifi] connected %s ch=%u ip=%s\n", WIFI_SSID, gWifiChannel, WiFi.localIP().toString().c_str());
    configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com");   // Asia/Bangkok
  } else {
    gWifiChannel = WIFI_FALLBACK_CH;
    esp_wifi_set_channel(gWifiChannel, WIFI_SECOND_CHAN_NONE);
    Serial.printf("[wifi] NOT connected - running local-only on channel %u\n", gWifiChannel);
  }
}

// Reconnect only on the channel we already use, so ESP-NOW nodes are not lost
// (a full scan hops channels for ~2 s; nodes recover by themselves via their channel search)
inline void wifiMaintain() {
  static uint32_t lastTry = 0, backoff = 2000;
  static uint8_t pinnedTries = 0;
  static bool wasUp = false;
  if (WiFi.status() == WL_CONNECTED) {
    if (!wasUp) {
      wasUp = true;
      if (WiFi.channel() != gWifiChannel) Serial.printf("[wifi] channel changed %u -> %u\n", gWifiChannel, (unsigned)WiFi.channel());
      gWifiChannel = WiFi.channel();
      gWifiEverUp = true;
      Serial.printf("[wifi] connected, ch=%u\n", gWifiChannel);
      configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com");
    }
    backoff = 2000; pinnedTries = 0;
    return;
  }
  wasUp = false;
  if (millis() - lastTry < backoff) return;
  lastTry = millis();
  WiFi.disconnect();
  if (gWifiEverUp && pinnedTries < 5) {          // hotspot usually comes back on the same channel
    pinnedTries++;
    Serial.printf("[wifi] reconnecting on ch %u (try %u)\n", gWifiChannel, pinnedTries);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD, gWifiChannel);
  } else {                                       // never connected, or channel may have changed
    pinnedTries = 0;
    Serial.println("[wifi] reconnecting with full scan");
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
  backoff = min<uint32_t>(backoff * 2, 30000);
}

inline uint32_t epochNow() {
  time_t t = time(nullptr);
  return t > 1700000000 ? (uint32_t)t : 0;
}

// ---------------------------------------------------------------- commands from dashboard
// Payload text on @msg/cmd:
//   demo:1 | demo:0 | k:4.2 | replay:1 (node 1 starts replay) | stop:1 | reset_knob | mq2cal | log:1
void onMqttMessage(char *topic, byte *payload, unsigned int len) {
  char cmd[64];
  len = min<unsigned int>(len, sizeof(cmd) - 1);
  memcpy(cmd, payload, len);
  cmd[len] = 0;
  Serial.printf("[cmd] %s <- %s\n", cmd, topic);
  if (!strcmp(cmd, "demo:1")) gDemo = true;
  else if (!strcmp(cmd, "demo:0")) gDemo = false;
  else if (!strncmp(cmd, "k:", 2)) { float k = atof(cmd + 2); if (k >= 1 && k <= 10) gDemoK = k; }
  else if (!strncmp(cmd, "replay:", 7)) sendNodeCmd(atoi(cmd + 7), CMD_REPLAY_START);
  else if (!strncmp(cmd, "stop:", 5)) sendNodeCmd(atoi(cmd + 5), CMD_REPLAY_STOP);
  else if (!strcmp(cmd, "reset_knob")) { SafetyCmd c = {SC_RESET_KNOB, 0}; xQueueSend(qSafety, &c, 0); }
  else if (!strcmp(cmd, "mq2cal")) mq2StartCalibration();
  else if (!strncmp(cmd, "log:", 4)) gCsvLog = cmd[4] == '1';
}

// ---------------------------------------------------------------- MQTT
// TLS server verification (E5). gTlsVerify drops to false only after repeated certificate failures
// when TLS_FALLBACK_INSECURE is 1; every log line says which mode is in use.
static bool gTlsVerify = true;
#define MBEDTLS_CERT_VERIFY_FAILED (-0x2700)   // MBEDTLS_ERR_X509_CERT_VERIFY_FAILED

inline const char *netpieCA() { return strlen(NETPIE_ROOT_CA) ? NETPIE_ROOT_CA : CA_BUNDLE; }
inline const char *lineCA()   { return strlen(LINE_ROOT_CA) ? LINE_ROOT_CA : CA_BUNDLE; }

inline void mqttBegin() {
  mqttNet.setCACert(netpieCA());
  Serial.printf("[mqtt] TLS with server certificate verification (%s)\n",
                strlen(NETPIE_ROOT_CA) ? "NETPIE_ROOT_CA" : "ca_certs.h bundle");
  mqtt.setServer(MQTT_HOST, MQTT_PORT_TLS);
  mqtt.setBufferSize(sizeof(jsonBuf) + 64);
  mqtt.setKeepAlive(30);
  mqtt.setSocketTimeout(5);
  mqtt.setCallback(onMqttMessage);
}

inline bool mqttMaintain() {
  static uint32_t lastTry = 0;
  if (mqtt.connected()) { mqtt.loop(); return true; }
  if (WiFi.status() != WL_CONNECTED || millis() - lastTry < 5000) return false;
  lastTry = millis();
  Serial.print("[mqtt] connecting to NETPIE ... ");
  if (mqtt.connect(NETPIE_CLIENT_ID, NETPIE_TOKEN, NETPIE_SECRET)) {
    Serial.println(gTlsVerify ? "OK (TLS, certificate verified)" : "OK (TLS, NOT verified)");
    mqtt.subscribe(TOPIC_CMD);
    return true;
  }
  Serial.printf("failed, state=%d\n", mqtt.state());
  // was it the certificate check?
  static uint8_t certFails = 0;
  char err[100];
  int e = mqttNet.lastError(err, sizeof(err));
  if (gTlsVerify && e == MBEDTLS_CERT_VERIFY_FAILED) {
    certFails++;
    Serial.printf("[mqtt] server certificate NOT trusted (%d/3): %s - run tools/check_tls_ca.py on a PC\n", certFails, err);
#if TLS_FALLBACK_INSECURE
    if (certFails >= 3) {
      gTlsVerify = false;
      mqttNet.setInsecure();
      Serial.println("[mqtt] WARNING: falling back to TLS WITHOUT verification (TLS_FALLBACK_INSECURE 1)");
    }
#endif
  } else if (e) {
    Serial.printf("[mqtt] TLS/connect error %d: %s\n", e, err);
  }
  return false;
}

// ---------------------------------------------------------------- JSON
// Flat keys so NETPIE shadow, feed and dashboard can use them directly:
//   gateway fields + n1_*, n2_* ... per node
// Worst case: header 183 chars + 235 per node (4 nodes = 1124).
#define JSON_NODE_MAX 240
// NaN/inf would print as "nan" = invalid JSON, and NETPIE would reject the whole message
// (e.g. pan_t is NaN while the MLX90614 is unplugged). Send 0 instead; the state says SENSOR_ERR.
static inline float fin(float v) { return isfinite(v) ? v : 0.0f; }

inline size_t buildData(const Snapshot &s, char *out, size_t cap) {
  int w = snprintf(out, cap,
    "{\"up_s\":%lu,\"room_t\":%.1f,\"hum\":%.0f,\"pir\":%u,\"idle_min\":%.2f,\"mq2\":%d,\"mq2_ratio\":%.3f,"
    "\"gas_leak\":%u,\"knob\":\"%s\",\"demo\":%u,\"demo_k\":%.1f,\"buf\":%lu,\"fw\":\"%s\"",
    (unsigned long)s.upS, fin(s.room_t), fin(s.hum), s.pir, fin(s.idleMin), s.mq2Raw, fin(s.mq2Ratio),
    s.gasLeak, KNOB_NAME[s.knob], s.demo, fin(s.demoK), (unsigned long)gBacklogCount, FW_VERSION);
  for (int i = 1; i <= MAX_NODES && w < (int)cap - JSON_NODE_MAX; i++) {
    const NodeSnap &n = s.n[i - 1];
    if (!n.rx) continue;                       // never seen -> skip
    float pdr = (n.rx + n.lost) ? 100.0f * n.rx / (n.rx + n.lost) : 0;
    w += snprintf(out + w, cap - w,
      ",\"n%d_online\":%u,\"n%d_state\":\"%s\",\"n%d_pan_t\":%.1f,\"n%d_pan_ai\":%.1f,\"n%d_flame\":%u,"
      "\"n%d_p_safe\":%.2f,\"n%d_p_watch\":%.2f,\"n%d_p_danger\":%.2f,\"n%d_rx\":%lu,\"n%d_lost\":%lu,"
      "\"n%d_pdr\":%.1f,\"n%d_lat_ms\":%lu,\"n%d_replay\":%u",
      i, n.online, i, STATE_NAME[n.state], i, fin(n.pan_t), i, fin(n.panAi), i, n.flame,
      i, fin(n.p[0]), i, fin(n.p[1]), i, fin(n.p[2]), i, (unsigned long)n.rx, i, (unsigned long)n.lost,
      i, pdr, i, (unsigned long)n.latMs, i, (n.status & ST_REPLAY) ? 1 : 0);
  }
  if (w > (int)cap - 2) w = cap - 2;           // never index past the buffer, even if truncated
  w += snprintf(out + w, cap - w, "}");
  return w;
}

inline bool publishLive(const Snapshot &s) {
  int w = snprintf(jsonBuf, sizeof(jsonBuf), "{\"data\":");
  w += buildData(s, jsonBuf + w, sizeof(jsonBuf) - w - 2);
  w += snprintf(jsonBuf + w, sizeof(jsonBuf) - w, "}");
  return mqtt.publish(TOPIC_SHADOW, jsonBuf);
}

// ---------------------------------------------------------------- backlog (store-and-forward)
inline void backlogBegin() {
  backlogCap = BACKLOG_CAPACITY;
  backlog = psramFound() ? (Snapshot *)ps_malloc(backlogCap * sizeof(Snapshot)) : nullptr;
  if (!backlog) { backlogCap = 120; backlog = (Snapshot *)malloc(backlogCap * sizeof(Snapshot)); }
  Serial.printf("[cloud] backlog %lu snapshots (%s)\n", (unsigned long)backlogCap, psramFound() ? "PSRAM" : "RAM");
}

inline void backlogPush(const Snapshot &s) {
  uint32_t idx = (backlogHead + gBacklogCount) % backlogCap;
  backlog[idx] = s;
  if (gBacklogCount < backlogCap) gBacklogCount++;
  else backlogHead = (backlogHead + 1) % backlogCap;     // full: drop the oldest
}

// Send up to BACKLOG_PER_LOOP old snapshots with their original timestamps
inline void backlogFlush() {
  if (!gBacklogCount || !mqtt.connected()) return;
  uint32_t n = min<uint32_t>((uint32_t)gBacklogCount, (uint32_t)BACKLOG_PER_LOOP);
  static char big[BACKLOG_PER_LOOP * 1100 + 64];
  int w = snprintf(big, sizeof(big), "{\"batch\":[");
  for (uint32_t k = 0; k < n; k++) {
    // one item is at most ~1160 chars (4 nodes); stop early instead of overflowing `big`
    if (sizeof(big) - w < 183 + MAX_NODES * JSON_NODE_MAX + 64) { n = k; break; }
    const Snapshot &s = backlog[(backlogHead + k) % backlogCap];
    w += snprintf(big + w, sizeof(big) - w, "%s{\"data\":", k ? "," : "");
    w += buildData(s, big + w, sizeof(big) - w);
    w += snprintf(big + w, sizeof(big) - w, ",\"ts\":%llu}", (unsigned long long)s.epoch * 1000ULL);
  }
  w += snprintf(big + w, sizeof(big) - w, "]}");
  mqtt.setBufferSize(w + 64);
  bool ok = mqtt.publish(TOPIC_BATCH, (const uint8_t *)big, w, false);
  mqtt.setBufferSize(sizeof(jsonBuf) + 64);
  if (ok) {
    backlogHead = (backlogHead + n) % backlogCap;
    gBacklogCount -= n;
    Serial.printf("[cloud] backlog flushed %lu, %lu left\n", (unsigned long)n, (unsigned long)gBacklogCount);
  }
}

// ---------------------------------------------------------------- LINE (M6)
inline int linePush(const char *text) {
  WiFiClientSecure c;
  static bool lineVerify = true;
  if (lineVerify) c.setCACert(lineCA()); else c.setInsecure();
  HTTPClient http;
  if (!http.begin(c, "https://api.line.me/v2/bot/message/push")) return -1;
  // (the certificate is checked during POST; see the fallback after it)
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", String("Bearer ") + LINE_CHANNEL_TOKEN);
  char body[sizeof(Alert::text) + 160];
  snprintf(body, sizeof(body), "{\"to\":\"%s\",\"messages\":[{\"type\":\"text\",\"text\":\"%s\"}]}", LINE_TO, text);
  int code = http.POST((uint8_t *)body, strlen(body));
  if (code < 0 && lineVerify) {
    char err[100];
    if (c.lastError(err, sizeof(err)) == MBEDTLS_CERT_VERIFY_FAILED) {
      Serial.printf("[line] server certificate NOT trusted: %s\n", err);
#if TLS_FALLBACK_INSECURE
      lineVerify = false;
      Serial.println("[line] WARNING: next messages use TLS WITHOUT verification (TLS_FALLBACK_INSECURE 1)");
#endif
    }
  }
  if (code != 200) Serial.printf("[line] HTTP %d %s\n", code, http.getString().c_str());
  http.end();
  return code;   // 200 ok, 401 bad token, 400 bad user id/json, 429 monthly quota used up
}

// Rate limit per alert key = type + burner (quota!), so burner 2 is never silenced by burner 1.
// Critical alerts (danger, shut-off, gas) use a short gap so a repeat danger is not lost.
// While Wi-Fi is down alerts wait in qAlert; an alert repeated inside its gap is dropped.
#define ALERT_SLOTS 24
inline void processAlerts() {
  static struct { char key[16]; uint32_t ms; } sent[ALERT_SLOTS];
  Alert a;
  while (WiFi.status() == WL_CONNECTED && xQueuePeek(qAlert, &a, 0) == pdTRUE) {
    uint32_t gap = (gDemo ? LINE_MIN_GAP_DEMO_S : a.critical ? LINE_MIN_GAP_CRIT_S : LINE_MIN_GAP_S) * 1000UL;
    int slot = -1, freeSlot = 0;
    for (int i = 0; i < ALERT_SLOTS; i++) {
      if (!strcmp(sent[i].key, a.key)) slot = i;
      if (sent[i].ms < sent[freeSlot].ms) freeSlot = i;
    }
    xQueueReceive(qAlert, &a, 0);
    if (slot >= 0 && sent[slot].ms && millis() - sent[slot].ms < gap) {
      Serial.printf("[line] suppressed (rate limit, max 1 per type per burner): %s\n", a.en);
      continue;
    }
    if (slot < 0) { slot = freeSlot; strlcpy(sent[slot].key, a.key, sizeof(sent[slot].key)); }
    sent[slot].ms = millis();
    int code = linePush(a.text);
    Serial.printf("[line] %d %s -> %s\n", code, code == 200 ? "sent" : "FAILED", a.en);
  }
}

// ---------------------------------------------------------------- OTA (E6)
inline void otaMaintain() {
  if (otaStarted || WiFi.status() != WL_CONNECTED) return;
  ArduinoOTA.setHostname("stove-gateway");
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([]() { Serial.println("[ota] update starting"); });
  ArduinoOTA.onEnd([]() { Serial.println("[ota] done, rebooting"); });
  ArduinoOTA.onError([](ota_error_t e) { Serial.printf("[ota] error %u\n", e); });
  ArduinoOTA.begin();
  otaStarted = true;
  Serial.println("[ota] ready: Arduino IDE > Tools > Port > stove-gateway");
}

inline void otaHandle() { if (otaStarted) ArduinoOTA.handle(); }
