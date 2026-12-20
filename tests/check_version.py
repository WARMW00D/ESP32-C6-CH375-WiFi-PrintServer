"""Validate current release metadata and avoid hardcoded sketch header versions."""
import json
import re
from pathlib import Path

root = Path(__file__).resolve().parents[1]
version = (root / "VERSION.txt").read_text().strip().lstrip("V")
header = (root / "FirmwareVersion.h").read_text()
assert re.search(r'^#define PRINTSERVER_VERSION "([^"]+)"', header, re.M).group(1) == version
assert json.loads((root / "BUILD_INFO.json").read_text())["version"].lstrip("V") == version
assert version in (root / "START_HERE.txt").read_text().splitlines()[0]
sketch = next(root.glob("*.ino"))
intro = "\n".join(sketch.read_text().splitlines()[:8])
assert "FirmwareVersion.h" in intro
assert not re.search(r"\bV?\d+\.\d+\.\d+\b", intro), "Hardcoded version in sketch header"
dashboard = root / "DashboardHtml.h"
if not dashboard.exists():
    dashboard = sketch
assert ')HTML" PRINTSERVER_VERSION R"HTML(' in dashboard.read_text()
for name in ("README.md", "README_ru.md"):
    assert version in "\n".join((root / name).read_text().splitlines()[:25]), name
print("Portal and release metadata version:", version)
