#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/job.log" <<'LOG'
src/core/core.cpp:10:2: warning: owned warning [-Wall]
third_party/example/vendor.cpp:20:3: warning: dependency warning [-Wextra]
warning: continuation text without a source location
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
[[ "$summary" != *"continuation text"* ]]
[[ "$summary" != *"i2p_error"* ]]
[[ "$summary" != *"session error"* ]]

: > "$tmp/empty.log"
GITHUB_STEP_SUMMARY="$tmp/empty-summary.md" bash "$root/ci/summarize-diagnostics.sh" "empty test" "$tmp/empty.log"
empty_details="$(grep -c '<details>' "$tmp/empty-summary.md" || true)"
[[ "$empty_details" -eq 0 ]]
printf 'PASS diagnostics omit empty groups and ignore identifier false positives\n'
