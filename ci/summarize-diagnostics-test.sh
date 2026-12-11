#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/job.log" <<'LOG'
src/core/core.cpp:10:2: warning: owned warning [-Wall]
third_party/example/vendor.cpp:20:3: warning: dependency warning [-Wextra]
src/core/core.cpp:30:2: error: owned error [-Werror]
third_party/example/vendor.cpp:40:3: error: dependency error [-Werror]
i2p_error: this identifier is not an error
session error: this message is not a compiler error
LOG
GITHUB_STEP_SUMMARY="$tmp/summary.md" bash "$root/ci/summarize-diagnostics.sh" "summary test" "$tmp/job.log"
summary="$(cat "$tmp/summary.md")"
[[ "$(grep -c '<details>' "$tmp/summary.md")" -eq 2 ]]
[[ "$(grep -c '</details>' "$tmp/summary.md")" -eq 2 ]]
[[ "$summary" == *"Warnings — 2 occurrences"* ]]
[[ "$summary" == *"Errors — 2 occurrences"* ]]
[[ "$summary" != *"i2p_error"* ]]
[[ "$summary" != *"session error"* ]]
printf 'PASS CI summary folds warning and error inventories and ignores identifier false positives\n'
