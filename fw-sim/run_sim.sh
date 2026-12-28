#!/bin/sh
# usage: run_sim.sh <firmware tree> <scenario> <trace> [echo 0|1] [ack 0|1] [host 0|1] [--sanitize]
#
# Compiles the firmware of the tree together with the simulator and runs the scenario.
# The tree is the convers-plus-adapter repository, or baseline/ here for the original firmware.
# For example, from this directory:
#   run_sim.sh ../../convers-plus-adapter scripts/smoke.txt traces/candidate/smoke-candidate.trace
# Then: tools/check_candidate.py traces (what the rewritten firmware must hold to),
#       tools/compare_traces.py traces/baseline/smoke-baseline.trace traces/candidate/smoke-candidate.trace
set -u
S=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "$1" && pwd); SCRIPT=$2; TRACE=$3; ECHO=${4:-1}; ACK=${5:-1}; HOST=${6:-1}; EXTRA=${7:-}
export TAIL_MS=${TAIL_MS:-3000}   # how long the scenario runs on after its last step
export CPU_US=${CPU_US:-50}       # what one turn of the loop costs the processor
TRACE=$(cd "$(dirname "$TRACE")" && pwd)/$(basename "$TRACE")
W=$S/work/$(basename "$TRACE" .trace)
rm -rf "$W"; mkdir -p "$W"

python3 -I "$S/extract_main.py" "$TREE/Core/Src/main.c" "$W" || exit 1

CC="cc -std=gnu11 -g -O0 -w -Wno-error=incompatible-pointer-types -Wno-error=implicit-function-declaration -Wno-error=int-conversion -fno-common"
if [ "$EXTRA" = "--sanitize" ]; then
	CC="$CC -fsanitize=address,undefined -fsanitize-recover=address,undefined -fno-omit-frame-pointer"
fi
INC="-I$S/fake -I$S/sim -I$W -I$TREE/Core/Inc"

# What the "dump" step writes depends on the firmware of the tree: the original one keeps its numbers
# as doubles and has no counters, the rewritten one keeps integers (one earlier round kept doubles)
if awk '/^CanTxQueue can1Tx;/ {found=1} END {exit !found}' "$TREE/Core/Src/main.c"; then
	if awk '/^uint32_t radio_fm_x100 = / {found=1} END {exit !found}' "$TREE/Core/Src/radio_worker.c"; then
		EXTRA_INC="-DMAIN_SIM_EXTRA=\"$S/sim/extra_candidate.inc\""
	else
		EXTRA_INC="-DMAIN_SIM_EXTRA=\"$S/sim/extra_candidate_double.inc\""
	fi
else
	EXTRA_INC="-DMAIN_SIM_EXTRA=\"$S/sim/extra_baseline.inc\""
fi
SRC="message_parser codetable defs radio_worker mp3_worker navi_worker aux_worker volumes_worker"
# The rewritten firmware has the reverse channel and protocol v2 as their own modules; the original one has neither
for f in reverse_channel link_v2; do
	if [ -f "$TREE/Core/Src/$f.c" ]; then SRC="$SRC $f"; fi
done
# A tree with protocol v2 (link_v2.h) speaks only frames: the scenario turns its text commands into them
if [ -f "$TREE/Core/Inc/link_v2.h" ]; then export V2_ONLY=1; fi

# The firmware's own main() is never called: the scenario drives the loop body instead
$CC $INC $EXTRA_INC -Dmain=firmwareMain -DFIRMWARE_MAIN="\"$TREE/Core/Src/main.c\"" -c "$S/sim/main_glue.c" -o "$W/main.o" || exit 1
for f in $SRC; do
	$CC $INC -c "$TREE/Core/Src/$f.c" -o "$W/$f.o" || exit 1
done
$CC $INC -c "$S/sim/hal_sim.c" -o "$W/hal_sim.o" || exit 1
$CC $INC -c "$S/sim/scenario.c" -o "$W/scenario.o" || exit 1
$CC "$W"/*.o -lm -o "$W/sim" || exit 1

export ASAN_OPTIONS=detect_leaks=0:halt_on_error=0
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=0
"$W/sim" "$SCRIPT" "$TRACE" "$TAIL_MS" "$ECHO" "$ACK" "$HOST"
echo "sim exit $?"
