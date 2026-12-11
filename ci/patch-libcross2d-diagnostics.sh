#!/usr/bin/env bash
set -euo pipefail

LIBCROSS2D_DIR="${1:-libcross2d}"
if [[ ! -d "$LIBCROSS2D_DIR/source/skeleton/libconfig" ]]; then
    echo "libcross2d submodule is missing or has an unexpected layout: $LIBCROSS2D_DIR" >&2
    exit 1
fi

python3 - "$LIBCROSS2D_DIR" <<'PY'
from pathlib import Path
import re
import sys

root = Path(sys.argv[1])

def replace_once(relative_path: str, old: str, new: str) -> None:
    path = root / relative_path
    source = path.read_text(encoding="utf-8")
    count = source.count(old)
    if count != 1:
        raise SystemExit(f"{path}: expected one patch target, found {count}")
    path.write_text(source.replace(old, new, 1), encoding="utf-8")

# Use the generated Flex header for the scanner's real function prototypes.
# The grammar header supplies YYSTYPE before scanner.h declares yylex.
scanner_includes_old = (
    '#include "wincompat.h"\n\n'
    '/* These declarations are provided to suppress compiler warnings. */\n'
    'extern int libconfig_yylex();\n'
    'extern int libconfig_yyget_lineno();'
)
scanner_includes_new = (
    '#include "wincompat.h"\n'
    '#include "grammar.h"\n'
    '#include "scanner.h"'
)
for parser in (
    "source/skeleton/libconfig/grammar.y",
    "source/skeleton/libconfig/grammar.c",
):
    replace_once(parser, scanner_includes_old, scanner_includes_new)

# Remove Bison's unused local error counter. The parser return code and
# parse_context already carry the error result; this counter is never read.
grammar_counter_edits = (
    ("#define yynerrs         libconfig_yynerrs\n", ""),
    ("    int yynerrs;\n", ""),
    ("  yynerrs = 0;\n", ""),
    ("      ++yynerrs;\n", ""),
)
grammar_c = root / "source/skeleton/libconfig/grammar.c"
source = grammar_c.read_text(encoding="utf-8")
for old, new in grammar_counter_edits:
    count = source.count(old)
    if count != 1:
        raise SystemExit(f"{grammar_c}: expected one counter fragment, found {count}: {old!r}")
    source = source.replace(old, new, 1)
grammar_c.write_text(source, encoding="utf-8")

# The top-level cross2d target compiles libconfig sources directly, so
# configure the locale feature checks and definitions on that target (the
# nested libconfig CMakeLists.txt is not used by this build).
replace_once(
    "CMakeLists.txt",
    "set(C2D_CFLAGS -Wall -Wno-narrowing -DLIBCONFIG_STATIC -D__CROSS2D__)",
    """set(C2D_CFLAGS -Wall -DLIBCONFIG_STATIC -D__CROSS2D__)
if (PLATFORM_LINUX OR PLATFORM_ANDROID)
    include(CheckSymbolExists)
    set(_libconfig_saved_required_definitions "${CMAKE_REQUIRED_DEFINITIONS}")
    list(APPEND CMAKE_REQUIRED_DEFINITIONS -D_GNU_SOURCE)
    check_symbol_exists(uselocale "locale.h" HAVE_USELOCALE)
    check_symbol_exists(newlocale "locale.h" HAVE_NEWLOCALE)
    check_symbol_exists(freelocale "locale.h" HAVE_FREELOCALE)
    set(CMAKE_REQUIRED_DEFINITIONS "${_libconfig_saved_required_definitions}")
    unset(_libconfig_saved_required_definitions)

    list(APPEND C2D_CFLAGS -D_GNU_SOURCE)
    if (HAVE_USELOCALE)
        list(APPEND C2D_CFLAGS -DHAVE_USELOCALE)
    endif ()
    if (HAVE_NEWLOCALE)
        list(APPEND C2D_CFLAGS -DHAVE_NEWLOCALE)
    endif ()
    if (HAVE_FREELOCALE)
        list(APPEND C2D_CFLAGS -DHAVE_FREELOCALE)
    endif ()
endif ()"""
)
# The PS4 source should be compiled with the same diagnostics enabled too.
replace_once(
    "CMakeLists.txt",
    "list(APPEND C2D_CFLAGS -D__PSP4__ -DNO_KEYBOARD -Wno-writable-strings)",
    "list(APPEND C2D_CFLAGS -D__PSP4__ -DNO_KEYBOARD)",
)
# newlocale() takes an LC_*_MASK bitmask, not the LC_* category number.
replace_once(
    "source/skeleton/libconfig/libconfig.c",
    'newlocale(LC_NUMERIC, "C", NULL)',
    'newlocale(LC_NUMERIC_MASK, "C", NULL)',
)


# PS4 precompiled shader blobs contain arbitrary binary bytes. Keep them in
# unsigned-char arrays and expose a dedicated GLShader overload for binary
# data, rather than relying on -Wno-narrowing for char initializers.
shader_dir = root / "source/platforms/ps4/shaders"
shader_sources = sorted(shader_dir.glob("*.cpp"))
if not shader_sources:
    raise SystemExit(f"No PS4 shader sources found under {shader_dir}")
for path in shader_sources:
    source = path.read_text(encoding="utf-8")
    source, changed = re.subn(
        r"(?m)^const char (c2d_[A-Za-z0-9_]+)\[",
        r"const unsigned char \1[",
        source,
    )
    if changed != 1:
        raise SystemExit(f"{path}: expected one embedded shader byte array, found {changed}")
    path.write_text(source, encoding="utf-8")

shader_header = root / "source/platforms/ps4/shaders/ps4_shaders.h"
source = shader_header.read_text(encoding="utf-8")
source, changed = re.subn(
    r"(?m)^extern const char (c2d_[A-Za-z0-9_]+)\[\];",
    r"extern const unsigned char \1[];",
    source,
)
if changed != len(shader_sources):
    raise SystemExit(
        f"{shader_header}: expected {len(shader_sources)} shader declarations, found {changed}"
    )
shader_header.write_text(source, encoding="utf-8")

replace_once(
    "include/cross2d/platforms/gl2/gl_shaders.h",
    """        GLShader(const std::string &name, const char *vertex, const char *fragment,
                 int vertexSize = 0, int fragmentSize = 0, const std::string &version = "100");""",
    """        GLShader(const std::string &name, const char *vertex, const char *fragment,
                 int vertexSize = 0, int fragmentSize = 0, const std::string &version = "100");

        GLShader(const std::string &name, const unsigned char *vertex, const unsigned char *fragment,
                 int vertexSize, int fragmentSize, const std::string &version = "100");""",
)
replace_once(
    "source/platforms/gl2/gl_shaders.cpp",
    """GLShader::GLShader(const std::string &n, const char *vertex, const char *fragment,
                   int vertexSize, int fragmentSize, const std::string &version)""",
    """GLShader::GLShader(const std::string &n, const unsigned char *vertex, const unsigned char *fragment,
                   int vertexSize, int fragmentSize, const std::string &version)
    : GLShader(n, reinterpret_cast<const char *>(vertex), reinterpret_cast<const char *>(fragment),
               vertexSize, fragmentSize, version) {}

GLShader::GLShader(const std::string &n, const char *vertex, const char *fragment,
                   int vertexSize, int fragmentSize, const std::string &version)""",
)

# size() is size_t on every target; %zu is the matching portable format.
replace_once(
    "source/skeleton/sfml/BMFont.cpp",
    'loaded %lu chars (size:',
    'loaded %zu chars (size:',
)
replace_once(
    "source/skeleton/sfml/BMFont.cpp",
    "                                bmfChar.width,\n                                bmfChar.height\n",
    "                                static_cast<float>(bmfChar.width),\n                                static_cast<float>(bmfChar.height)\n",
)
replace_once(
    "source/skeleton/sfml/RectangleShape.cpp",
    """return {m_radius * std::cos(deltaAngle * (float) (index - centerIndex) * pi / 180) + center.x,
                -m_radius * std::sin(deltaAngle * (float) (index - centerIndex) * pi / 180) + center.y};""",
    """return {static_cast<float>(m_radius * std::cos(deltaAngle * (float) (index - centerIndex) * pi / 180) + center.x),
                static_cast<float>(-m_radius * std::sin(deltaAngle * (float) (index - centerIndex) * pi / 180) + center.y)};""",
)
PY
