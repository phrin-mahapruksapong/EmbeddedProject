"""Compare C++ (gateway/ai.h, built on the PC) with the Python features + model.
   python3 tests/compare_with_python.py <c_output.csv> <session.csv>"""
import sys, os, re, numpy as np
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
from stoveguard_features import per_second_features, window_stats, read_session, WINDOW

def load_header(path):
    txt = open(path).read()
    arr = {m.group(1): np.array([float(v.strip().rstrip("f")) for v in m.group(2).split(",")])
           for m in re.finditer(r"static const float (\w+)\[\d+\] = \{([^}]*)\}", txt)}
    nh = int(re.search(r"#define MODEL_N_HIDDEN (\d+)", txt).group(1))
    return arr, nh

arr, nh = load_header(os.path.join(os.path.dirname(__file__), "..", "gateway", "model_weights.h"))
W1 = arr["MODEL_W1"].reshape(-1, nh); W2 = arr["MODEL_W2"].reshape(nh, 3)
def predict(x):
    xn = (np.array(x) - arr["MODEL_MU"]) / arr["MODEL_SD"]
    h = np.maximum(0, xn @ W1 + arr["MODEL_B1"]); o = h @ W2 + arr["MODEL_B2"]
    e = np.exp(o - o.max()); return e / e.sum()

c = {int(l.split(",")[0]): np.array([float(v) for v in l.split(",")[1:]]) for l in open(sys.argv[1]) if l.strip()}
rows = read_session(sys.argv[2]); ps = per_second_features(rows)
worst = 0
for end, pc in c.items():
    pp = predict(window_stats(ps[end - WINDOW:end]))
    worst = max(worst, np.abs(pp - pc).max())
print(f"windows compared: {len(c)}  max |C - Python| = {worst:.2e}  -> {'PASS' if worst < 1e-3 else 'FAIL'}")
sys.exit(0 if worst < 1e-3 else 1)
