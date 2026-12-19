"""Validate the visible portal version against release metadata."""
from pathlib import Path
import re
root = Path(__file__).resolve().parents[1]
version = (root / "VERSION.txt").read_text().strip().lstrip("V")
header = (root / "FirmwareVersion.h").read_text()
assert re.search(r'^#define PRINTSERVER_VERSION "([^"]+)"', header, re.M).group(1) == version
dashboard = root / "DashboardHtml.h"
if not dashboard.exists():
    dashboard = next(root.glob("*.ino"))
assert ')HTML" PRINTSERVER_VERSION R"HTML(' in dashboard.read_text()
print("Portal version:", version)
