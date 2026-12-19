#!/usr/bin/env python3
"""Read-only supplies diagnostic (manual USB query; can wake a printer)."""
import argparse
import base64
import json
import urllib.request
from urllib.parse import urlparse
import getpass

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("board", help="Board IP or http://BOARD_IP")
    p.add_argument("--auth", action="store_true", help="Prompt for portal credentials")
    p.add_argument("--cached", action="store_true", help="Read cache only; no USB query")
    args = p.parse_args()
    base = args.board if "://" in args.board else "http://" + args.board
    base = base.rstrip("/")
    parts = urlparse(base)
    if parts.scheme != "http" or not parts.hostname or parts.path not in ("", "/"):
        p.error("Expected the printer-server HTTP IP or hostname")
    headers = {}
    if args.auth:
        user = input("Portal user: ")
        password = getpass.getpass("Portal password: ")
        headers["Authorization"] = "Basic " + base64.b64encode(f"{user}:{password}".encode()).decode()
    if not args.cached:
        req = urllib.request.Request(base + "/supplies-refresh", data=b"", headers=headers, method="POST")
        with urllib.request.urlopen(req, timeout=25) as response:
            response.read()
    with urllib.request.urlopen(urllib.request.Request(base + "/api/supplies", headers=headers), timeout=10) as response:
        result = json.load(response)
    print(json.dumps(result, indent=2, ensure_ascii=False))
if __name__ == "__main__":
    main()
