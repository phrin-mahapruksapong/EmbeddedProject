# NETPIE2020 dashboard and LINE

Use only NETPIE2020 documentation and tutorials; older NETPIE examples use an API that no longer works.

## Device
1. NETPIE2020 → project → **Device** `stove-gateway`. Copy Client ID, Token, Secret into
   `gateway/secrets.h` (and `tools/secrets.env` for the PC tools).
2. Device → **Schema**: paste `dashboard/netpie_schema.json` (field list with storage enabled,
   so raw data is kept in the feed = M5). Check the exact schema syntax in the NETPIE docs.
3. Device → **Shadow** should update every second once the gateway (or `tools/fake_publisher.py`) runs.

## Data the gateway publishes (`@shadow/data/update`, 1/s)
Gateway: `up_s room_t hum pir idle_min mq2 mq2_ratio gas_leak knob demo demo_k buf fw`
Per burner n (1, 2, ...): `n{n}_online n{n}_state n{n}_pan_t n{n}_pan_ai n{n}_flame n{n}_p_safe
n{n}_p_watch n{n}_p_danger n{n}_rx n{n}_lost n{n}_pdr n{n}_lat_ms n{n}_replay`

While offline the gateway buffers up to 1 h and flushes it to `@shadow/batch/update` with the
original timestamps (check that topic name in the NETPIE docs for your account).

## Suggested layout (UX score)
* **Top**: one large status card per burner (`n1_state`, colour SAFE green / WATCH amber /
  DANGER red), knob state, gas-leak indicator, node online indicators.
* **Middle**: line chart of `n1_pan_t` and `n2_pan_t` (last 30 min); room temperature; `mq2_ratio`.
* **Bottom (system health)**: `n1_pdr`, `n2_pdr`, `n1_lat_ms`, `buf`, `up_s`, `fw`.
* **Controls**: buttons that publish to `@msg/cmd`: `demo:1`, `demo:0`, `replay:1`, `stop:1`,
  `reset_knob`, `mq2cal`. Show a clear "DEMO ×k" label when `demo=1`.

## LINE
1. Create a LINE Official Account → enable Messaging API.
2. LINE Developers Console → channel → Messaging API → issue a **long-lived channel access token**;
   Basic settings → **Your user ID**. Put them in `secrets.h` / `secrets.env`.
3. Add the OA as a friend (QR code) and turn off auto-reply in OA Manager.
4. `python3 tools/line_test.py "test"` → HTTP 200.
5. Quota: the free plan has a monthly push limit counted per recipient. The gateway only sends on
   state changes and rate-limits each alert type (5 min, 20 s in demo). Keep a second OA for
   presentation day.
