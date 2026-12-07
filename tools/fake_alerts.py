"""
Test LINE alerts WITHOUT hardware: replay mock (or real labelled) sessions through the
gateway's alert rules and print - or send - the LINE messages the gateway would send.

The message texts are read from gateway/tasks.h and the timings / limits from
gateway/config.h, so this always matches the firmware. The per-second AI state is the
session's `label` column (= a perfect model); the first 90 s are WARMUP like on the gateway.

  python tools/fake_alerts.py                                  # dry run: print the alerts only
  python tools/fake_alerts.py --n1 smoke_unattended --n2 fry_attended
  python tools/fake_alerts.py --n1 boildry_unattended --press-button 10   # cancel the countdown after 10 s
  python tools/fake_alerts.py --send                           # really send them (max 5 messages)
  python tools/fake_alerts.py --send --speed 60                # send, playing the session 60x faster than real time

--n1/--n2: a scenario name (first matching file in ml/mock/sessions) or a path to a session CSV.
  The servo is the MAIN gas valve (v1.3.2): DANGER on any burner, or a gas leak, starts ONE
  countdown that closes the gas to every burner. Kitchen sensors (MQ-2) come from burner 1's session.
Scenarios: off_idle boil_attended fry_attended boildry_attended cooldown
           simmer_unattended boildry_unattended smoke_unattended

What this does NOT test: the AI model, sensors, ESP-NOW, the servo or the firmware itself
(for that, use demo + replay on the real gateway). It tests the LINE side: token, user ID,
Thai text and emoji, and which messages arrive in which order.

The free LINE plan has a small monthly message quota, so --send is off by default and
--max-messages (default 5) caps one run. Reads LINE_CHANNEL_TOKEN / LINE_TO from
tools/secrets.env, like line_test.py.
"""
import argparse, glob, json, os, re, sys, time, urllib.error, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
sys.path.insert(0, HERE)
from stoveguard_features import per_second_features, read_session, WINDOW

STATES = ("SAFE", "WATCH", "DANGER")


# ---------------------------------------------------------------- firmware constants and texts
def load_config():
    txt = open(os.path.join(ROOT, "gateway", "config.h"), encoding="utf-8").read()
    want = ["DANGER_CONSEC", "ABORT_CONSEC", "COUNTDOWN_S", "GAS_LEAK_CLOSES_VALVE", "MQ2_WARMUP_S", "GAS_LEAK_RATIO",
            "GAS_LEAK_HOLD_S", "LINE_MIN_GAP_S", "LINE_MIN_GAP_CRIT_S"]
    cfg = {}
    for k in want:
        m = re.search(rf"#define {k}\s+([\d.]+)", txt)
        if not m:
            sys.exit(f"{k} not found in gateway/config.h")
        cfg[k] = float(m.group(1))
    return cfg


def c_string(s):
    """C string literal body (UTF-8 text + \\xNN escapes) -> Python str"""
    b = s.encode("utf-8")
    b = re.sub(rb"\\x([0-9A-Fa-f]{2})", lambda m: bytes([int(m.group(1), 16)]), b)
    b = b.replace(b'\\"', b'"').replace(b"\\n", b"\n")
    return b.decode("utf-8")


def load_texts():
    src = open(os.path.join(ROOT, "gateway", "tasks.h"), encoding="utf-8").read()
    texts = {}                    # type -> every text the firmware has for it (e.g. danger: gas / burner)
    for t, f in re.findall(r'alertf\("(\w+)",\s*[^,]+,\s*"((?:[^"\\]|\\.)*)"', src):
        texts.setdefault(t, []).append(c_string(f))
    for need in ("watch", "danger", "danger_nc", "abort", "off", "cancel", "gas"):
        if need not in texts:
            sys.exit(f'alert "{need}" not found in gateway/tasks.h')
    m = re.search(r'gKnob == KNOB_OFF \? "([^"]*)" : "([^"]*)"', src)          # danger_nc reasons
    reasons = (c_string(m.group(1)), c_string(m.group(2))) if m else ("knob already off", "user cancelled")
    return texts, reasons


def is_critical(t):
    return t.startswith("danger") or t in ("off", "stopped", "gas")


# ---------------------------------------------------------------- sessions
def find_session(arg):
    if arg.lower().endswith(".csv"):
        if not os.path.exists(arg):
            sys.exit(f"{arg} not found")
        return arg
    files = sorted(glob.glob(os.path.join(ROOT, "ml", "mock", "sessions", f"*_{arg}.csv")))
    if not files:
        sys.exit(f"no mock session for scenario '{arg}' (see --help for the list)")
    return files[0]


def load_burner(path):
    rows = read_session(path)
    if not rows or "label" not in rows[0]:
        sys.exit(f"{path}: needs a 'label' column (mock sessions or label_session.py output)")
    feats = per_second_features(rows)
    return [{"label": r["label"], "flame": int(float(r["flame"])), "idle": float(r["idle_min"]),
             "mq2_ratio": f[5]} for r, f in zip(rows, feats)]


# ---------------------------------------------------------------- LINE
def load_secrets():
    env = {}
    p = os.path.join(HERE, "secrets.env")
    if os.path.exists(p):
        for line in open(p, encoding="utf-8"):
            if "=" in line and not line.lstrip().startswith("#"):
                k, v = line.strip().split("=", 1)
                env[k.strip()] = v.strip().strip('"')
    env.update({k: v for k, v in os.environ.items() if k.startswith("LINE_")})
    return env.get("LINE_CHANNEL_TOKEN"), env.get("LINE_TO")


def line_push(token, to, text):
    req = urllib.request.Request(
        "https://api.line.me/v2/bot/message/push",
        data=json.dumps({"to": to, "messages": [{"type": "text", "text": text}]}).encode(),
        headers={"Content-Type": "application/json", "Authorization": f"Bearer {token}"})
    try:
        with urllib.request.urlopen(req, timeout=15) as r:
            return r.status, ""
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode(errors="replace")
    except urllib.error.URLError as e:
        return -1, str(e.reason)


# ---------------------------------------------------------------- simulation
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--n1", default="boildry_unattended", help="burner 1 scenario or CSV")
    ap.add_argument("--n2", default=None, help="burner 2 scenario or CSV (optional)")
    ap.add_argument("--press-button", type=int, default=None, metavar="S",
                    help="press the override button S seconds after a countdown starts")
    ap.add_argument("--send", action="store_true", help="really send to LINE (default: dry run)")
    ap.add_argument("--max-messages", type=int, default=5, help="stop sending after this many (quota)")
    ap.add_argument("--speed", type=float, default=0,
                    help="with --send: play N x faster than real time (0 = no waiting)")
    a = ap.parse_args()

    cfg = load_config()
    texts, reasons = load_texts()
    gas_closes = bool(cfg["GAS_LEAK_CLOSES_VALVE"])
    paths = {1: find_session(a.n1)}
    if a.n2:
        paths[2] = find_session(a.n2)
    burners = {n: load_burner(p) for n, p in paths.items()}

    token = to = None
    if a.send:
        token, to = load_secrets()
        if not token or not to:
            sys.exit("set LINE_CHANNEL_TOKEN and LINE_TO in tools/secrets.env")

    print(f"mode: {'SEND to LINE (max %d)' % a.max_messages if a.send else 'DRY RUN (add --send to really send)'}")
    for n, p in paths.items():
        print(f"burner {n}: {os.path.basename(p)}  ({len(burners[n])} s)")
    print()

    sent_at = {}              # rate limit: key -> sim time of last send
    stats = {"alerts": 0, "sent": 0, "suppressed": 0, "failed": 0}
    state = {n: "WARMUP" for n in burners}
    streak = {n: 0 for n in burners}
    calm = {n: 0 for n in burners}             # non-DANGER results in a row (ABORT_CONSEC)
    countdown, cd_left, cd_started, override_until = False, 0, 0, -1
    cause = None                               # burner id that started the countdown, 0 = gas leak
    knob = "ON"
    gas_hold, gas_leak = 0, False
    done = set()              # burners whose stove was turned off by the servo

    def alert(t, kind, node, *args):
        stats["alerts"] += 1
        nargs = len(args)                  # pick the variant whose placeholders match the arguments
        fmt = next((f for f in texts[kind] if len(re.findall(r"%[-\d.]*[a-z]", f.replace("%%", ""))) == nargs),
                   texts[kind][-1])
        text = fmt % args if nargs else fmt
        key = f"{kind}{node}"
        gap = cfg["LINE_MIN_GAP_CRIT_S"] if is_critical(kind) else cfg["LINE_MIN_GAP_S"]
        stamp = f"[{t // 3600:02d}:{t // 60 % 60:02d}:{t % 60:02d}]"
        if key in sent_at and t - sent_at[key] < gap:
            stats["suppressed"] += 1
            print(f"{stamp} {kind:<9} suppressed (same alert < {gap:.0f} s ago): {text}")
            return
        sent_at[key] = t
        if not a.send:
            print(f"{stamp} {kind:<9} LINE: {text}")
            return
        if stats["sent"] >= a.max_messages:
            print(f"{stamp} {kind:<9} NOT sent (--max-messages {a.max_messages} reached): {text}")
            return
        code, err = line_push(token, to, text)
        stats["sent" if code == 200 else "failed"] += 1
        print(f"{stamp} {kind:<9} HTTP {code}: {text}" + (f"\n           -> {err}" if err else ""))
        if code in (400, 401, 403, 429):
            hint = {400: "bad user ID, or the user has not added the OA as a friend", 401: "bad token",
                    403: "token not allowed to push", 429: "monthly quota used up"}[code]
            sys.exit(f"stopping: {hint}")

    length = max(len(b) for b in burners.values())
    t0 = time.time()
    for t in range(length):
        if a.send and a.speed > 0:                       # pace the replay
            time.sleep(max(0.0, t0 + t / a.speed - time.time()))
        active = [n for n in burners if n not in done and t < len(burners[n])]
        if not active:
            break
        kitchen = burners[active[0]][t]                  # MQ-2 comes from a burner still running
        any_flame = False

        for n in active:
            rows = burners[n]
            r = rows[t]
            any_flame |= bool(r["flame"])
            nxt = r["label"] if t >= WINDOW else "WARMUP"
            if nxt not in STATES + ("WARMUP",):
                sys.exit(f"burner {n}: unknown label '{nxt}' at {t} s")
            streak[n] = min(streak[n] + 1, 255) if nxt == "DANGER" else 0
            calm[n] = min(calm[n] + 1, 255) if nxt not in ("DANGER", "WARMUP") else 0

            if nxt != state[n]:                          # onStateChange()
                if nxt == "WATCH":
                    alert(t, "watch", n, n, r["idle"])
            state[n] = nxt

            if streak[n] >= cfg["DANGER_CONSEC"]:       # any burner can close the main valve
                blocked = knob == "OFF" or (knob == "ON" and t <= override_until)
                if streak[n] == cfg["DANGER_CONSEC"] and blocked and not countdown:
                    alert(t, "danger_nc", n, n, reasons[0] if knob == "OFF" else reasons[1])
                if not countdown and knob == "ON" and t > override_until:
                    countdown, cd_left, cd_started, cause = True, int(cfg["COUNTDOWN_S"]), t, n
                    alert(t, "danger", n, n, cd_left)

        # cancel a burner countdown only when EVERY running burner is calm
        if countdown and cause and all(state[n] == "WARMUP" or calm[n] >= cfg["ABORT_CONSEC"] for n in active):
            countdown = False
            alert(t, "abort", cause)

        if countdown and a.press_button is not None and t - cd_started == a.press_button:
            countdown, override_until = False, t + 300
            alert(t, "cancel", cause)
        if countdown and t > cd_started:                 # SafetyTask: one tick per second
            cd_left -= 1
            if cd_left <= 0:
                countdown, knob = False, "OFF"
                if cause: alert(t, "off", cause, cause)
                else:     alert(t, "off", 0)
                print("           main gas valve closed - every burner's replay stops here "
                      "(the rest of the mock sessions assume the gas stayed on)")
                done.update(burners)

        ready = t >= cfg["MQ2_WARMUP_S"] + 30            # gateway: warm-up + 30 baseline samples
        if ready and not any_flame and kitchen["mq2_ratio"] > cfg["GAS_LEAK_RATIO"]:
            gas_hold += 1
            if gas_hold >= cfg["GAS_LEAK_HOLD_S"] and not gas_leak:
                gas_leak = True
                alert(t, "gas", 0, kitchen["mq2_ratio"])
            if gas_leak and gas_closes and not countdown and knob == "ON" and t > override_until:
                countdown, cd_left, cd_started, cause = True, int(cfg["COUNTDOWN_S"]), t, 0
                alert(t, "danger", 0, cd_left)
        else:
            gas_hold = 0
            if gas_leak and kitchen["mq2_ratio"] < cfg["GAS_LEAK_RATIO"] * 0.8:
                gas_leak = False
                if countdown and cause == 0:
                    countdown = False
                    alert(t, "abort", 0)

    print(f"           end of replay")
    print(f"\nalerts {stats['alerts']}  "
          + (f"sent {stats['sent']}  failed {stats['failed']}  " if a.send else "")
          + f"suppressed by rate limit {stats['suppressed']}")
    if stats["alerts"] == 0:
        print("(no alert: this scenario never leaves SAFE - try boildry_unattended or simmer_unattended)")


if __name__ == "__main__":
    main()
