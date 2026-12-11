#!/usr/bin/env bash
set -euo pipefail

LIBSMB2_DIR="${1:-libsmb2}"
CMAKE_FILE="$LIBSMB2_DIR/CMakeLists.txt"
if [[ ! -f "$CMAKE_FILE" ]]; then
    echo "libsmb2 CMakeLists.txt not found: $CMAKE_FILE" >&2
    exit 1
fi

python3 - "$CMAKE_FILE" <<'PY'
from pathlib import Path
import re
import sys

path = Path(sys.argv[1])
source = path.read_text(encoding="utf-8")
pattern = re.compile(
    r"(?m)^([ \t]*cmake_minimum_required\(VERSION[ \t]+)([0-9]+(?:\.[0-9]+)*)([ \t]*\).*)$"
)
found = 0
updated = 0

def bump(match: re.Match[str]) -> str:
    global found, updated
    found += 1
    version = tuple(int(part) for part in match.group(2).split("."))
    if version < (3, 5):
        updated += 1
        return f"{match.group(1)}3.5{match.group(3)}"
    if version < (3, 10):
        updated += 1
        return f"{match.group(1)}3.10{match.group(3)}"
    return match.group(0)

result = pattern.sub(bump, source)
if not found:
    raise SystemExit(f"{path}: no cmake_minimum_required(VERSION ...) declarations found")
if updated:
    path.write_text(result, encoding="utf-8")
    print(f"{path}: raised {updated} deprecated CMake minimum version(s) to 3.10")
else:
    print(f"{path}: all CMake minimum versions are already 3.10 or newer")
PY
