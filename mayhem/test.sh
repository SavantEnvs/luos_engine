#!/usr/bin/env bash
#
# mayhem/test.sh — RUN this repo's OWN functional test suite (already built by mayhem/build.sh).
# exit 0 = pass. EDIT per repo. PATCH-grade oracle: after an agent patches the source, the grader
# rebuilds (build.sh) then runs this. DELETE this file if the repo has no meaningful tests.
#
# IMPORTANT:
#  * Must assert BEHAVIOR/OUTPUT, not just exit status. The oracle has to check asserted values /
#    golden-output diffs / known-answer results — so a PATCH that "fixes" a bug by making the program
#    exit(0) (or any no-op) FAILS here. Running inputs and checking only "exit 0 / didn't crash" is
#    NOT a functional test (it's trivially reward-hackable) — use the project's real assertion suite.
#  * Do NOT build here — mayhem/build.sh already compiled the test suite (with the project's normal
#    flags). This script only RUNS the pre-built tests and reports counts. If the test runner is
#    missing, that's a build.sh bug — fail loudly rather than silently rebuilding.
#  * REQUIRED OUTPUT — a CTRF (https://ctrf.io) summary so Mayhem/the PATCH grader reads the counts:
#      - writes a CTRF JSON report to ${CTRF_REPORT:-$SRC/ctrf-report.json}, and
#      - prints a one-line `CTRF {...}` marker to stdout (same JSON, compact).
#    Only `results.summary` (with tests/passed/failed/pending/skipped/other) is required.
#    Use the emit_ctrf helper below; it computes tests = passed+failed+skipped and sets the exit
#    code (0 iff failed==0). Map your framework's output to passed/failed/skipped.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${MAYHEM_JOBS:=$(nproc)}"   # build parallelism; env-overridable, falls back to nproc (use -j"$MAYHEM_JOBS")
cd "$SRC"

# emit_ctrf <tool> <passed> <failed> [skipped] [pending] [other]
# Writes a CTRF report (file + stdout `CTRF {...}` marker) and returns non-zero iff failed>0.
emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

# 1) The hand-written known-answer selftest build.sh produced (normal flags): PASS/FAIL lines -> counts.
RUNNER=/mayhem/luos_selftest
[ -x "$RUNNER" ] || { echo "missing $RUNNER (build.sh should have produced it)" >&2; emit_ctrf "luos" 0 1 0; exit 1; }
out="$("$RUNNER" 2>&1)"; rc=$?
echo "$out"
passed=$(printf '%s\n' "$out" | grep -c '^PASS ')
failed=$(printf '%s\n' "$out" | grep -c '^FAIL ')
[ "$rc" -eq 0 ] || failed=$(( failed + 1 ))
[ "$passed" -gt 0 ] || failed=$(( failed + 1 ))

# 2) Upstream's own Unity suite (test/tests_core/**/main.c, one binary each, built by build.sh with
# upstream's platformio.ini native flags). Every one is run; none is excluded. Unity ends each run with
# "<N> Tests <F> Failures <I> Ignored".
LIST="$SRC/mayhem/build-unity/tests.list"
[ -s "$LIST" ] || { echo "missing $LIST (build.sh should have produced it)" >&2; failed=$(( failed + 1 )); }
while read -r t; do
  [ -n "$t" ] || continue
  [ -x "/mayhem/$t" ] || { echo "missing /mayhem/$t" >&2; failed=$(( failed + 1 )); continue; }
  uout="$(cd "$(mktemp -d)" && "/mayhem/$t" 2>&1)"; urc=$?
  summ="$(printf '%s\n' "$uout" | grep -E '^[0-9]+ Tests [0-9]+ Failures [0-9]+ Ignored' | tail -1)"
  if [ -z "$summ" ]; then
    echo "FAIL $t: no Unity summary (rc=$urc)"; printf '%s\n' "$uout" | tail -20
    failed=$(( failed + 1 )); continue
  fi
  n=$(echo "$summ" | awk '{print $1}'); f=$(echo "$summ" | awk '{print $3}'); ig=$(echo "$summ" | awk '{print $5}')
  echo "UNITY $t: $summ"
  [ "$urc" -eq 0 ] || [ "$f" -gt 0 ] || f=1
  [ "$n" -gt 0 ] || f=1
  passed=$(( passed + n - f - ig )); failed=$(( failed + f )); skipped=$(( ${skipped:-0} + ig ))
done < "$LIST"
emit_ctrf "luos-selftest+unity" "$passed" "$failed" "${skipped:-0}"
