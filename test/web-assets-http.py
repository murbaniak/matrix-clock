"""Read-only HTTP integration checks against normal Wokwi Basic on localhost."""

import argparse
import base64
import getpass
import gzip
import http.client
import os
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
ASSETS = (("/", "index.html", "text/html; charset=utf-8"),
          ("/web/styles.css", "styles.css", "text/css; charset=utf-8"),
          ("/web/app.js", "app.js", "text/javascript; charset=utf-8"))


def check(port, password, invalid_assets=False):
    auth = "Basic " + base64.b64encode(("admin:" + password).encode("ascii")).decode("ascii")

    def get(path, encoding=None, authenticated=True, method="GET", content_type=None):
        connection = http.client.HTTPConnection("localhost", port, timeout=10)
        try:
            connection.putrequest(method, path, skip_accept_encoding=True)
            if authenticated:
                connection.putheader("Authorization", auth)
            if encoding is not None:
                connection.putheader("Accept-Encoding", encoding)
            if content_type:
                connection.putheader("Content-Type", content_type)
            connection.putheader("Connection", "close")
            connection.endheaders()
            try:
                response = connection.getresponse()
            except TimeoutError as error:
                raise RuntimeError(f"No response for {path}, Accept-Encoding={encoding!r}") from error
            return response.status, dict((k.lower(), v) for k, v in response.getheaders()), response.read()
        finally:
            connection.close()

    status, headers, _ = get("/", "identity", authenticated=False)
    assert status == 401 and headers["www-authenticate"].startswith("Basic "), (status, headers)

    if invalid_assets:
        # Fixture: isolated LittleFS image with missing CSS and empty JavaScript.
        for route, expected in (("/web/styles.css", 404), ("/web/app.js", 500)):
            status, headers, _ = get(route, "gzip")
            assert status == expected and "content-encoding" not in headers, (route, status, headers)
        print("Wokwi Basic HTTP checks passed for missing and unreadable isolated assets.")
        return

    for method, suffix in (("GET", ""), ("POST", "/scan"), ("POST", "/connect")):
        assert get("/api/v1/system/network" + suffix, authenticated=False, method=method)[0] == 401
    assert get("/api/v1/system/network")[0] == 200
    assert get("/api/v1/system/network/connect", method="POST",
               content_type="application/octet-stream")[0] == 400

    for route, name, media_type in ASSETS:
        status, headers, body = get(route, "gzip")
        assert status == 200, (route, status)
        assert headers["content-type"] == media_type, (route, headers)
        assert headers["content-encoding"] == "gzip" and headers["vary"] == "Accept-Encoding"
        assert headers["cache-control"] == "no-store" and headers["x-content-type-options"] == "nosniff"
        assert gzip.decompress(body) == (ROOT / "data_wokwi" / "web" / name).read_bytes(), route

    for encoding in (None, "br, GZiP;q=0.5", "*;q=0.4", "gzip;q=1,*;q=0"):
        status, headers, _ = get("/", encoding)
        assert status == 200 and headers["content-encoding"] == "gzip", (encoding, status)
    for encoding in ("identity", "gzip;q=0, *;q=1", "br"):
        status, headers, body = get("/", encoding)
        assert status == 406 and "content-encoding" not in headers and body, (encoding, status)
        assert headers["vary"] == "Accept-Encoding" and headers["cache-control"] == "no-store"
    for encoding in ("*;q=0", "gzip;q=0, identity;q=0"):
        status, headers, body = get("/", encoding)
        assert status == 406 and not body and "content-encoding" not in headers, (encoding, status)
    assert get("/", "gzip," + "a" * 129)[0] == 400
    assert get("/web/app.js.gz", "gzip")[0] == 404
    status, headers, _ = get("/api/v1/config", "gzip")
    assert status == 200 and "content-encoding" not in headers
    status, headers, body = get("/", "")
    assert status == 406 and "content-encoding" not in headers and body, status
    print("Wokwi Basic HTTP checks passed: authentication, headers, exact assets, negotiation and REST isolation.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8180)
    parser.add_argument("--invalid-assets", action="store_true",
                        help="require the isolated missing-CSS, zero-byte-JavaScript fixture")
    args = parser.parse_args()
    check(args.port, os.environ.get("MATRIX_CLOCK_ADMIN_PASSWORD") or getpass.getpass("Wokwi admin password: "),
          args.invalid_assets)
