"""
Check that the root certificates in gateway/ca_certs.h can verify the cloud servers (E5).
Run on a PC with Internet:   python tools/check_tls_ca.py

For each server it tries a TLS handshake that trusts ONLY the ca_certs.h roots.
  OK      -> the gateway will verify this server (log: "OK (TLS, certificate verified)")
  FAILED  -> it prints who issued the server certificate; add that root to ca_certs.h
             or paste it into NETPIE_ROOT_CA / LINE_ROOT_CA in secrets.h
"""
import os, re, socket, ssl, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HEADER = os.path.join(HERE, "..", "gateway", "ca_certs.h")
SERVERS = [("mqtt.netpie.io", 8883), ("api.line.me", 443)]


def bundle_file():
    text = open(HEADER, encoding="utf-8").read()
    pems = re.findall(r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----", text, re.S)
    f = tempfile.NamedTemporaryFile("w", suffix=".pem", delete=False)
    f.write("\n".join(pems) + "\n")
    f.close()
    return f.name, len(pems)


def name(rdns):
    return ", ".join(f"{k}={v}" for rdn in rdns for k, v in rdn)


def check(host, port, cafile):
    ctx = ssl.create_default_context(cafile=cafile)
    try:
        with socket.create_connection((host, port), timeout=10) as s, ctx.wrap_socket(s, server_hostname=host) as t:
            cert = t.getpeercert()
            print(f"OK      {host}:{port}  issuer: {name(cert['issuer'])}")
            return True
    except ssl.SSLCertVerificationError as e:
        print(f"FAILED  {host}:{port}  {e.verify_message}")
    except OSError as e:
        print(f"ERROR   {host}:{port}  cannot connect: {e}")
        return False
    # show who issued it, using the PC's own trust store
    try:
        ctx = ssl.create_default_context()
        with socket.create_connection((host, port), timeout=10) as s, ctx.wrap_socket(s, server_hostname=host) as t:
            print(f"        issued by: {name(t.getpeercert()['issuer'])}  -> add this CA's ROOT certificate")
    except Exception as e:
        print(f"        (could not read the issuer: {e})")
    return False


if __name__ == "__main__":
    path, n = bundle_file()
    print(f"ca_certs.h: {n} root certificates")
    ok = all([check(h, p, path) for h, p in SERVERS])
    os.unlink(path)
    sys.exit(0 if ok else 1)
