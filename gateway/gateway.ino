// =====================================================================
//  Smart Stove Guard – GATEWAY firmware
//  Board : ESP32-S3 N16R8 (Tools: ESP32S3 Dev Module, Flash 16MB, PSRAM "OPI PSRAM",
//          Partition "16M Flash (3MB APP/9.9MB FATFS)")
//  Core  : Arduino-ESP32 3.x
//
//  Receives burner readings from sensor nodes (ESP-NOW), reads its own PIR /
//  MQ-2 / DHT22, runs the AI model on-device, turns the stove knob off with the
//  servo when needed, sends everything to NETPIE and alerts on LINE.
//
//  Code layout (all logic lives in headers so the Arduino IDE does not have to
//  auto-generate prototypes):
//    config.h      pins, timings, options        gw_types.h  shared types/globals
//    sensors.h     PIR ISR, MQ-2, DHT22           actuators.h servo, button ISR, LEDs
//    link.h        ESP-NOW + ACK                  ai.h        features + model (E7)
//    cloud.h       Wi-Fi, MQTT/TLS, backlog, LINE, OTA
//    tasks.h       the FreeRTOS tasks (E1)        display.h   OLED status screen
//
//  Serial commands (115200): s=status l=CSV log on/off d=demo on/off r=replay node 1
//                            x=stop replay b=simulate button k=demo knob reset t=model self-test c=MQ-2 recalibrate z=buzzer test
// =====================================================================
#include "config.h"
#include "gw_types.h"

// ---------------------------------------------------------------- global definitions
NodeInfo          gNodes[MAX_NODES + 1];
GwSample          gSample = {};
SemaphoreHandle_t gMtx, semButton;
QueueHandle_t     qRx, qSample, qSafety, qCloud, qAlert;
volatile uint32_t gLastMotionMs = 0, gPirEdges = 0, gButtonMs = 0;
volatile KnobState gKnob = KNOB_ON;
volatile bool     gCountdown = false;
volatile int      gCountdownLeft = 0;
volatile bool     gDemo = false;
volatile float    gDemoK = DEMO_K_DEFAULT;
volatile bool     gCsvLog = false;
volatile bool     gGasLeak = false;
volatile uint32_t gBacklogCount = 0;
uint8_t           gWifiChannel = WIFI_FALLBACK_CH;

#include "tasks.h"
#include "app.h"

void setup() { appSetup(); }
void loop()  { appLoop(); }
