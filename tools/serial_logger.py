"""
Record a cooking session from the gateway's USB serial port (data collection + metrics).

1. Flash the gateway, open NO serial monitor, then run:
     python3 tools/serial_logger.py --port /dev/ttyUSB0  --name boil_dry_01
   (Windows: --port COM5;  macOS: --port /dev/cu.usbserial-xxxx)
2. The script turns the gateway's CSV log on (sends 'l') and writes one file per burner:
     ml/data/raw/<name>_node1.csv, <name>_node2.csv
3. While recording, type a note + Enter at any time (e.g. "water dry", "left kitchen").
   Notes go to <name>_notes.txt with the elapsed second -> use them to label the session.
4. Ctrl+C to stop.

Requires: pip install pyserial
"""
import argparse, csv, os, sys, threading, time

try:
    import serial
except ImportError:
    sys.exit("pip install pyserial")

COLS = ["node", "epoch", "ms", "pan_t", "room_t", "hum", "flame", "pir", "idle_min",
        "mq2", "mq2_ratio", "state", "rx", "lost", "lat_ms"]

ap = argparse.ArgumentParser()
ap.add_argument("--port", required=True)
ap.add_argument("--baud", type=int, default=115200)
ap.add_argument("--name", required=True, help="session name, e.g. boil_dry_01")
ap.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "..", "ml", "data", "raw"))
a = ap.parse_args()
os.makedirs(a.out, exist_ok=True)

ser = serial.Serial(a.port, a.baud, timeout=1)
time.sleep(2)
ser.write(b"l")                      # toggle CSV logging on
t_start = time.time()
writers, files, counts = {}, {}, {}
notes = open(os.path.join(a.out, f"{a.name}_notes.txt"), "a")


def note_reader():
    for line in sys.stdin:
        t = int(time.time() - t_start)
        notes.write(f"{t},{line.strip()}\n"); notes.flush()
        print(f"  [note @ {t}s] {line.strip()}")


threading.Thread(target=note_reader, daemon=True).start()
print("recording... type a note + Enter any time, Ctrl+C to stop", flush=True)
try:
    while True:
        line = ser.readline().decode(errors="ignore").strip()
        if not line.startswith("LOG,"):
            if line:
                print("  gw:", line, flush=True)
            continue
        parts = line.split(",")[1:]
        if len(parts) != len(COLS):
            continue
        row = dict(zip(COLS, parts))
        node = row["node"]
        if node not in writers:
            path = os.path.join(a.out, f"{a.name}_node{node}.csv")
            files[node] = open(path, "w", newline="")
            writers[node] = csv.writer(files[node])
            writers[node].writerow(["t"] + COLS[1:])
            counts[node] = 0
            print("  writing", path, flush=True)
        writers[node].writerow([counts[node]] + parts[1:])
        files[node].flush()                       # write every row, so Ctrl+C never loses data
        counts[node] += 1
        if counts[node] % 30 == 0:
            print(f"  node {node}: {counts[node]} rows ({counts[node] / 60:.1f} min), pan {row['pan_t']} C, state {row['state']}", flush=True)
except KeyboardInterrupt:
    pass
finally:
    ser.write(b"l")                  # logging off again
    for f in files.values():
        f.close()
    notes.close()
    print("saved:", {k: f"{v}s" for k, v in counts.items()})