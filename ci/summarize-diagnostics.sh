#!/usr/bin/env bash
set -euo pipefail
title="$1"
log_file="$2"
summary="$GITHUB_STEP_SUMMARY"
tmp="$(mktemp)"
trap 'rm -f "$tmp"' EXIT

normalise() {
  sed -E -e 's/^[0-9]{4}-[0-9TZ:.-]+Z //' \
    -e 's#^.*/(third_party|src|compat|android|include|libcross2d|libsmb2)/#\1/#'
}

emit_group() {
  local label="$1" pattern="$2"
  local total=0
  : > "$tmp"
  if [[ -f "$log_file" ]]; then
    total="$(grep -E -c "$pattern" "$log_file" || true)"
    { grep -E "$pattern" "$log_file" || true; } | normalise | sort | uniq -c | sort -nr > "$tmp"
  fi

  local unique
  unique="$(wc -l < "$tmp" | tr -d ' ')"
  printf '<details>\n<summary>%s — %s occurrences, %s unique</summary>\n\n' \
    "$label" "$total" "$unique" >> "$summary"
  if [[ "$unique" -gt 0 ]]; then
    sed 's/^/    /' "$tmp" >> "$summary"
    printf '\n\n' >> "$summary"
  else
    printf '_None found._\n\n' >> "$summary"
  fi
  printf '</details>\n\n' >> "$summary"
}

{
  printf '### %s: build diagnostics\n\n' "$title"
  if [[ ! -f "$log_file" ]]; then
    printf '_No captured build log (%s)._ \n\n' "$log_file"
  else
    emit_group "Warnings" 'warning:|##[[]warning[]]|DeprecationWarning:|(^|[[:space:]])WARNING:|CMake (Deprecation )?Warning([[:space:]]|:)|Deprecated Gradle features were used'
    emit_group "Errors" '(^|[[:space:]])[^[:space:]]+:[0-9]+(:[0-9]+)?: (fatal )?error:|^([0-9]{4}-[0-9TZ:.-]+Z )?(fatal )?error:|^([0-9]{4}-[0-9TZ:.-]+Z )?(ld[.]lld|ld|clang[^: ]*|cmake|ninja): (fatal )?error:|(^|[[:space:]])CMake Error([[:space:]]|:)|##[[]error[]]|FAILURE: Build failed|What went wrong:|(^|[[:space:]])FAILED([[:space:]]|$)|Traceback [(]most recent call last[)]|RuntimeError:|TimeoutError:|AssertionError:|subcommand failed|(^|[[:space:]])ERROR:'
  fi
} >> "$summary"
