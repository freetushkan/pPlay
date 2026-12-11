#!/usr/bin/env bash
set -euo pipefail
title="$1"
log_file="$2"
summary="$GITHUB_STEP_SUMMARY"
tmp="$(mktemp -d)"
matches="$tmp/matches"
unique_file="$tmp/unique"
trap 'rm -rf "$tmp"' EXIT

normalise() {
  sed -E -e 's/^[0-9]{4}-[0-9TZ:.-]+Z //' \
    -e 's#^.*/(third_party|src|compat|android|include|libcross2d|libsmb2)/#\1/#'
}

emit_group() {
  local label="$1" pattern="$2"
  : > "$matches"
  if [[ -f "$log_file" ]]; then
    { grep -E "$pattern" "$log_file" || true; } > "$matches"
  fi

  local total unique
  total="$(wc -l < "$matches" | tr -d ' ')"
  normalise < "$matches" | sort | uniq -c | sort -nr > "$unique_file"
  unique="$(wc -l < "$unique_file" | tr -d ' ')"
  if [[ "$total" -eq 0 || "$unique" -eq 0 ]]; then
    return 0
  fi

  printf '<details>\n<summary>%s — %s occurrences, %s unique</summary>\n\n' \
    "$label" "$total" "$unique" >> "$summary"
  sed 's/^/    /' "$unique_file" >> "$summary"
  printf '\n\n</details>\n\n' >> "$summary"
}

warning_pattern='(^|[[:space:]])[^[:space:]]+:[0-9]+(:[0-9]+)?:[[:space:]]warning:|(^|[[:space:]])[^[:space:]]+:[[:space:]]warning:|##[[]warning[]]|(^|[[:space:]])DeprecationWarning:|(^|[[:space:]])WARNING:|CMake (Deprecation )?Warning([[:space:]]|:)|Deprecated Gradle features were used'
error_pattern='(^|[[:space:]])[^[:space:]]+:[0-9]+(:[0-9]+)?: (fatal )?error:|^([0-9]{4}-[0-9TZ:.-]+Z )?(fatal )?error:|^([0-9]{4}-[0-9TZ:.-]+Z )?(ld[.]lld|ld|clang[^: ]*|cmake|ninja): (fatal )?error:|(^|[[:space:]])CMake Error([[:space:]]|:)|##[[]error[]]|FAILURE: Build failed|What went wrong:|(^|[[:space:]])FAILED([[:space:]]|$)|Traceback [(]most recent call last[)]|RuntimeError:|TimeoutError:|AssertionError:|subcommand failed|(^|[[:space:]])ERROR:'

{
  printf '### %s: build diagnostics\n\n' "$title"
  if [[ ! -f "$log_file" ]]; then
    printf '_No captured build log (%s)._ \n\n' "$log_file"
  else
    emit_group "Warnings" "$warning_pattern"
    emit_group "Errors" "$error_pattern"
  fi
} >> "$summary"
