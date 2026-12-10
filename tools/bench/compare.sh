#!/usr/bin/env bash
# M3.1 CI bench gate: runs a base and a head core_bench interleaved on the same
# machine and fails when the head is more than 10% slower on any scenario.
#   tools/bench/compare.sh BASE_BENCH HEAD_BENCH [ROUNDS] [OUT_DIR]
# BASE_BENCH may be missing or predate the M3.1 scenarios: then head is only
# reported. Writes a Markdown table to stdout (and $GITHUB_STEP_SUMMARY).
set -uo pipefail
BASE="$1"; HEAD="$2"; ROUNDS="${3:-3}"; OUT="${4:-bench-out}"
TOL="${BENCH_TOLERANCE:-0.10}"
HERE="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$OUT/base" "$OUT/head"
status=0
for r in $(seq 1 "$ROUNDS"); do
  if [ -x "$BASE" ]; then
    "$BASE" --json "$OUT/base/round-$r.json" > "$OUT/base/round-$r.log" 2>&1 || true
  fi
  # The head's own budgets (determinism across reps, shadows) must hold every round.
  if ! "$HEAD" --json "$OUT/head/round-$r.json" --baseline /nonexistent > "$OUT/head/round-$r.log" 2>&1; then
    echo "head core_bench failed in round $r:"; cat "$OUT/head/round-$r.log"; status=1
  fi
done
table="$(python3 "$HERE/compare.py" "$TOL" "$OUT/base" "$OUT/head")" || status=1
echo "$table"
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
  { echo "### core_bench (best of $ROUNDS rounds, base vs head on one runner)"; echo; echo "$table"; } >> "$GITHUB_STEP_SUMMARY"
fi
exit $status
