"""Exercise the real curl transfer loop against a loopback-only TLS fixture.

Run from the repository root on Linux with libxml2, curl and openssl installed.
cc -std=gnu11 -Isource tests/host_client.c source/{fichier,range,language}.c \
    -Wl,--wrap=curl_easy_init $(pkg-config --cflags --libs libxml-2.0 libcurl) \
    -pthread -o /tmp/host_client
python3 tests/host_download.py /tmp/host_client
"""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import os
import ssl
import subprocess
import sys
import tempfile
import threading

CARD = b"""<meta name="csrf-token" content="test">
<a data-romshq-download data-video-id="42" href="https://datanodes.to/wrong">Download</a>
<a data-romshq-download data-video-id="41" href="https://datanodes.to/right">Download</a>"""
FORM = b"""<form method="post" action="/download">
<input type="hidden" name="op" value="download1">
<input type="hidden" name="id" value="right">
<input type="hidden" name="nonce" value="a&amp;b">
<button name="method_free" value="Free Download">Continue to download</button></form>"""
DATA = b"NXLoad fixture"
BIG = bytes(range(256)) * 131072
CDN = "https://cdn.datanodes.to/file"
requests = []
errors = []


class Host(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, code, body=b"", mime="text/html", **headers):
        self.send_response(code)
        self.send_header("Content-Type", mime)
        self.send_header("Content-Length", str(len(body)))
        for key, value in headers.items():
            self.send_header(key.replace("_", "-"), value)
        self.end_headers()
        self.wfile.write(body)

    def handle_request(self):
        path, host = self.path, self.headers["Host"]
        span = self.headers.get("Range")
        requests.append((self.command, host, path, span))
        if path == "/game/other":
            return self.reply(200, CARD)
        if path == "/game/test":
            return self.reply(200, CARD, Set_Cookie="card=ok; Secure; Path=/")
        if path == "/api/download/sign/41":
            assert self.command == "POST" and self.headers["X-CSRF-TOKEN"] == "test"
            assert self.headers["Cookie"] == "card=ok"
            return self.reply(200, b'{"success":true,"mode":"direct","download_url":"/d/signed"}',
                              "application/json")
        if path == "/d/signed":
            assert self.command == "GET" and not span
            if case == "card":
                return self.reply(302, Location="/game/other")
            if case == "fallback":
                return self.reply(410)
            if case == "challenge":
                return self.reply(200, b'<div class="cf-turnstile"></div><a download href="/bad">x</a>')
            if case in ("once", "small"):
                return self.reply(302, Location=CDN)
            return self.reply(302, Location="https://datanodes.to/right")
        assert "card=" not in self.headers.get("Cookie", "")
        assert "signed" not in self.headers.get("Referer", "")
        assert not self.headers.get("X-CSRF-TOKEN")
        if path == "/right":
            assert host == "datanodes.to" and not span
            return self.reply(302, Location="/download",
                              Set_Cookie="session=ok; Secure; Domain=datanodes.to; Path=/")
        if case not in ("once", "small"):
            assert self.headers.get("Cookie") == "session=ok"
        if path == "/download":
            assert not span
            if case == "foreign":
                return self.reply(200, FORM.replace(b"/download", b"https://other.net/download"))
            if case == "link":
                return self.reply(200, b'<a href="https://cdn.datanodes.to/file"> Download </a>')
            if case in ("form", "post307"):
                if self.command == "GET":
                    return self.reply(200, FORM)
                assert self.headers["Origin"] == "https://datanodes.to"
                body = self.rfile.read(int(self.headers["Content-Length"]))
                assert body == b"op=download1&id=right&nonce=a%26b&method_free=Free%20Download"
                return self.reply(307 if case == "post307" else 303, Location=CDN)
            if case == "json":
                return self.reply(200, b'{"status":"ok","url":"https://cdn.datanodes.to/file"}',
                                  "application/json")
            return self.reply(302, Location=CDN)
        assert path == "/file" and host == "cdn.datanodes.to" and self.command == "GET"
        assert not self.headers.get("Origin")
        if case == "unsupported" and span:
            return self.reply(416)
        headers = {"Content_Disposition": 'attachment; filename="test.bin"'}
        if case == "once" and sum(r[2] == path for r in requests) > 1:
            return self.reply(410)
        if case in ("parallel", "small") and span:
            data = BIG if case == "parallel" else DATA
            start, end = map(int, span.removeprefix("bytes=").split("-"))
            return self.reply(206, data[start:end+1], "application/octet-stream",
                              Content_Range=f"bytes {start}-{end}/{len(data)}", ETag='"v1"', **headers)
        return self.reply(200, DATA, "application/octet-stream", **headers)

    def do_GET(self):
        try:
            self.handle_request()
        except Exception as exc:
            errors.append(repr(exc))
            self.reply(500)

    do_POST = do_GET


def run(client, cases):
    global case
    with tempfile.TemporaryDirectory() as tmp:
        os.chdir(tmp)
        Path("romfs:").mkdir()
        cert = "romfs:/cacert.pem"
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                        "-keyout", "key", "-out", cert, "-days", "1", "-subj", "/CN=romshq.com",
                        "-addext", "subjectAltName=DNS:romshq.com,DNS:datanodes.to,DNS:cdn.datanodes.to"],
                       check=True, stderr=subprocess.DEVNULL)
        server = ThreadingHTTPServer(("127.0.0.1", 0), Host)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, "key")
        server.socket = context.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        target = Path("switch/nxload/downloads/test.bin")
        for case in cases:
            requests.clear()
            errors.clear()
            result = subprocess.run([client, f"::127.0.0.1:{server.server_port}",
                                     "https://romshq.com/game/test"], timeout=30, capture_output=True)
            blocked = case in ("challenge", "foreign", "post307")
            print(case, result.stdout.decode().strip(), len(requests), flush=True)
            assert not errors and result.returncode == int(blocked), (errors, requests[:10], result.stderr)
            if blocked:
                assert not target.exists() and all(r[2] != "/file" for r in requests)
            else:
                assert target.read_bytes() == (BIG if case == "parallel" else DATA)
                target.unlink()
        server.shutdown()
        server.server_close()


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve(), sys.argv[2:] or
        ["once", "small", "unsupported", "fallback", "card", "link", "json", "parallel", "challenge", "foreign", "form", "post307"])
