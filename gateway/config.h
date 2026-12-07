// =====================================================================
//  gateway/config.h  –  pins, timings and behaviour of the gateway
//  Board: ESP32-S3 N16R8 (DevKitC-1 compatible)
// =====================================================================
#pragma once

#define FW_VERSION "1.3.6"

// ---------------- pins (ESP32-S3) ----------------
#define PIN_PIR        4     // HC-SR501 OUT (5 V supply, 3.3 V output)
#define PIN_DHT        5     // DHT22 DATA
#define PIN_MQ2        1     // ADC1 – via divider from MQ-2 AO (10k+10k, 10k+20k, or 20k pot set to the middle). NEVER connect AO directly
#define PIN_SERVO      7     // servo signal (orange) - main gas valve (shuts both burners)
#define PIN_BUTTON     15    // override button to GND (INPUT_PULLUP)
#define PIN_BUZZER     16    // active buzzer + (TMB09A05). - to GND. (was: red LED)
#define BUZZER_ACTIVE_HIGH 1 // 1 = HIGH turns the buzzer on (direct or NPN transistor drive)
#define PIN_I2C_SDA    8     // display SDA (OLED or LCD I2C backpack)
#define PIN_I2C_SCL    9     // display SCL
// Display: 0 = none, 1 = OLED SSD1306 128x64, 2 = LCD 1602 with I2C backpack (PCF8574)
#define DISPLAY_TYPE   2
#define OLED_ADDR      0x3C  // most 0.96" OLED modules; some are 0x3D
#define LCD_ADDR       0     // 0 = auto-detect (tries 0x27 then 0x3F), or set 0x27 / 0x3F
#define PIN_RGB        48    // on-board WS2812 (some boards use 38)

// ---------------- system ----------------
#define MAX_NODES          4        // node IDs 1..MAX_NODES
#define NODE_TIMEOUT_MS    10000    // no packet for this long -> node OFFLINE
#define SAMPLE_PERIOD_MS   1000     // gateway sensing + inference period
#define DHT_PERIOD_MS      2000     // DHT22 cannot be read faster than every 2 s
#define WIFI_FALLBACK_CH   1        // ESP-NOW channel if Wi-Fi never connects (nodes search anyway)

// ---------------- MQ-2 ----------------
#define MQ2_WARMUP_S       60       // ignore MQ-2 for this long after boot
#define MQ2_SAMPLES        10       // analogRead average per second
#define GAS_LEAK_RATIO     1.6f     // mq2_ratio above this with NO flame anywhere -> gas leak alert
#define GAS_LEAK_HOLD_S    5        // ...for this many seconds in a row

// ---------------- decision ----------------
#define DANGER_CONSEC      3        // consecutive DANGER inferences before the countdown starts
// Serial Monitor shows Thai as broken characters (UTF-8 split across USB packets), so alerts are
// printed to Serial as a short English line; LINE still gets the full Thai text. 1 = print Thai too.
#define SERIAL_THAI        0
#define COLD_PAN_DELTA_C   15.0f    // flame off + pan less than this above room -> always SAFE
#define ABORT_CONSEC       5        // consecutive non-DANGER inferences before a running countdown is cancelled
#define COUNTDOWN_S        30       // seconds the user has to cancel before the knob is turned off
#define GAS_LEAK_CLOSES_VALVE 1     // 1 = a gas leak also starts the countdown and closes the main valve
// The servo turns the MAIN gas valve: DANGER on ANY burner (or a gas leak) closes gas to all burners.
#define IDLE_CAP_MIN       30.0f    // same cap as in training

// ---------------- demo mode (shown on dashboard as DEMO) ----------------
#define DEMO_K_DEFAULT     4.2f     // pan_for_ai = room + (pan - room) * k   (hair dryer -> stove range)
#define DEMO_IDLE_MULT     30.0f    // 1 s without motion counts as 30 s  (20 s -> 10 min)
#define DEMO_COUNTDOWN_S   10

// ---------------- servo ----------------
// The MG90S bought is a CONTINUOUS-rotation servo: write(90) = stop, it cannot hold an angle.
// Set to 0 when a normal 180-degree servo is fitted.
#define SERVO_CONTINUOUS   1
#define SERVO_STOP_US      1500     // continuous: pulse that stops the motor (trim if it creeps)
#define SERVO_SPEED_US     300      // continuous: offset from stop pulse while turning
#define SERVO_TURN_MS      400      // continuous: time to turn ~90 degrees (CALIBRATE)
#define SERVO_CLOSE_SIGN   (-1)     // continuous: -1 or +1 = direction that closes the knob
#define SERVO_ON_ANGLE     0        // 180-degree servo: knob "on" position
#define SERVO_OFF_ANGLE    90       // 180-degree servo: knob "off" position
#define SERVO_MOVE_MS      600      // 180-degree servo: time allowed to reach the angle (timeout)

// ---------------- cloud ----------------
#define MQTT_HOST          "mqtt.netpie.io"
// E5: the gateway verifies the NETPIE and LINE server certificates against gateway/ca_certs.h
// (or NETPIE_ROOT_CA / LINE_ROOT_CA in secrets.h). If verification itself fails 3 times in a row,
// 1 = fall back to TLS without verification so the demo keeps working (logged loudly), 0 = never.
#define TLS_FALLBACK_INSECURE 1
#define MQTT_PORT_TLS      8883     // check NETPIE2020 docs; 1883 is plain MQTT (no E5)
#define TOPIC_SHADOW       "@shadow/data/update"
#define TOPIC_BATCH        "@shadow/batch/update"   // backlog with original timestamps (verify in NETPIE docs)
#define TOPIC_CMD          "@msg/cmd"               // dashboard buttons publish here
#define BACKLOG_CAPACITY   3600     // snapshots kept while offline (1 h at 1/s, in PSRAM)
#define BACKLOG_PER_LOOP   20       // backlog snapshots sent per batch message
#define LINE_MIN_GAP_S     300      // same alert type + burner at most once per 5 min (quota!)
#define LINE_MIN_GAP_CRIT_S 60      // danger / shut-off / gas alerts: at most once per minute
#define LINE_MIN_GAP_DEMO_S 20
