"""
Publish FAKE gateway data to NETPIE so the dashboard can be built before the hardware works.
Sends exactly the same flat JSON as the gateway (gateway/cloud.h buildData), 1 message/s,
by replaying mock sessions for node 1 and node 2 (and printing any @msg/cmd it receives).

  pip install paho-mqtt
  cp tools/secrets.env.example tools/secrets.env    # fill NETPIE_CLIENT_ID / TOKEN / SECRET (git-ignored)
  python3 tools/fake_publisher.py                   # add --speed 10 to play 10x faster
"""
import argparse, csv, glob, json, os, ssl, sys, time

try:
    import paho.mqtt.client as mqtt
except ImportError:
    sys.exit("pip install paho-mqtt")

HERE = os.path.dirname(__file__)


def load_env(path):
    env = {}
    if os.path.exists(path):
        for line in open(path):
            if "=" in line and not line.lstrip().startswith("#"):
                k, v = line.strip().split("=", 1)
                env[k.strip()] = v.strip().strip('"')
    env.update({k: v for k, v in os.environ.items() if k.startswith(("NETPIE_", "LINE_"))})
    return env


ap = argparse.ArgumentParser()
ap.add_argument("--speed", type=float, default=1.0)
ap.add_argument("--port", type=int, default=8883)
ap.add_argument("--n1", default="boildry_unattended")
ap.add_argument("--n2", default="fry_attended")
a = ap.parse_args()
env = load_env(os.path.join(HERE, "secrets.env"))
for k in ("NETPIE_CLIENT_ID", "NETPIE_TOKEN", "NETPIE_SECRET"):
    if not env.get(k):
        sys.exit(f"missing {k} in tools/secrets.env")

mock = os.path.join(HERE, "..", "ml", "mock", "sessions")
s1 = list(csv.DictReader(open(sorted(glob.glob(f"{mock}/*_{a.n1}.csv"))[0])))
s2 = list(csv.DictReader(open(sorted(glob.glob(f"{mock}/*_{a.n2}.csv"))[0])))

try:
    c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=env["NETPIE_CLIENT_ID"])
except AttributeError:                                  # paho-mqtt 1.x
    c = mqtt.Client(client_id=env["NETPIE_CLIENT_ID"])
c.username_pw_set(env["NETPIE_TOKEN"], env["NETPIE_SECRET"])
if a.port == 8883:
    c.tls_set(cert_reqs=ssl.CERT_REQUIRED)
c.on_message = lambda cl, u, m: print("  command received:", m.payload.decode())
c.connect("mqtt.netpie.io", a.port, 30)
c.subscribe("@msg/cmd")
c.loop_start()

rx = {1: 0, 2: 0}
for i in range(min(len(s1), len(s2))):
    r1, r2 = s1[i], s2[i]
    for n in rx: rx[n] += 1
    data = {"up_s": i, "room_t": float(r1["room_t"]), "hum": float(r1["hum"]), "pir": int(r1["pir"]),
            "idle_min": float(r1["idle_min"]), "mq2": int(r1["mq2"]), "mq2_ratio": 1.0, "gas_leak": 0,
            "knob": "ON", "demo": 0, "demo_k": 4.2, "buf": 0, "fw": "fake"}
    for n, r in ((1, r1), (2, r2)):
        lab = r["label"]
        p = {"SAFE": (0.9, 0.08, 0.02), "WATCH": (0.1, 0.85, 0.05), "DANGER": (0.02, 0.08, 0.9)}[lab]
        data.update({f"n{n}_online": 1, f"n{n}_state": lab if i >= 90 else "WARMUP",
                     f"n{n}_pan_t": float(r["pan_t"]), f"n{n}_pan_ai": float(r["pan_t"]),
                     f"n{n}_flame": int(r["flame"]), f"n{n}_p_safe": p[0], f"n{n}_p_watch": p[1],
                     f"n{n}_p_danger": p[2], f"n{n}_rx": rx[n], f"n{n}_lost": 0, f"n{n}_pdr": 100.0,
                     f"n{n}_lat_ms": 35, f"n{n}_replay": 0})
    c.publish("@shadow/data/update", json.dumps({"data": data}))
    if i % 30 == 0:
        print(f"t={i}s  n1 {r1['pan_t']}C {r1['label']}   n2 {r2['pan_t']}C {r2['label']}")
    time.sleep(1 / a.speed)
