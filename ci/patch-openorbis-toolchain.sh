#!/usr/bin/env bash
set -euo pipefail

toolchain="${OPENORBIS:?OPENORBIS must point to the installed OpenOrbis SDK}/cmake/ps4.cmake"
if [[ ! -f "$toolchain" ]]; then
    echo "OpenOrbis CMake toolchain not found: $toolchain" >&2
    exit 1
fi

# OpenOrbis' bundled libc++ is a target system header. The upstream toolchain
# currently adds it with -I, while leaving host C++ include search enabled.
# Use only the SDK's C++ headers and classify them as system headers; this
# avoids host-header leakage and diagnostics about libc++'s reserved internals.
sudo python3 - "$toolchain" <<'PY'
from pathlib import Path
import sys

path = Path(sys.argv[1])
text = path.read_text(encoding="utf-8")
old = 'set(CMAKE_CXX_FLAGS_INIT "${CMAKE_C_FLAGS_INIT} -I${OPENORBIS}/include/c++/v1")'
new = 'set(CMAKE_CXX_FLAGS_INIT "${CMAKE_C_FLAGS_INIT} -nostdinc++ -isystem ${OPENORBIS}/include/c++/v1")'

if text.count(new) == 1:
    print("OpenOrbis C++ system include path is already patched")
elif text.count(old) == 1:
    path.write_text(text.replace(old, new, 1), encoding="utf-8")
    print("Patched OpenOrbis C++ system include path")
else:
    raise SystemExit("Unexpected OpenOrbis C++ include configuration; refusing an unsafe edit")
PY

# The SDK's libc++ <cmath> expects the C math declarations to be available.
# CircleShape.cpp uses <cmath> directly, so include the C standard header before it
# rather than relying on leaked host C++ headers.
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
circle_shape="$root/libcross2d/source/skeleton/sfml/CircleShape.cpp"
if [[ -f "$circle_shape" ]]; then
    sudo python3 - "$circle_shape" <<'PY'
from pathlib import Path
import sys

path = Path(sys.argv[1])
text = path.read_text(encoding="utf-8")
old = "#include <cmath>"
new = "#include <stdlib.h>\n#include <cmath>"

if new in text:
    print("CircleShape already includes stdlib.h before cmath")
elif text.count(old) == 1:
    path.write_text(text.replace(old, new, 1), encoding="utf-8")
    print("Added the direct C math declarations required by the OpenOrbis libc++ cmath header")
else:
    raise SystemExit("Unexpected CircleShape include block; refusing an unsafe edit")
PY
fi
