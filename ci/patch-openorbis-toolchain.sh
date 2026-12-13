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


# OpenOrbis libc++'s cmath imports ::abs after including math.h, but the
# integer abs declaration is provided by stdlib.h. Include it in cmath itself
# so direct and transitive consumers (including GLM) see the required declaration.
cmath_header="$OPENORBIS/include/c++/v1/cmath"
sudo python3 - "$cmath_header" <<'PY'
from pathlib import Path
import sys

path = Path(sys.argv[1])
if not path.is_file():
    raise SystemExit(f"OpenOrbis libc++ cmath header not found: {path}")

text = path.read_text(encoding="utf-8")
old = "#include <math.h>"
new = "#include <stdlib.h>\n#include <math.h>"

if new in text:
    print("OpenOrbis libc++ cmath already includes stdlib.h before math.h")
elif text.count(old) == 1:
    path.write_text(text.replace(old, new, 1), encoding="utf-8")
    print("Patched OpenOrbis libc++ cmath to include the declaration of global abs")
else:
    raise SystemExit("Unexpected OpenOrbis libc++ cmath include block; refusing an unsafe edit")
PY
