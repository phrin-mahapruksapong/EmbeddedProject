// =====================================================================
//  Copy this file to secrets.h and fill it in.
//  secrets.h is in .gitignore – NEVER commit real passwords or tokens.
// =====================================================================
#pragma once

#define WIFI_SSID          "your-hotspot-name"     // 2.4 GHz only
#define WIFI_PASSWORD      "your-hotspot-password"

// NETPIE2020 > your project > Devices > stove-gateway
#define NETPIE_CLIENT_ID   "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx"
#define NETPIE_TOKEN       "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"   // MQTT username
#define NETPIE_SECRET      "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"   // MQTT password

// LINE Developers Console > your channel > Messaging API (long-lived token)
#define LINE_CHANNEL_TOKEN "xxxxxxxx"
#define LINE_TO            "Uxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"  // your user ID (Basic settings) or a group ID

#define OTA_PASSWORD       "change-me"

// Root CA certificates in PEM format (E5: verify the servers).
// How to get them: see docs/SECURITY.md.  Leave empty ("") to connect WITHOUT
// verification while developing – the gateway prints a warning in that case.
#define NETPIE_ROOT_CA     ""
#define LINE_ROOT_CA       ""
