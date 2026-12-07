// =====================================================================
//  display.h – status screen (DisplayTask, lowest priority). Pick the display in config.h:
//    DISPLAY_TYPE 1 = OLED SSD1306 128x64  (libraries: Adafruit SSD1306 + Adafruit GFX)
//    DISPLAY_TYPE 2 = LCD 1602 + I2C backpack PCF8574 (library: LiquidCrystal I2C)
//  Wiring for both: GND, VCC, SDA GPIO8, SCL GPIO9.
//    OLED VCC = 3V3.  LCD VCC = 3V3 first (dimmer backlight, turn the blue contrast pot);
//    LCD on 5V only with a level shifter on SDA/SCL (the backpack pulls them up to VCC).
//  If no display is found the task ends and everything else keeps working.
// =====================================================================
#pragma once
#include "gw_types.h"

#if DISPLAY_TYPE == 1
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

static Adafruit_SSD1306 oled(128, 64, &Wire, -1);

static const char *shortState(BurnerState s) {
  switch (s) {
    case ST_SAFE: return "SAFE";
    case ST_WATCH: return "WATCH";
    case ST_DANGER: return "DANGER";
    case ST_OFFLINE: return "OFFLINE";
    case ST_SENSOR_ERR: return "SENSOR!";
    default: return "WARMUP";
  }
}

void displayTask(void *) {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  if (!oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.printf("[oled] no display at 0x%02X (check SDA=%d SCL=%d VCC=3V3) - continuing without it\n",
                  OLED_ADDR, PIN_I2C_SDA, PIN_I2C_SCL);
    vTaskDelete(NULL);
  }
  Serial.println("[oled] display ready");
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextWrap(false);
  uint8_t frame = 0;

  for (;;) {
    frame++;
    // copy what we need, keep the mutex short
    BurnerState st[3] = {ST_WARMUP, ST_WARMUP, ST_WARMUP};
    float pan[3] = {0, 0, 0};
    uint8_t flame[3] = {0, 0, 0};
    bool seen[3] = {false, false, false};
    GwSample g;
    xSemaphoreTake(gMtx, portMAX_DELAY);
    for (int i = 1; i <= 2 && i <= MAX_NODES; i++) {
      seen[i] = gNodes[i].seen;
      st[i] = gNodes[i].state;
      pan[i] = gNodes[i].last.pan_t;
      flame[i] = gNodes[i].last.flame;
    }
    g = gSample;
    xSemaphoreGive(gMtx);

    oled.clearDisplay();
    oled.setTextSize(1);

    // line 1: title + connection status
    oled.setCursor(0, 0);
    oled.printf("StoveGuard %s %s", WiFi.status() == WL_CONNECTED ? "WiFi" : "----",
                gDemo ? "DEMO" : "");

    if (gCountdown && (frame % 2)) {
      // big countdown, blinking
      oled.setTextSize(2);
      oled.setCursor(0, 16);
      oled.printf("OFF IN %2d", gCountdownLeft);
      oled.setTextSize(1);
      oled.setCursor(0, 40);
      if (gCountdownNode) oled.printf("Burner %u DANGER", gCountdownNode);
      else                oled.print("GAS LEAK - valve");
      oled.setCursor(0, 52);
      oled.print("Press button=cancel");
    } else if (gGasLeak && (frame % 2)) {
      oled.setTextSize(2);
      oled.setCursor(0, 16);
      oled.print("GAS LEAK!");
      oled.setTextSize(1);
      oled.setCursor(0, 40);
      oled.printf("MQ-2 x%.2f", g.mq2Ratio);
      oled.setCursor(0, 52);
      oled.print("Open window,close gas");
    } else {
      for (int i = 1; i <= 2; i++) {
        oled.setCursor(0, 4 + i * 10);
        if (!seen[i]) oled.printf("B%d  no node", i);
        else if (st[i] == ST_OFFLINE || st[i] == ST_SENSOR_ERR) oled.printf("B%d %-7s", i, shortState(st[i]));
        else oled.printf("B%d %-7s %5.1fC %s", i, shortState(st[i]), pan[i], flame[i] ? "F" : "");
      }
      oled.setCursor(0, 38);
      oled.printf("Room %.1fC idle %.0fm", g.room_t, g.idleMin);
      oled.setCursor(0, 50);
      oled.printf("MQ2 x%.2f Gas %s", g.mq2Ratio, KNOB_NAME[gKnob]);
    }
    oled.display();
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

#elif DISPLAY_TYPE == 2
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

static LiquidCrystal_I2C *lcd = nullptr;

static bool i2cPresent(uint8_t a) {
  Wire.beginTransmission(a);
  return Wire.endTransmission() == 0;
}

// LCD-friendly state names (max 6 chars)
static const char *lcdState(BurnerState s) {
  switch (s) {
    case ST_SAFE: return "SAFE";
    case ST_WATCH: return "WATCH";
    case ST_DANGER: return "DANGER";
    case ST_OFFLINE: return "OFFLN";
    case ST_SENSOR_ERR: return "SENS!";
    default: return "WARMUP";
  }
}

// write one full row (padded to 16 chars, so no clear() and no flicker)
static void lcdRow(uint8_t row, const char *fmt, ...) {
  char buf[40];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  char line[17];
  snprintf(line, sizeof(line), "%-16.16s", buf);
  lcd->setCursor(0, row);
  lcd->print(line);
}

void displayTask(void *) {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  uint8_t addr = LCD_ADDR;
  if (addr == 0) addr = i2cPresent(0x27) ? 0x27 : (i2cPresent(0x3F) ? 0x3F : 0);
  if (addr == 0 || !i2cPresent(addr)) {
    Serial.printf("[lcd] no LCD at 0x27/0x3F (check SDA=%d SCL=%d VCC GND) - continuing without it\n",
                  PIN_I2C_SDA, PIN_I2C_SCL);
    vTaskDelete(NULL);
  }
  lcd = new LiquidCrystal_I2C(addr, 16, 2);
  lcd->init();
  lcd->backlight();
  Serial.printf("[lcd] display ready at 0x%02X (blank? turn the contrast pot on the back)\n", addr);
  lcdRow(0, "Smart StoveGuard");
  lcdRow(1, "fw %s", FW_VERSION);
  vTaskDelay(pdMS_TO_TICKS(1500));
  uint32_t frame = 0;

  for (;;) {
    frame++;
    BurnerState st[3] = {ST_WARMUP, ST_WARMUP, ST_WARMUP};
    float pan[3] = {0, 0, 0};
    uint8_t flame[3] = {0, 0, 0};
    bool seen[3] = {false, false, false};
    GwSample g;
    xSemaphoreTake(gMtx, portMAX_DELAY);
    for (int i = 1; i <= 2 && i <= MAX_NODES; i++) {
      seen[i] = gNodes[i].seen;
      st[i] = gNodes[i].state;
      pan[i] = gNodes[i].last.pan_t;
      flame[i] = gNodes[i].last.flame;
    }
    g = gSample;
    xSemaphoreGive(gMtx);

    if (gCountdown) {
      // countdown: first row blinks, second row always shows the seconds
      if (frame % 2) { if (gCountdownNode) lcdRow(0, "!B%u DANGER GAS", gCountdownNode); else lcdRow(0, "!GAS LEAK  VALVE"); }
      else           lcdRow(0, "");
      lcdRow(1, "OFF %02ds btn=stop", gCountdownLeft);
    } else if (gGasLeak) {
      if (frame % 2) lcdRow(0, "** GAS LEAK! **");
      else           lcdRow(0, "");
      lcdRow(1, "MQ2 x%.2f", g.mq2Ratio);
    } else if ((frame / 6) % 2 == 0) {
      // page 1 (3 s): both burners
      for (int i = 1; i <= 2; i++) {
        if (!seen[i]) lcdRow(i - 1, "B%d no node", i);
        else if (st[i] == ST_OFFLINE || st[i] == ST_SENSOR_ERR || isnan(pan[i]))
          lcdRow(i - 1, "B%d %-6s", i, lcdState(st[i]));
        else lcdRow(i - 1, "B%d %-6s%4.0fC%s", i, lcdState(st[i]), pan[i], flame[i] ? " F" : "");
      }
    } else {
      // page 2 (3 s): kitchen + system
      lcdRow(0, "R%4.1fC idle%3.0fm", g.room_t, g.idleMin);
      lcdRow(1, "MQ%.2f G%-3.3s %s", g.mq2Ratio, KNOB_NAME[gKnob],
             WiFi.status() == WL_CONNECTED ? (gDemo ? "DEMO" : "WiFi") : "----");
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}
#else
void displayTask(void *) { vTaskDelete(NULL); }
#endif
