// =====================================================================
//  link.h – ESP-NOW receive, ACK and per-node statistics (M3, E4, scalability)
// =====================================================================
#pragma once
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include "gw_types.h"

// Core 3.x callback. Runs in the Wi-Fi task: copy and queue, never block.
void onEspNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != sizeof(ReadingMsg) || data[0] != MSG_READING) return;
  RxItem it;
  memcpy(it.mac, info->src_addr, 6);
  memcpy(&it.msg, data, sizeof(ReadingMsg));
  it.rxMs = millis();
  xQueueSend(qRx, &it, 0);
}

inline bool linkBegin() {
  if (esp_now_init() != ESP_OK) {
    Serial.println("[link] ESP-NOW init FAILED");
    return false;
  }
  esp_now_register_recv_cb(onEspNowRecv);
  Serial.printf("[link] ESP-NOW ready, gateway MAC %s\n", WiFi.macAddress().c_str());
  return true;
}

inline void ensurePeer(const uint8_t *mac) {
  if (esp_now_is_peer_exist(mac)) return;
  esp_now_peer_info_t p = {};
  memcpy(p.peer_addr, mac, 6);
  p.channel = 0;                 // current channel (the hotspot's)
  p.ifidx = WIFI_IF_STA;
  p.encrypt = false;
  esp_now_add_peer(&p);
}

// Called by RxTask for every packet. Returns true if it is a NEW reading.
inline bool handlePacket(const RxItem &it) {
  const ReadingMsg &m = it.msg;
  if (m.version != PROTO_VERSION || m.node_id < 1 || m.node_id > MAX_NODES) return false;

  ensurePeer(it.mac);
  bool isNew = false;
  uint8_t cmd = CMD_NONE;

  xSemaphoreTake(gMtx, portMAX_DELAY);
  NodeInfo &n = gNodes[m.node_id];
  if (!n.seen) {
    n.seen = true;
    Serial.printf("[link] new node %u  %02X:%02X:%02X:%02X:%02X:%02X\n", m.node_id,
                  it.mac[0], it.mac[1], it.mac[2], it.mac[3], it.mac[4], it.mac[5]);
  }
  memcpy(n.mac, it.mac, 6);
  if (m.seq == n.lastSeq && n.rxCount > 0) {
    n.dupCount++;                               // our ACK was lost, node re-sent: ACK again, don't count twice
  } else {
    if (n.rxCount > 0 && m.seq > n.lastSeq + 1) n.lostCount += m.seq - n.lastSeq - 1;
    // seq went backwards = node rebooted -> start counting again
    n.lastSeq = m.seq;
    n.rxCount++;
    n.retrySum += m.retries;
    n.last = m;
    n.lastRxMs = it.rxMs;
    isNew = true;
  }
  if (n.cmdRepeat > 0) { cmd = n.cmd; n.cmdRepeat--; }
  xSemaphoreGive(gMtx);

  AckMsg a = {MSG_ACK, PROTO_VERSION, m.node_id, cmd, m.seq};
  esp_now_send(it.mac, (const uint8_t *)&a, sizeof(a));
  return isNew;
}

// Queue a command for a node (sent inside the next few ACKs)
inline void sendNodeCmd(uint8_t node, uint8_t cmd) {
  if (node < 1 || node > MAX_NODES) return;
  xSemaphoreTake(gMtx, portMAX_DELAY);
  gNodes[node].cmd = cmd;
  gNodes[node].cmdRepeat = 3;
  xSemaphoreGive(gMtx);
}
