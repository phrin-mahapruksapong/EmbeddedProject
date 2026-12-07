"""
Send one LINE push message from the PC to check the token and user ID before using them on the gateway.

  python3 tools/line_test.py "ทดสอบระบบปิดเตา"

Reads LINE_CHANNEL_TOKEN and LINE_TO from tools/secrets.env (git-ignored) or the environment.
HTTP 200 = sent, 401 = bad token, 400 = bad user ID / not a friend of the OA, 429 = monthly quota used up.
"""
import json, os, sys, urllib.request, urllib.error

env = {}
p = os.path.join(os.path.dirname(__file__), "secrets.env")
if os.path.exists(p):
    for line in open(p):
        if "=" in line and not line.lstrip().startswith("#"):
            k, v = line.strip().split("=", 1)
            env[k.strip()] = v.strip().strip('"')
env.update(os.environ)
token, to = env.get("LINE_CHANNEL_TOKEN"), env.get("LINE_TO")
if not token or not to:
    sys.exit("set LINE_CHANNEL_TOKEN and LINE_TO in tools/secrets.env")

text = sys.argv[1] if len(sys.argv) > 1 else "Stove Guard: LINE test OK"
req = urllib.request.Request(
    "https://api.line.me/v2/bot/message/push",
    data=json.dumps({"to": to, "messages": [{"type": "text", "text": text}]}).encode(),
    headers={"Content-Type": "application/json", "Authorization": f"Bearer {token}"})
try:
    with urllib.request.urlopen(req) as r:
        print("HTTP", r.status, "- message sent")
except urllib.error.HTTPError as e:
    print("HTTP", e.code, e.read().decode())
