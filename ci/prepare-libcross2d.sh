#!/usr/bin/env bash
set -euo pipefail

readonly LIBCROSS2D_REPOSITORY="https://github.com/freetushkan/libcross2d.git"
readonly LIBCROSS2D_REVISION="c32142b7aca85eaee7dbffc9e63b4ba26291f52d"

ROOT_TMP="${RUNNER_TEMP:-/tmp}"
DEST="${LIBCROSS2D_SOURCE_DIR:-$ROOT_TMP/pplay-libcross2d}"

mkdir -p "$(dirname "$DEST")"
if [[ -e "$DEST" && ! -d "$DEST/.git" ]]; then
    echo "libcross2d destination exists but is not a Git checkout: $DEST" >&2
    exit 1
fi
if [[ ! -d "$DEST/.git" ]]; then
    mkdir -p "$DEST"
    git -C "$DEST" init -q
fi
if git -C "$DEST" remote get-url origin >/dev/null 2>&1; then
    git -C "$DEST" remote set-url origin "$LIBCROSS2D_REPOSITORY"
else
    git -C "$DEST" remote add origin "$LIBCROSS2D_REPOSITORY"
fi

git -C "$DEST" fetch --no-tags --depth=1 origin "$LIBCROSS2D_REVISION"
git -C "$DEST" checkout --force --quiet --detach FETCH_HEAD
ACTUAL_REVISION="$(git -C "$DEST" rev-parse HEAD)"
if [[ "$ACTUAL_REVISION" != "$LIBCROSS2D_REVISION" ]]; then
    echo "libcross2d revision mismatch: expected $LIBCROSS2D_REVISION, got $ACTUAL_REVISION" >&2
    exit 1
fi
if [[ ! -f "$DEST/CMakeLists.txt" || ! -f "$DEST/cmake/targets.cmake" ]]; then
    echo "Pinned libcross2d checkout has an incomplete source tree: $DEST" >&2
    exit 1
fi

if [[ -n "${GITHUB_ENV:-}" ]]; then
    printf "LIBCROSS2D_SOURCE_DIR=%s\n" "$DEST" >> "$GITHUB_ENV"
fi
printf "libcross2d: %s (%s)\n" "$DEST" "$ACTUAL_REVISION"
