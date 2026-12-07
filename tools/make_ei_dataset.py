"""
Convert labelled sessions into Edge Impulse upload files (alternative to the built-in model).

  python3 tools/make_ei_dataset.py ml/data/sessions --out ml/edge_impulse

-> ml/edge_impulse/training/<LABEL>.<session>_<k>.csv  and  .../testing/...
   timestamp(ms) + the 6 per-second features the gateway feeds the model.
   20% of SESSIONS go to testing (never split one session across both).

Edge Impulse: Data acquisition > Upload > choose the folder, label = "infer from filename".
Impulse: window 90000 ms, stride 5000 ms, 1 Hz, Flatten + Classification.
Deploy as Arduino library, name the project "stove_guard" so the header is
<stove_guard_inferencing.h>; the gateway then uses it automatically (gateway/ai.h).
"""
import argparse, csv, glob, os, random, sys
sys.path.insert(0, os.path.dirname(__file__))
from stoveguard_features import per_second_features, read_session, AXES, WINDOW

ap = argparse.ArgumentParser()
ap.add_argument("sessions_dir")
ap.add_argument("--out", default="ml/edge_impulse")
ap.add_argument("--seed", type=int, default=7)
a = ap.parse_args()

files = sorted(glob.glob(os.path.join(a.sessions_dir, "*.csv")))
test = set(random.Random(a.seed).sample(files, max(1, len(files) // 5)))
for split in ("training", "testing"):
    os.makedirs(os.path.join(a.out, split), exist_ok=True)

n = 0
for f in files:
    rows = read_session(f)
    feats = per_second_features(rows)
    labels = [r["label"] for r in rows]
    tag = os.path.splitext(os.path.basename(f))[0].replace(".", "_")
    start, k = 0, 0
    for i in range(1, len(rows) + 1):
        if i == len(rows) or labels[i] != labels[start]:
            if i - start >= WINDOW:
                split = "testing" if f in test else "training"
                path = os.path.join(a.out, split, f"{labels[start]}.{tag}_{k}.csv")
                with open(path, "w", newline="") as g:
                    w = csv.writer(g)
                    w.writerow(["timestamp"] + AXES)
                    for j in range(start, i):
                        w.writerow([(j - start) * 1000] + [round(v, 4) for v in feats[j]])
                k += 1; n += 1
            start = i
print(f"wrote {n} files to {a.out} ({len(test)} of {len(files)} sessions in testing)")
