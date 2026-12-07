"""
Add ground-truth labels to a recorded session.

Labels come from what HAPPENED (your notes), not from a temperature threshold:
  SAFE    someone present, or stove off, or normal cooking
  WATCH   stove on, nobody in the kitchen for 10+ minutes, pot still normal
  DANGER  nobody present AND the pot is boiling dry / smoking (from the start of the steep rise)

Write a small label file next to the raw CSV, one range per line (seconds, end exclusive):
     # boil_dry_01_node1.labels
     0,900,SAFE
     900,1500,WATCH
     1500,1780,DANGER
Seconds not covered get --default (SAFE).

  python3 tools/label_session.py ml/data/raw/boil_dry_01_node1.csv ml/data/raw/boil_dry_01_node1.labels
-> ml/data/sessions/boil_dry_01_node1.csv   (input for train_starter_model.py / make_ei_dataset.py)
"""
import argparse, csv, os

ap = argparse.ArgumentParser()
ap.add_argument("raw_csv")
ap.add_argument("labels")
ap.add_argument("--default", default="SAFE")
ap.add_argument("--out_dir", default=os.path.join(os.path.dirname(__file__), "..", "ml", "data", "sessions"))
a = ap.parse_args()

ranges = []
for line in open(a.labels):
    line = line.split("#")[0].strip()
    if not line:
        continue
    s, e, lab = [x.strip() for x in line.split(",")]
    assert lab in ("SAFE", "WATCH", "DANGER"), f"bad label {lab}"
    ranges.append((int(s), int(e), lab))

rows = list(csv.DictReader(open(a.raw_csv)))
# Label by elapsed TIME, not by row number: if the log misses some seconds (node offline,
# USB hiccup) row numbers drift away from the note times. serial_logger.py writes the
# gateway's millis() in "ms" (mock sessions use "timestamp"); fall back to the row index.
tcol = next((c for c in ("ms", "timestamp") if rows and c in rows[0]), None)
t0 = int(float(rows[0][tcol])) if tcol else 0
for i, r in enumerate(rows):
    sec = (int(float(r[tcol])) - t0) // 1000 if tcol else i
    r["label"] = a.default
    for s, e, lab in ranges:
        if s <= sec < e:
            r["label"] = lab

os.makedirs(a.out_dir, exist_ok=True)
out = os.path.join(a.out_dir, os.path.basename(a.raw_csv))
with open(out, "w", newline="") as f:
    w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
    w.writeheader()
    w.writerows(rows)
counts = {l: sum(r["label"] == l for r in rows) for l in ("SAFE", "WATCH", "DANGER")}
print(f"wrote {out}: {len(rows)} s  {counts}")
