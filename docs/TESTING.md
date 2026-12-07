# Test plan and metrics

Record every run in `docs/test-results.md`: date, firmware version (`fw` field), steps,
expected, actual, pass/fail, photo or log file.

## Test cases

| ID | Type | How to run it with this firmware | Expected |
|---|---|---|---|
| T1 | Normal | Flame on (TV remote / real flame), warm pot, person in front of PIR | SAFE, no alert |
| T2 | Normal | Stable warm pot, person leaves. Demo mode (`d`) makes 20 s idle = 10 min | WATCH + 1 LINE, servo does not move |
| T3 | Normal | Nobody present, `r` (replay) or hair dryer in demo mode: plateau then rise | DANGER → countdown → knob off → LINE |
| T4 | Edge | As T3, press the button during the countdown | countdown cancelled, LINE "cancelled", no new countdown for 5 min (30 s demo) |
| T5 | Edge | Hot frying temperature with a person present | stays SAFE |
| T6 | Edge | No flame on any node, alcohol gel at MQ-2 | GAS LEAK alert, `gas_leak=1` |
| T7 | Edge | Both nodes running, danger only on node 2 | only burner 2 flagged; LINE says burner 2 has no motor |
| T8 | Edge | During countdown the person comes back (PIR) | AI → SAFE/WATCH, countdown aborted |
| F1 | Failure | Hotspot off 60 s, then on | local AI/servo keep working; `buf` grows then flushes; no gap in history |
| F2 | Failure | Unplug node 2 | `n2_online=0` + LINE "offline" within 10 s |
| F3 | Failure | Unplug the MLX90614 SDA wire on a node | state SENSOR_ERR, alert, no decisions on bad data |
| F4 | Failure | Power-cycle the gateway | boots, reconnects Wi-Fi/MQTT, nodes re-found automatically |
| F5 | Failure | Move node far / behind walls | retries keep delivery high; record `n1_pdr` |
| F6 | Failure | Power-cycle a node | gateway detects seq restart, keeps counting correctly |

## Metrics (measure ≥3 with real data; repeat and report mean + min/max)

| Metric | How | Tool |
|---|---|---|
| Packet delivery rate | rx / (rx + lost) from sequence gaps, per node; 3 runs × 30 min at different distances | `serial_logger.py` → `metrics_report.py` |
| Latency packet → decision | `lat_ms` per second (time from packet arrival to AI decision) | `metrics_report.py` |
| Latency sensor → actuator | phone slow-motion video: hair dryer / replay start to knob moving, minus the countdown; or Serial timestamps of `[ai] ... DANGER` and the servo start | manual, ≥10 repetitions |
| Sensor accuracy | MLX90614 vs IR thermometer gun on the same black-taped target at 5 temperatures, 3 readings each | spreadsheet: mean / max error |
| AI accuracy | held-out sessions: confusion matrix, precision/recall per class | `train_starter_model.py` output |
| Uptime | 24 h run in the real kitchen with logging on; missing seconds, reboots (`up_s` resets) | `metrics_report.py` |

Compare each number with the objectives you set in the report (for example: delivery ≥ 99%
with retries, decision ≤ 1 s after data, no missed DANGER on the test set) and with existing
stove guards.
