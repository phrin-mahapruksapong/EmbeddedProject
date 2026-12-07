"""
Feature code shared by the Python tools.  MUST match gateway/features.h exactly,
otherwise the model sees different numbers on the ESP32 than in training.

Per second (per burner), 6 axes:
  pan_t           pan temperature (deg C)
  slope           (pan_t[now] - pan_t[30 s ago]) / minutes  -> deg C per minute
  pan_minus_room  pan_t - room_t (DHT22)
  flame           0/1
  idle_min        minutes since the PIR last saw motion, capped at 30
  mq2_ratio       MQ-2 raw / clean-air baseline

Window = last 90 seconds.  Per axis we take 5 statistics:
  mean, min, max, std (population), delta (last - first)
-> 6 x 5 = 30 numbers, then standardised with the training mean/std.
"""
import csv, math

AXES = ["pan_t", "slope", "pan_minus_room", "flame", "idle_min", "mq2_ratio"]
STATS = ["mean", "min", "max", "std", "delta"]
WINDOW = 90
SLOPE_LAG = 30
IDLE_CAP_MIN = 30.0
CLASSES = ["SAFE", "WATCH", "DANGER"]


def per_second_features(rows, mq2_base=None):
    """rows: list of dicts with pan_t, room_t, flame, idle_min (or pir), mq2.
    Returns list of 6-float lists (one per second)."""
    if mq2_base is None:
        # clean-air baseline = median of the first 60 s (the gateway does the same at boot)
        first = sorted(float(r["mq2"]) for r in rows[:60])
        mq2_base = first[len(first) // 2] if first else 1.0
    out = []
    for i, r in enumerate(rows):
        j = max(0, i - SLOPE_LAG)
        dt_min = max((i - j) / 60.0, 1 / 60.0)
        pan = float(r["pan_t"])
        slope = (pan - float(rows[j]["pan_t"])) / dt_min
        out.append([
            pan,
            slope,
            pan - float(r["room_t"]),
            float(r["flame"]),
            min(float(r["idle_min"]), IDLE_CAP_MIN),
            float(r["mq2_ratio"]) if r.get("mq2_ratio") not in (None, "") else float(r["mq2"]) / mq2_base,
        ])
    return out


def window_stats(window):
    """window: list of WINDOW rows of 6 floats -> 30 floats (axis-major: axis0 stats, axis1 stats, ...)"""
    n = len(window)
    feats = []
    for a in range(len(AXES)):
        col = [w[a] for w in window]
        mean = sum(col) / n
        var = sum((x - mean) ** 2 for x in col) / n
        feats += [mean, min(col), max(col), math.sqrt(var), col[-1] - col[0]]
    return feats


def read_session(path):
    with open(path) as f:
        return list(csv.DictReader(f))
