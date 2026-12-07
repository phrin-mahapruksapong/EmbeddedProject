"""
Compute test metrics from logged runs (tools/serial_logger.py output).

  python3 tools/metrics_report.py ml/data/raw/uptime24h_node1.csv [more files ...]

Per file:
  - duration and UPTIME: seconds with data vs. wall-clock span (gaps > 2 s = missing data)
  - PACKET DELIVERY RATE node -> gateway: rx / (rx + lost) at the end of the run
  - LATENCY packet-arrival -> decision (lat_ms): mean / min / max / p95
  - time spent in each AI state
Repeat runs and pass all files to get mean and min/max across runs (rubric: "repeated, with variation").
"""
import csv, statistics, sys


def report(path):
    rows = list(csv.DictReader(open(path)))
    if not rows:
        return None
    ms = [int(r["ms"]) for r in rows]
    span_s = (ms[-1] - ms[0]) / 1000 + 1
    gaps = sum(max(0, (b - a) / 1000 - 1) for a, b in zip(ms, ms[1:]) if b - a > 2000)
    uptime = 100 * (1 - gaps / span_s)
    rx, lost = int(rows[-1]["rx"]) - int(rows[0]["rx"]), int(rows[-1]["lost"]) - int(rows[0]["lost"])
    pdr = 100 * rx / (rx + lost) if rx + lost else float("nan")
    lat = sorted(int(r["lat_ms"]) for r in rows if r["state"] in ("SAFE", "WATCH", "DANGER"))
    states = {s: sum(r["state"] == s for r in rows) for s in ("WARMUP", "SAFE", "WATCH", "DANGER")}
    out = dict(file=path, hours=span_s / 3600, uptime=uptime, pdr=pdr,
               lat_mean=statistics.mean(lat) if lat else float("nan"),
               lat_min=lat[0] if lat else float("nan"), lat_max=lat[-1] if lat else float("nan"),
               lat_p95=lat[int(0.95 * (len(lat) - 1))] if lat else float("nan"))
    print(f"\n{path}\n  duration {out['hours']:.2f} h | uptime {uptime:.2f}% (missing {gaps:.0f} s)"
          f"\n  packet delivery {pdr:.2f}% (rx {rx}, lost {lost})"
          f"\n  latency ms: mean {out['lat_mean']:.1f}  min {out['lat_min']}  max {out['lat_max']}  p95 {out['lat_p95']}"
          f"\n  states (s): {states}")
    return out


res = [r for r in (report(p) for p in sys.argv[1:]) if r]
if len(res) > 1:
    print("\nAcross runs (mean [min, max]):")
    for k in ("uptime", "pdr", "lat_mean", "lat_max"):
        v = [r[k] for r in res]
        print(f"  {k:9s} {statistics.mean(v):8.2f}  [{min(v):.2f}, {max(v):.2f}]")
