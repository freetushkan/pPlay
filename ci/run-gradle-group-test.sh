#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
helper="$root/ci/run-gradle-group.sh"

success_output="$(bash "$helper" "Gradle success test" bash -c 'printf "gradle output\n"' 2>&1)"
[[ "$success_output" == *"::group::Gradle success test"* ]]
[[ "$success_output" == *"gradle output"* ]]
[[ "$success_output" == *"::endgroup::"* ]]

set +e
failure_output="$(bash "$helper" "Gradle failure test" bash -c 'exit 23' 2>&1)"
status=$?
set -e
[[ "$status" -eq 23 ]]
[[ "$failure_output" == *"::group::Gradle failure test"* ]]
[[ "$failure_output" == *"::endgroup::"* ]]

printf 'PASS Gradle output is grouped and failures retain their exit status\n'
