"""
Smart Stove Guard - synthetic (MOCK) sensor data generator.

Purpose: build and test the AI pipeline (Edge Impulse upload, impulse design,
deployment, InferenceTask) BEFORE real cooking data exists.

!! This data is simulated. Do NOT report its accuracy as the project's
!! "AI accuracy" metric and do NOT ship a model trained only on it.
!! Replace it with real recordings (proposal Section 10.3).

Output
  sessions/<id>_<scenario>.csv     full raw sessions, 1 Hz, with a per-second label column
  edge_impulse/training/*.csv      labelled segments, derived features, Edge Impulse CSV format
  edge_impulse/testing/*.csv       same, from held-out sessions (split by SESSION)
  preview.png                      example curves

Run:  python3 generate_mock_data.py  [--seed 42] [--sessions 80]
"""
import argparse, csv, math, os, random

ROOM_BASE = (27.0, 33.0)          # Bangkok indoor deg C
MQ2_BASE = (280, 420)             # raw ADC (12-bit, after 10k/20k divider) in clean air
IDLE_WATCH_MIN = 10.0             # real-use idle limit for WATCH (minutes)
IDLE_CAP_MIN = 30.0


# ---------------------------------------------------------------- helpers
def approach(x, target, rate, dt=1.0):
    """first-order lag toward target (rate = 1/time-constant in 1/s)"""
    return x + (target - x) * (1 - math.exp(-rate * dt))


class Person:
    """PIR model: present -> motion pulses every few seconds; absent -> nothing."""
    def __init__(self, rng):
        self.rng = rng
        self.hold = 0

    def step(self, present):
        if self.hold > 0:
            self.hold -= 1
            return 1
        if present and self.rng.random() < 0.35:     # HC-SR501 holds output a few s
            self.hold = self.rng.randint(2, 5)
            return 1
        return 0


def make_session(rng, scenario):
    """Return list of dict rows (1 Hz). Each row has raw sensors + label."""
    room = rng.uniform(*ROOM_BASE)
    hum = rng.uniform(55, 75)
    mq2_base = rng.uniform(*MQ2_BASE)
    pan = room + rng.uniform(-0.5, 0.5)
    mq2 = mq2_base
    person = Person(rng)
    rows = []

    # ---- scenario timeline: list of phases (duration_s, dict) ----
    if scenario == "off_idle":                       # stove off, people come and go
        phases = [(rng.randint(600, 1500), dict(flame=0, target=None, present=None))]
    elif scenario == "boil_attended":                # boiling with someone present
        phases = [(rng.randint(900, 1800), dict(flame=1, target=100, present=True, water=True))]
    elif scenario == "fry_attended":                 # frying / stir-fry, high temp, present
        phases = [(rng.randint(600, 1500), dict(flame=1, target=rng.uniform(150, 200), present=True,
                                                 stir=True, smoke=rng.uniform(0.05, 0.25)))]
    elif scenario == "simmer_unattended":            # stable simmer, person leaves -> WATCH
        lead = rng.randint(180, 420)
        phases = [(lead, dict(flame=1, target=rng.uniform(85, 100), present=True, water=True)),
                  (rng.randint(1200, 2100), dict(flame=1, target=None, present=False, water=True))]
    elif scenario == "boildry_unattended":           # plateau, leave, water runs out -> DANGER
        lead = rng.randint(180, 420)
        boil_left = rng.randint(600, 1500)          # seconds of water left after leaving
        phases = [(lead, dict(flame=1, target=100, present=True, water=True)),
                  (boil_left, dict(flame=1, target=100, present=False, water=True)),
                  (rng.randint(240, 420), dict(flame=1, target=rng.uniform(260, 320), present=False,
                                               water=False, dry=True))]
    elif scenario == "boildry_attended":             # same rise but person is there (hard negative)
        phases = [(rng.randint(300, 600), dict(flame=1, target=100, present=True, water=True)),
                  (rng.randint(120, 200), dict(flame=1, target=rng.uniform(200, 240), present=True,
                                               water=False, dry=True)),
                  (rng.randint(300, 500), dict(flame=0, target=None, present=True))]   # they turn it off
    elif scenario == "smoke_unattended":             # frying left alone, oil starts smoking -> DANGER
        phases = [(rng.randint(180, 400), dict(flame=1, target=rng.uniform(160, 190), present=True, stir=True)),
                  (rng.randint(300, 600), dict(flame=1, target=None, present=False)),
                  (rng.randint(200, 360), dict(flame=1, target=rng.uniform(230, 270), present=False,
                                               smoke=rng.uniform(1.2, 2.5), dry=True))]
    elif scenario == "cooldown":                     # stove turned off, hot pan cooling, nobody
        pan = rng.uniform(150, 220)
        phases = [(rng.randint(900, 1500), dict(flame=0, target=None, present=False))]
    else:
        raise ValueError(scenario)

    t = 0
    last_motion = -10_000 if scenario in ("cooldown",) else 0
    for dur, ph in phases:
        target = ph.get("target")
        smoke_rate = ph.get("smoke", 0.0)
        for _ in range(dur):
            # presence
            present = ph["present"]
            if present is None:                       # off_idle: random visits
                present = (math.sin(t / rng.uniform(80, 200)) > 0.3)
            pir = person.step(present)
            if pir:
                last_motion = t
            idle_min = min((t - last_motion) / 60.0, IDLE_CAP_MIN)

            # pan temperature physics (very simplified)
            if ph["flame"]:
                tgt = target if target is not None else (rows[-1]["pan_t_true"] if rows else pan)
                if ph.get("water") and tgt >= 99:
                    tgt = 100.0
                rate = 0.008 if ph.get("water") else 0.010
                if ph.get("dry"):
                    rate = 0.006
                pan = approach(pan, tgt, rate)
                if ph.get("stir"):                      # stirring / adding food -> dips
                    if rng.random() < 0.02:
                        pan -= rng.uniform(5, 20)
            else:
                pan = approach(pan, room, 0.0025)      # cooling toward room

            # mq2: rises with smoke, slow decay to baseline
            smoke_level = smoke_rate if ph["flame"] else 0.0
            if ph.get("dry") and pan > 200:
                smoke_level = max(smoke_level, (pan - 200) / 60.0)
            mq2 = approach(mq2, mq2_base * (1 + smoke_level), 0.02)

            room = approach(room, room + rng.uniform(-0.05, 0.05) + (0.01 if ph["flame"] else 0), 1)
            rows.append(dict(
                t=t,
                pan_t_true=pan,
                pan_t=round(pan + rng.gauss(0, 0.4), 2),          # MLX90614 noise
                room_t=round(room + rng.gauss(0, 0.1), 2),
                hum=round(hum + rng.gauss(0, 0.5), 1),
                flame=int(ph["flame"]) if rng.random() > 0.01 else 1 - int(ph["flame"]),  # rare glitch
                pir=pir,
                idle_min=round(idle_min, 2),
                mq2=int(mq2 + rng.gauss(0, 6)),
                mq2_base=round(mq2_base, 1),
                phase=ph,
            ))
            t += 1

    # ---- ground-truth labels (event-based, NOT from a threshold) ----
    for i, r in enumerate(rows):
        ph = r["phase"]
        label = "SAFE"
        if ph["flame"] and not ph["present"] and ph["present"] is not None:
            if ph.get("dry") or ph.get("smoke", 0) > 1.0:
                label = "DANGER"
            elif r["idle_min"] >= IDLE_WATCH_MIN:
                label = "WATCH"
        r["label"] = label
    return rows


def add_features(rows):
    """Same derived features the gateway computes on-device (proposal 10.2)."""
    out = []
    for i, r in enumerate(rows):
        j = max(0, i - 30)
        dt_min = max((r["t"] - rows[j]["t"]) / 60.0, 1 / 60)
        slope = (r["pan_t"] - rows[j]["pan_t"]) / dt_min        # deg C per minute over 30 s
        out.append(dict(
            pan_t=r["pan_t"],
            slope=round(slope, 2),
            pan_minus_room=round(r["pan_t"] - r["room_t"], 2),
            flame=r["flame"],
            idle_min=r["idle_min"],
            mq2_ratio=round(r["mq2"] / r["mq2_base"], 3),
        ))
    return out


def write_csv(path, header, rows):
    with open(path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(header)
        w.writerows(rows)


def segments(labels, min_len):
    """contiguous runs of the same label, at least min_len seconds"""
    runs, start = [], 0
    for i in range(1, len(labels) + 1):
        if i == len(labels) or labels[i] != labels[start]:
            if i - start >= min_len:
                runs.append((labels[start], start, i))
            start = i
    return runs


SCENARIOS = {                       # relative frequency
    "off_idle": 1, "boil_attended": 2, "fry_attended": 2, "simmer_unattended": 2,
    "boildry_unattended": 3, "boildry_attended": 1, "smoke_unattended": 1, "cooldown": 1,
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seed", type=int, default=42)
    ap.add_argument("--sessions", type=int, default=80)
    ap.add_argument("--out", default=".")
    a = ap.parse_args()
    rng = random.Random(a.seed)

    for d in ("sessions", "edge_impulse/training", "edge_impulse/testing"):
        os.makedirs(os.path.join(a.out, d), exist_ok=True)

    names = [n for n, w in SCENARIOS.items() for _ in range(w)]
    plan = [names[i % len(names)] for i in range(a.sessions)]
    rng.shuffle(plan)
    test_ids = set(rng.sample(range(a.sessions), k=a.sessions // 5))   # 20% sessions held out

    stats = {}
    for sid, scen in enumerate(plan):
        rows = make_session(rng, scen)
        feats = add_features(rows)
        tag = f"s{sid:03d}_{scen}"

        write_csv(os.path.join(a.out, "sessions", tag + ".csv"),
                  ["timestamp", "pan_t", "room_t", "hum", "flame", "pir", "idle_min", "mq2", "label"],
                  [[r["t"] * 1000, r["pan_t"], r["room_t"], r["hum"], r["flame"], r["pir"],
                    r["idle_min"], r["mq2"], r["label"]] for r in rows])

        split = "testing" if sid in test_ids else "training"
        labels = [r["label"] for r in rows]
        for k, (lab, s, e) in enumerate(segments(labels, 90)):
            # Edge Impulse: label = filename text before the first dot
            fn = f"{lab}.{tag}_{k}.csv"
            write_csv(os.path.join(a.out, "edge_impulse", split, fn),
                      ["timestamp", "pan_t", "slope", "pan_minus_room", "flame", "idle_min", "mq2_ratio"],
                      [[(i - s) * 1000, f["pan_t"], f["slope"], f["pan_minus_room"], f["flame"],
                        f["idle_min"], f["mq2_ratio"]] for i, f in zip(range(s, e), feats[s:e])])
            stats.setdefault((split, lab), 0)
            stats[(split, lab)] += (e - s)

    print("seconds of data per split/label:")
    for k in sorted(stats):
        print(f"  {k[0]:9s} {k[1]:7s} {stats[k]:7d} s  ({stats[k]/60:.0f} min)")


if __name__ == "__main__":
    main()
