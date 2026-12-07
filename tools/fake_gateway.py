"""
Fake gateway WITHOUT hardware: replay mock (or real labelled) sessions and, every simulated
second, publish the dashboard data to NETPIE AND run the gateway's alert rules for LINE.
It combines fake_publisher.py (dashboard) and fake_alerts.py (LINE) on one shared timeline,
so the dashboard shows the same states, countdown result and knob as the alerts.

  python tools\\fake_gateway.py                          # dashboard live, LINE dry run (printed only)
  python tools\\fake_gateway.py --send                   # dashboard + really send LINE (max 5 messages)
  python tools\\fake_gateway.py --speed 10 --send        # 10x faster than real time
  python tools\\fake_gateway.py --n1 smoke_unattended --n2 fry_attended --press-button 10

--n1/--n2: a scenario name (first matching file in ml/mock/sessions) or a path to a session CSV.
Scenarios: off_idle boil_attended fry_attended boildry_attended cooldown
           simmer_unattended boildry_unattended smoke_unattended
Reads NETPIE_CLIENT_ID / NETPIE_TOKEN / NETPIE_SECRET and LINE_CHANNEL_TOKEN / LINE_TO from
tools/secrets.env. Commands sent from the dashboard to @msg/cmd are printed, not acted on.

A boil-dry session reaches DANGER after about 20 min, so use --speed 10 or more for a quick test.
"""
import argparse, json, os, ssl, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from fake_alerts import (AlertSim, find_session, load_burner, load_config, load_secrets,
                         load_texts)

try:
    import paho.mqtt.client as mqtt
except ImportError:
    sys.exit("pip install paho-mqtt")

PROBS = {"SAFE": (0.9, 0.08, 0.02), "WATCH": (0.1, 0.85, 0.05), "DANGER": (0.02, 0.08, 0.9),
         "WARMUP": (0.0, 0.0, 0.0)}


def load_netpie():
    env = {}
    p = os.path.join(HERE, "secrets.env")
    if os.path.exists(p):
        for line in open(p, encoding="utf-8"):
            if "=" in line and not line.lstrip().startswith("#"):
                k, v = line.strip().split("=", 1)
                env[k.strip()] = v.strip().strip('"')
    env.update({k: v for k, v in os.environ.items() if k.startswith("NETPIE_")})
    for k in ("NETPIE_CLIENT_ID", "NETPIE_TOKEN", "NETPIE_SECRET"):
        if not env.get(k):
            sys.exit(f"missing {k} in tools/secrets.env")
    return env


def connect(env, port):
    try:
        c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=env["NETPIE_CLIENT_ID"])
    except AttributeError:                                  # paho-mqtt 1.x
        c = mqtt.Client(client_id=env["NETPIE_CLIENT_ID"])
    c.username_pw_set(env["NETPIE_TOKEN"], env["NETPIE_SECRET"])
    if port == 8883:
        c.tls_set(cert_reqs=ssl.CERT_REQUIRED)
    c.on_message = lambda cl, u, m: print("  dashboard command received:", m.payload.decode())
    c.connect("mqtt.netpie.io", port, 30)
    c.subscribe("@msg/cmd")
    c.loop_start()
    return c


def build_data(t, sim, rx):
    """Same flat keys as gateway/cloud.h buildData()."""
    k = sim.kitchen["row"]
    data = {"up_s": t, "room_t": float(k["room_t"]), "hum": float(k["hum"]), "pir": int(float(k["pir"])),
            "idle_min": float(k["idle_min"]), "mq2": int(float(k["mq2"])),
            "mq2_ratio": round(sim.kitchen["mq2_ratio"], 3), "gas_leak": int(sim.gas_leak),
            "knob": sim.knob, "demo": 0, "demo_k": 4.2, "buf": 0, "fw": "fake"}
    for n, rows in sim.burners.items():
        if n in sim.done or t >= len(rows):
            # stove turned off by the servo / session ended: node still online, burner cold and SAFE
            r, state, pan_t, flame = rows[min(t, len(rows) - 1)]["row"], "SAFE", float(k["room_t"]), 0
        else:
            r = rows[t]["row"]
            state, pan_t, flame = sim.state[n], float(r["pan_t"]), int(float(r["flame"]))
        rx[n] += 1
        p = PROBS[state]
        data.update({f"n{n}_online": 1, f"n{n}_state": state, f"n{n}_pan_t": pan_t,
                     f"n{n}_pan_ai": pan_t, f"n{n}_flame": flame, f"n{n}_p_safe": p[0],
                     f"n{n}_p_watch": p[1], f"n{n}_p_danger": p[2], f"n{n}_rx": rx[n],
                     f"n{n}_lost": 0, f"n{n}_pdr": 100.0, f"n{n}_lat_ms": 35, f"n{n}_replay": 0})
    return data


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--n1", default="boildry_unattended", help="burner 1 (servo) scenario or CSV")
    ap.add_argument("--n2", default="fry_attended", help="burner 2 scenario or CSV ('none' for one burner)")
    ap.add_argument("--speed", type=float, default=1.0, help="play N x faster than real time")
    ap.add_argument("--port", type=int, default=8883, help="1883 if your network blocks 8883")
    ap.add_argument("--press-button", type=int, default=None, metavar="S",
                    help="press the override button S seconds after a countdown starts")
    ap.add_argument("--send", action="store_true", help="really send to LINE (default: print only)")
    ap.add_argument("--max-messages", type=int, default=5, help="stop sending LINE after this many (quota)")
    ap.add_argument("--tail", type=int, default=30,
                    help="keep publishing this many seconds after the replay ends (dashboard final state)")
    a = ap.parse_args()

    cfg = load_config()
    texts, reasons = load_texts()
    paths = {1: find_session(a.n1)}
    if a.n2 and a.n2.lower() != "none":
        paths[2] = find_session(a.n2)
    burners = {n: load_burner(p) for n, p in paths.items()}

    token = to = None
    if a.send:
        token, to = load_secrets()
        if not token or not to:
            sys.exit("set LINE_CHANNEL_TOKEN and LINE_TO in tools/secrets.env")
    client = connect(load_netpie(), a.port)

    servo = int(cfg["SERVO_NODE_ID"])
    print(f"NETPIE: publishing to @shadow/data/update every simulated second, speed {a.speed:g}x")
    print(f"LINE:   {'SEND (max %d)' % a.max_messages if a.send else 'DRY RUN (add --send to really send)'}")
    for n, p in paths.items():
        print(f"burner {n}{' (servo)' if n == servo else ''}: {os.path.basename(p)}  ({len(burners[n])} s)")
    print()

    sim = AlertSim(burners, cfg, texts, reasons, press_button=a.press_button,
                   send=a.send, token=token, to=to, max_messages=a.max_messages)
    rx = {n: 0 for n in burners}
    length = max(len(b) for b in burners.values())
    t0 = time.time()
    t = 0
    try:
        while t < length:
            time.sleep(max(0.0, t0 + t / a.speed - time.time()))
            if not sim.step(t):
                break
            data = build_data(t, sim, rx)
            client.publish("@shadow/data/update", json.dumps({"data": data}))
            if t % 60 == 0:
                st = "  ".join(f"n{n} {data[f'n{n}_state']}" for n in burners)
                print(f"[{t // 3600:02d}:{t // 60 % 60:02d}:{t % 60:02d}] dashboard: {st}  knob {sim.knob}"
                      + (f"  countdown {sim.cd_left}s" if sim.countdown else ""))
            t += 1
        # keep the final state (knob OFF, burners SAFE) on the dashboard for a moment
        for i in range(a.tail):
            time.sleep(max(0.0, t0 + (t + i) / a.speed - time.time()))
            client.publish("@shadow/data/update", json.dumps({"data": build_data(t + i, sim, rx)}))
    except KeyboardInterrupt:
        print("\nstopped (Ctrl+C)")
    finally:
        client.loop_stop()
        client.disconnect()
    sim.summary()


if __name__ == "__main__":
    main()
