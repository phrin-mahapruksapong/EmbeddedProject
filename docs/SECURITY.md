# Security (E5)

## What is protected
* Gateway → NETPIE: MQTT over **TLS** (port 8883) with device credentials (Client ID / Token / Secret).
* Gateway → LINE: HTTPS with a bearer token.
* OTA updates need `OTA_PASSWORD`.
* No secret is in the repository: `gateway/secrets.h` and `tools/secrets.env` are in `.gitignore`.
  If a secret is ever committed, rotate it (new token) – deleting the file does not remove it from Git history.

## Verifying the server (since v1.3.6)
The gateway verifies the NETPIE and LINE server certificates against the public root CAs in
`gateway/ca_certs.h` (Let's Encrypt, DigiCert, GlobalSign, Sectigo/USERTrust, Amazon, Google,
GoDaddy/Starfield). Boot log:

```
[mqtt] TLS with server certificate verification (ca_certs.h bundle)
[mqtt] connecting to NETPIE ... OK (TLS, certificate verified)
```

Check from a PC that these roots cover both servers: `python tools/check_tls_ca.py`.
If a server is not covered, the script prints its issuer; add that root to `ca_certs.h`, or paste it
into `NETPIE_ROOT_CA` / `LINE_ROOT_CA` in `secrets.h` (that overrides the bundle).

If the certificate check fails 3 times, the gateway falls back to unverified TLS so the demo keeps
running, and logs `WARNING: falling back to TLS WITHOUT verification`. Set `TLS_FALLBACK_INSECURE 0`
in `config.h` to forbid that.

## What to show in Q&A
* `cloud.h` `mqttBegin()` → `setCACert(ca_certs.h)` + port 8883 + credentials; boot log `certificate verified`.
* The repo has no `secrets.h`; `secrets.example.h` only has placeholders.
* ESP-NOW between node and gateway is not encrypted in this version (only temperatures);
  ESP-NOW supports encryption with a PMK/LMK if required.
