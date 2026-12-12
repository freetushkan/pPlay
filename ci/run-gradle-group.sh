#!/usr/bin/env bash
set -u
if [[ $# -lt 2 ]]; then
  printf 'Usage: %s <group title> <command> [args...]\n' "$0" >&2
  exit 64
fi
label="$1"
shift
printf '::group::%s\n' "$label"
"$@"
status=$?
printf '::endgroup::\n'
exit "$status"
