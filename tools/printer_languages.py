#!/usr/bin/env python3
"""Read IEEE 1284 command set from either print server, including older firmware."""
import argparse
import getpass
import json
import re
import urllib.request
import urllib.error
import base64

def parse_commands(device_id):
    values = []
    for field in device_id.split(";"):
        key, sep, value = field.partition(":")
        if sep and key.strip().upper() in ("CMD", "COMMAND SET", "COMMANDSET"):
            values.extend(token.strip() for token in value.split(",") if token.strip())
    return values

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", help="ESP32 IP address or hostname")
    parser.add_argument("--auth", action="store_true", help="Prompt for the portal password (admin)")
    args = parser.parse_args()
    req = urllib.request.Request("http://" + args.host + "/api/status")
    if args.auth:
        password = getpass.getpass("Portal password: ")
        req.add_header("Authorization", "Basic " + base64.b64encode(("admin:"+password).encode()).decode())
    try:
        # Use the local LAN directly; do not send the portal request through a proxy.
        opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        with opener.open(req, timeout=10) as response:
            data = json.load(response)
    except (OSError, ValueError) as err:
        parser.exit(1, f"Could not read printer status: {err}\n")
    printer = data.get("printer", data)
    device_id = printer.get("deviceId") or ""
    commands = parse_commands(device_id)
    keys = {re.sub(r"[\s_-]", "", token.upper()) for token in commands}
    pcl5 = bool(keys & {"PCL5", "PCL5E", "PCL5C"})
    xl = bool(keys & {"PCLXL", "PCL6", "PCL6XL"})
    ps = bool(keys & {"PS", "PS2", "PS3", "POSTSCRIPT", "POSTSCRIPT2", "POSTSCRIPT3", "BRSCRIPT3"})
    print("Printer:", printer.get("product") or printer.get("model") or "unknown")
    print("IEEE 1284:", device_id or "unknown")
    print("Declared commands:", ", ".join(commands) or "unknown")
    print("PCL 5:", "declared" if pcl5 else "version unspecified (PCL)" if "PCL" in keys else "not declared" if commands else "unknown")
    for title, flag in [("PCL XL / PCL 6", xl), ("PostScript", ps)]:
        print(title + ":", "declared" if flag else "not declared" if commands else "unknown")
    print("Reported capabilities only; actual language compatibility requires a physical print test.")

if __name__ == "__main__":
    main()
