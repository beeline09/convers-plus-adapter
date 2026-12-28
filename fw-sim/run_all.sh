#!/bin/sh
# usage: run_all.sh [out dir] [tree]   — все сценарии на дереве прошивки (по умолчанию — корень репозитория),
# результаты в <out dir>/<сценарий>-candidate.trace и .out (по умолчанию fw-sim/traces/candidate), затем проверка
# check_candidate.py (что прошивка обязана выдерживать) и число кадров на шинах против записей исходной прошивки.
S=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-$S/traces/candidate}
TREE=$(cd "${2:-$S/..}" && pwd)
mkdir -p "$OUT"
for f in "$S"/scripts/*.txt; do
	n=$(basename "$f" .txt)
	sh "$S/run_sim.sh" "$TREE" "$f" "$OUT/$n-candidate.trace" > "$OUT/$n-candidate.out" 2>&1
	echo "$n: $(grep 'sim exit' "$OUT/$n-candidate.out")"
done
echo "== check_candidate"
python3 "$S/tools/check_candidate.py" "$OUT"
echo "== buses against the original firmware (frames baseline / candidate; details: tools/compare_traces.py <a> <b> [--verbose])"
for f in "$S"/traces/baseline/*-baseline.trace; do
	n=$(basename "$f" -baseline.trace)
	if [ -f "$OUT/$n-candidate.trace" ]; then
		python3 "$S/tools/compare_traces.py" "$f" "$OUT/$n-candidate.trace" | grep "frames on the buses" | sed "s/^/  /"
	fi
done
