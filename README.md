# Smart Stove Guard

An IoT kitchen-safety system. A sensor **node** on each burner and an ESP32-S3
**gateway** watch the stove. An on-device AI model classifies each burner every
second as **SAFE**, **WATCH** (stove on, nobody around for 10+ min) or
**DANGER** (unattended pot boiling dry or oil smoking). On DANGER, the gateway
counts down for 30 s and then turns the gas knob off with a servo. It publishes
everything to a **NETPIE** dashboard and sends **LINE** alerts.

```
 burner node 1 ─┐  ESP-NOW + ACK            ┌─> NETPIE (MQTT/TLS) ─> dashboard
 (MLX90614 +    ├──────────────> gateway ───┤
  flame sensor) │   ESP32-S3: PIR, MQ-2,    └─> LINE push alerts
 burner node 2 ─┘   DHT22, AI model, servo, button, LEDs
```

## Repository layout

| Path | Contents |
|---|---|
| `node/` | Burner node firmware (ESP32-C3 Super Mini; also builds for ESP32 and ESP32-S3) |
| `gateway/` | Gateway firmware (ESP32-S3 N16R8) built on 5 FreeRTOS tasks |
| `common/messages.h` | ESP-NOW packet format. Edit this copy, then sync it into `node/` and `gateway/` |
| `dashboard/` | NETPIE device schema and freeboard dashboard |
| `docs/` | Detailed guides: [dashboard and LINE](docs/DASHBOARD.md), [data collection](docs/DATA_COLLECTION.md), [testing](docs/TESTING.md), [security](docs/SECURITY.md) |
| `ml/mock/` | Synthetic sessions and their generator (pipeline testing only) |
| `ml/data/raw/`, `ml/data/sessions/` | Real recordings, before and after labelling |
| `ml/README.md` | Model log: record every trained model here |
| `tools/` | Python tools for data collection, labelling, training, metrics and cloud tests |
| `tests/` | PC test checking that the C++ AI in `gateway/ai.h` matches the Python model |

## 1. Setup

### Arduino IDE

1. Install the Arduino IDE 2.x and the **esp32** board package by Espressif, version **3.x**.
2. Install these libraries with the Library Manager:

   | Library | Needed by |
   |---|---|
   | Adafruit MLX90614 | node |
   | ESP32Servo | gateway |
   | PubSubClient (Nick O'Leary) | gateway |
   | DHT sensor library (Adafruit) and Adafruit Unified Sensor | gateway |
   | Adafruit SSD1306 and Adafruit GFX Library | gateway (OLED) |

3. Optional: the Edge Impulse library `stove_guard_inferencing`. When it is installed,
   the gateway uses it instead of `model_weights.h`. See [section 3](#3-real-data-workflow).

### Secrets

The gateway firmware and the PC tools each have their own secrets file. Both are git-ignored, so
**never commit them**. If one is ever committed, rotate the keys
(see [docs/SECURITY.md](docs/SECURITY.md)).

```bash
cp gateway/secrets.example.h gateway/secrets.h     # firmware: Wi-Fi, NETPIE, LINE, OTA password
cp tools/secrets.env.example tools/secrets.env     # PC tools: NETPIE, LINE
```

| Value | Where to get it |
|---|---|
| `WIFI_SSID`, `WIFI_PASSWORD` | Your hotspot or router. It must be **2.4 GHz** |
| `NETPIE_CLIENT_ID`, `NETPIE_TOKEN`, `NETPIE_SECRET` | NETPIE2020 portal: project, then device `stove-gateway`, then Keys |
| `LINE_CHANNEL_TOKEN` | LINE Developers console: Messaging API channel, then long-lived channel access token |
| `LINE_TO` | Your user ID (Basic settings). You must add the Official Account as a friend |
| `OTA_PASSWORD` | Any password, used for over-the-air updates |
| `NETPIE_ROOT_CA`, `LINE_ROOT_CA` | Optional root CA certificates for full server verification. See [docs/SECURITY.md](docs/SECURITY.md) |

### Flash the nodes

1. In [node/config.h](node/config.h), set **`NODE_ID`** to `1` for burner 1 and `2` for
   burner 2. Each node needs a unique ID. The servo at the gateway is the main gas valve: DANGER on either burner (or a gas leak) closes gas to both.
2. Check `FLAME_ACTIVE_LOW` for your flame module (see the comment in that file).
3. Board: **ESP32C3 Dev Module** (Super Mini). Open `node/node.ino` and upload it.

The node finds the gateway and its Wi-Fi channel on its own. Its serial commands
(115200 baud) are `s` for statistics and `r` to toggle replay.

### Flash the gateway

1. Open `gateway/gateway.ino` and select these board settings:

   | Setting | Value |
   |---|---|
   | Board | ESP32S3 Dev Module |
   | Flash Size | 16MB |
   | PSRAM | OPI PSRAM |
   | Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |

   The firmware uses about 1.1 MB, which nearly fills the default partition, so pick the 3MB APP scheme.
2. Pins, timings and behaviour are in [gateway/config.h](gateway/config.h).
   - `SERVO_CONTINUOUS` must match your servo.
   - Calibrate `SERVO_TURN_MS` and `SERVO_CLOSE_SIGN` on the real knob before using it.
3. Upload it. Later updates can go over the air: Tools, then Port, then `stove-gateway`.

After every edit to `common/messages.h`, copy it to both sketches:

```bash
bash tools/sync_common.sh                                    # macOS / Linux / Git Bash
powershell -ExecutionPolicy Bypass -File tools\sync_common.ps1   # Windows PowerShell
```

> **Windows:** don't type `bash ...` in PowerShell. There, `bash` starts WSL, and without a
> Linux distribution installed it fails with `execvpe(/bin/bash) failed`. Every `.sh` script
> has a `.ps1` twin (`tools\sync_common.ps1`, `tests\run_host_test.ps1`), so use that instead.

**Gateway serial commands** (115200 baud):

| Key | Action |
|---|---|
| `s` | Status |
| `l` | CSV log on/off |
| `d` | Demo mode on/off |
| `r` / `x` | Start / stop replay on node 1 |
| `b` | Simulate the button |
| `k` | Reset the knob (demo only) |
| `t` | Model self-test |
| `c` | Recalibrate the MQ-2 |

### Python tools

You need Python 3.9 or later. On Windows, use `python` wherever this file says `python3`.
Run all commands from the repository root.

```bash
python3 -m venv .venv
source .venv/bin/activate          # Windows: .venv\Scripts\activate
pip install numpy scikit-learn pyserial paho-mqtt
```

### NETPIE dashboard and LINE

The full steps are in [docs/DASHBOARD.md](docs/DASHBOARD.md). In short:

1. Create the device **`stove-gateway`**.
2. Paste [dashboard/netpie_schema.json](dashboard/netpie_schema.json) into its Schema tab.
3. Import [dashboard/stove_guard_dashboard.json](dashboard/stove_guard_dashboard.json)
   into a freeboard. Add the device as a datasource named exactly `stove-gateway`.
4. The imported dashboard only **displays** data. It has no buttons. To control the
   gateway from the dashboard, add button widgets that publish one of these texts to `@msg/cmd`:
   `demo:1`, `demo:0`, `k:4.2`, `replay:1`, `stop:1`, `reset_knob`, `mq2cal`, `log:1`.

Check LINE before flashing:

```bash
python3 tools/line_test.py "Stove Guard: test message"   # expect HTTP 200
```

## 2. When LINE notifies you

| Event | Rate limit |
|---|---|
| Any burner DANGER for 3 s in a row, or a gas leak → one 30 s countdown, then the main gas valve closes (press the button to cancel) | 1 min |
| Countdown finished → knob turned off, or the turn was stopped by the button | 1 min |
| A burner DANGER while auto-off can't run (user cancelled recently, or knob already off) | 1 min |
| Gas or smoke with no flame on any burner (MQ-2 above 1.6× clean air for 5 s) | 1 min |
| WATCH: a burner is on and nobody has been in the kitchen for 10 min | 5 min |
| Countdown cancelled with the button, or burner back to normal during the countdown | 5 min |
| A node is offline for 10 s, or the pan temperature sensor failed | 5 min |

- Alerts are sent only when a state changes.
- The limit applies to each alert type and burner separately. A WATCH on burner 1 does not hide a WATCH on burner 2.
- In demo mode every limit is 20 s.
- While Wi-Fi is down, alerts wait in a queue and are sent after it reconnects.

## 3. Try it without hardware

```bash
# regenerate mock data (optional; ml/mock/sessions already has 80 sessions)
cd ml/mock && python3 generate_mock_data.py --seed 42 --sessions 80 && cd ../..

# train the built-in model on mock data -> gateway/model_weights.h
python3 tools/train_starter_model.py ml/mock/sessions --out gateway/model_weights.h --tag mock

# check that the C++ AI on the gateway gives the same answers as Python (needs g++ and numpy)
bash tests/run_host_test.sh                                        # macOS / Linux
powershell -ExecutionPolicy Bypass -File tests\run_host_test.ps1   # Windows (venv active)

# send fake gateway data to the NETPIE dashboard, 10x speed
python3 tools/fake_publisher.py --speed 10 --n1 boildry_unattended --n2 fry_attended

# LINE alerts the gateway would send for a mock session (texts read from gateway/tasks.h)
python3 tools/fake_alerts.py --n1 boildry_unattended --n2 fry_attended     # dry run: print only
python3 tools/fake_alerts.py --n1 boildry_unattended --send                # really send (max 5 messages)
```

- If your network blocks port 8883, add `--port 1883` to `fake_publisher.py`.
- The scenarios are `off_idle`, `boil_attended`, `fry_attended`,
`boildry_attended`, `cooldown`, `simmer_unattended`, `boildry_unattended` and
`smoke_unattended`.

> Mock data is **synthetic**. Never report its accuracy as the project result,
> and don't ship a model trained only on it. See [ml/mock/README.md](ml/mock/README.md).

**Demo mode** shows the whole flow in about a minute, using a hair dryer or the replay curve. Turn it on with `d` or `demo:1`.
- Pan temperature is scaled by `k`.
- 1 s without motion counts as 30 s.
- The countdown is 10 s.

## 4. Real data workflow

Recording safety rules and the list of sessions to record are in
[docs/DATA_COLLECTION.md](docs/DATA_COLLECTION.md).

1. **Record.** Flash the gateway, close any serial monitor, then run:
   ```bash
   python3 tools/serial_logger.py --port COM5 --name boil_dry_01
   ```
   Type notes and press Enter while recording (e.g. `left kitchen`). Press Ctrl+C to stop.
   This writes `ml/data/raw/boil_dry_01_node1.csv`, `_node2.csv` and `_notes.txt`.
2. **Label.** Write `boil_dry_01_node1.labels` with one `start_s,end_s,LABEL` per line. Then run:
   ```bash
   python3 tools/label_session.py ml/data/raw/boil_dry_01_node1.csv ml/data/raw/boil_dry_01_node1.labels
   ```
   Labels come from what happened, not from a temperature threshold:
   - **SAFE:** someone is present, the stove is off, or it is normal cooking
   - **WATCH:** nobody has been there for 10+ min
   - **DANGER:** nobody is there and the pot is drying or smoking
3. **Train.** Pick one option:
   ```bash
   # A. built-in model (no library needed)
   python3 tools/train_starter_model.py ml/data/sessions --out gateway/model_weights.h --tag real-v1
   bash tests/run_host_test.sh ../ml/data/sessions                                        # macOS / Linux
   powershell -ExecutionPolicy Bypass -File tests\run_host_test.ps1 ..\ml\data\sessions   # Windows

   # B. Edge Impulse
   python3 tools/make_ei_dataset.py ml/data/sessions --out ml/edge_impulse
   ```
   For Edge Impulse:
   1. Upload the folder with the label set to "infer from filename".
   2. Build the impulse: window 90000 ms, stride 5000 ms, 1 Hz, Flatten + Classification.
   3. Name the project `stove_guard` and deploy it as an Arduino library.

   Both options test on 20% of whole sessions. Record every model's scores in
   [ml/README.md](ml/README.md).
4. **Demo curve.** Make `node/replay_data.h` from a real boil-dry: the plateau and then the rise, under 1200 s:
   ```bash
   python3 tools/make_replay_header.py ml/data/sessions/boil_dry_01_node1.csv --start 600 --end 1140
   ```

> The features in [tools/stoveguard_features.py](tools/stoveguard_features.py) and
> `gateway/ai.h` must stay identical: 6 signals over a 90 s window with 5 statistics each,
> for 30 inputs. `tests/run_host_test.sh` checks this.

## 5. Tests and metrics

The test cases are in [docs/TESTING.md](docs/TESTING.md): normal (T1–T3), edge (T4–T8) and failure (F1–F6).
To compute metrics from logged runs, pass one or more files:

```bash
python3 tools/metrics_report.py ml/data/raw/uptime24h_node1.csv [more runs ...]
```

It reports:
- uptime
- packet delivery rate from node to gateway
- latency from packet arrival to decision: mean, min, max and p95
- the time spent in each AI state
