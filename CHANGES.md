# Change log

## v1.3.6 – TLS server certificate verification, E5 (5 Dec 2026)
| File | Change |
|---|---|
| `gateway/ca_certs.h` | New: 11 public root CAs (Let's Encrypt ISRG X1/X2, DigiCert G2, GlobalSign R3/R6, USERTrust, Amazon, Google GTS R1/R4, GoDaddy G2, Starfield G2) |
| `gateway/cloud.h` | MQTT (NETPIE) and LINE HTTPS now verify the server certificate (`setCACert`) instead of `setInsecure()`. Log: `OK (TLS, certificate verified)`. If the certificate check itself fails 3 times, falls back to unverified TLS and says so (`TLS_FALLBACK_INSECURE` in config.h, set 0 to forbid) |
| `tools/check_tls_ca.py` | New: run on a PC to confirm the roots verify mqtt.netpie.io:8883 and api.line.me:443, or to see which CA to add |

## v1.3.5 – readable alerts in the Serial Monitor (23 Nov 2026)
| File | Change |
|---|---|
| `gateway/tasks.h`, `cloud.h`, `gw_types.h`, `config.h` | Serial prints a short English line for every alert (`[alert] GAS LEAK -> closing gas valve in 10 s ...`, `[line] 200 sent -> ...`); LINE still gets the Thai text. The Serial Monitor showed Thai as broken characters because UTF-8 letters were split across USB packets. `SERIAL_THAI 1` prints both |

## v1.3.4 – no DANGER on a cold, unlit burner (18 Nov 2026)
| File | Change |
|---|---|
| `gateway/tasks.h`, `config.h` | Sanity guard after the model: flame off and pan less than `COLD_PAN_DELTA_C` (15 °C) above room -> SAFE. In the 18 Nov test the mock model flipped both cold burners SAFE/DANGER on MQ-2 alone after the gas valve had closed; gas and smoke without a flame stay with the gas-leak rule |

## v1.3.3 – steadier flame, no false OFFLINE (18 Nov 2026)
| File | Change |
|---|---|
| `node/node_app.h`, `node/config.h` | Flame DO polled every ~5 ms: flame = 1 if seen `FLAME_MIN_HITS` (3) times in the second, held for `FLAME_HOLD_MS` (2 s). Before, one read per second missed a flickering lighter flame |
| `gateway/tasks.h` | **Bug fix:** a packet arriving just after the inference tick made `now - lastRx` wrap around, so the node looked OFFLINE for one tick and its 90 s AI window was reset (stuck in WARMUP) |

## v1.3.2 – the servo is the main gas valve (18 Nov 2026)
| File | Change |
|---|---|
| `gateway/config.h` | `SERVO_NODE_ID` removed: DANGER on ANY burner starts the one countdown; new `GAS_LEAK_CLOSES_VALVE` (1) |
| `gateway/tasks.h` | Any burner (3 DANGER in a row) or a gas leak starts the countdown; the servo then closes gas to both burners. A burner countdown is cancelled only when every burner has been non-DANGER for `ABORT_CONSEC`; a gas countdown when MQ-2 falls below 80 % of the leak level. LINE texts name the cause ("เตา 2" / "แก๊สรั่ว"). Re-lit flame on any burner = valve open again |
| `gateway/display.h` | Countdown screen shows the cause (`!B2 DANGER GAS` / `!GAS LEAK  VALVE`); knob shown as gas valve |
| `tools/fake_alerts.py` | Simulates the shared valve, `ABORT_CONSEC` and the gas-leak countdown |

## v1.3.1 – steadier countdown (18 Nov 2026)
| File | Change |
|---|---|
| `gateway/tasks.h`, `gw_types.h`, `config.h` | A running countdown is cancelled only after `ABORT_CONSEC` (5) non-DANGER results in a row (or node offline / sensor error). Before, one borderline SAFE reading cancelled it, so DANGER/SAFE flapping never reached the servo |

## v1.3 – LCD 1602 option (16 Nov 2026)
| File | Change |
|---|---|
| `gateway/config.h` | `OLED_ENABLE` → `DISPLAY_TYPE` (0 none, 1 OLED SSD1306, 2 LCD 1602 I2C); `LCD_ADDR` (0 = auto 0x27/0x3F) |
| `gateway/display.h` | New LCD branch: 2 pages (burners / room+idle+MQ-2+knob) switching every 3 s, blinking countdown and GAS LEAK screens, padded rows (no flicker). OLED branch unchanged |
| Libraries | Add **LiquidCrystal I2C** (by Frank de Brabander) when using the LCD; the "avr architecture" warning is harmless |
| Wiring | LCD VCC on 3V3 first (turn contrast pot); on 5V only with a level shifter on SDA/SCL |

## v1.2 – buzzer, OLED, new power wiring (15 Nov 2026)
| File | Change |
|---|---|
| `gateway/config.h` | `PIN_LED` → `PIN_BUZZER` (GPIO16, active buzzer); OLED settings (`PIN_I2C_SDA` 8, `PIN_I2C_SCL` 9, `OLED_ADDR` 0x3C, `OLED_ENABLE`) |
| `gateway/actuators.h` | Buzzer patterns: countdown 0.3 s on/off, gas leak fast beeps, DANGER without countdown one short beep every 2 s, silent otherwise |
| `gateway/display.h` | New DisplayTask (priority 1): OLED status per burner, room, idle, MQ-2, knob; big blinking countdown / GAS LEAK screens. Ends quietly if no display is found |
| `gateway/app.h` | Starts DisplayTask; serial command `z` = 1 s buzzer test |
| Libraries | Add **Adafruit SSD1306** and **Adafruit GFX Library** |
| Wiring | 5V rail from a 5V 4A adapter + DC jack (board 2 no longer used); MQ-2 divider may be a 20k pot set to the middle |


## v1.1 – merge (14 Nov 2026)

Base: the friend's version (`Code.zip`, commit `FirstCommit`), which was built on the v1.0
code base, plus one later fix from v1.0.1. Compile-checked (ESP32 core 3.1.1) for the gateway
on ESP32-S3 N16R8 and the node on ESP32-C3 / ESP32-S3; `tests/run_host_test.sh` ALL PASS.

### From the friend's version (kept as is)
| File | Change |
|---|---|
| `gateway/sensors.h` | **Bug fix:** idle time could wrap to ~71 000 min if the PIR interrupt fired between two reads → AI saw "nobody for 30 min" while someone was there |
| `gateway/gw_types.h`, `cloud.h` | **Bug fix:** alert text 200 → 400 bytes (Thai = 3 bytes/char, long messages were cut); LINE body sized from it |
| `gateway/tasks.h` | Truncated alerts never end with half a UTF-8 character |
| `gateway/tasks.h`, `cloud.h`, `config.h` | Rate limit per alert type **and burner** (burner 2 no longer silenced by burner 1); critical alerts (danger / off / gas) limited to 1 per minute instead of 5 |
| `gateway/tasks.h` | New alert when DANGER is confirmed but the countdown cannot start (knob already off, or user cancelled recently) |
| `gateway/tasks.h` | **Bug fix:** `dangerStreak` saturates at 255 instead of wrapping to 0 |
| `gateway/cloud.h` | **Bug fix:** NaN/inf (e.g. MLX unplugged) sent as 0 so NETPIE does not reject the JSON; JSON and backlog buffers can no longer overflow |
| `gateway/app.h` | Safety task stack 4096 → 6144 (larger alert struct) |
| `tools/label_session.py` | Labels by elapsed time (`ms` column), not row number, so gaps in a log do not shift labels |
| `tools/fake_alerts.py` | New: replays sessions through the alert rules and prints / sends the LINE messages without hardware |
| `dashboard/stove_guard_dashboard.json` | New: NETPIE freeboard dashboard |
| `tests/run_host_test.ps1`, `tools/sync_common.ps1`, `tests/run_host_test.sh` | Windows support |
| `README.md`, `docs/DATA_COLLECTION.md` | Rewritten README, Windows commands |
| `gateway/model_weights.h`, `node/replay_data.h` | Retrained starter model / new replay segment (still MOCK data) |

### Re-applied from v1.0.1 (missing in the friend's base)
| File | Change |
|---|---|
| `gateway/tasks.h` | **Bug fix:** in demo mode, replayed curves are no longer multiplied by demo k (they are already real stove temperatures) |

### Housekeeping
* `.gitignore` merged: secrets, `.venv/`, build output and generated Edge Impulse files are ignored.
* `requirements.txt` added back for the PC tools.
* Not included in the zip: `gateway/secrets.h`, `tools/secrets.env` (keep your own copies), `.venv/`, `.git/`.
