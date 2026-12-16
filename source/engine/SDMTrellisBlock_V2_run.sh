#!/usr/bin/env bash
# Runs the SDMTrellisBlock_V2 SIMD campaign, one iteration per fresh opencode session, so no
# session ever has to compact its context. The log file carries state between iterations.
#
# Usage: source/engine/SDMTrellisBlock_V2_run.sh [maxIterations]   (default 20)

set -u
cd "$(dirname "$0")/../.." || exit 1

BRANCH=sdm_trellis_v3_cpu_work
SPEC=source/engine/SDMTrellisBlock_V2_SPEC.md
LOG=source/engine/SDMTrellisBlock_V2_LOG.md
MAX=${1:-20}
LOGDIR=Build/agent_runs
mkdir -p "$LOGDIR"

PROMPT="Read AGENTS.md, AGENTS.local.md and $SPEC. Do exactly one iteration of the loop in the spec, commit it, then stop."

if [ ! -f AGENTS.local.md ]; then
	echo "AGENTS.local.md is missing: write this machine's settings first (see AGENTS.md)."
	exit 1
fi

for ((i = 1; i <= MAX; i++)); do
	if [ "$(git branch --show-current)" != "$BRANCH" ]; then
		echo "Not on branch $BRANCH; stopping."
		exit 1
	fi
	if [ -f "$LOG" ] && grep -m1 -A3 '^## STATE' "$LOG" | grep -q 'STOP'; then
		echo "STATE says STOP; campaign finished."
		exit 0
	fi

	before=$(git rev-parse HEAD)
	stamp=$(date +%Y%m%d_%H%M%S)
	echo "=== iteration $i ($stamp) ==="
	opencode run --auto --archived --title "SDM V2 iteration $stamp" "$PROMPT" \
		> "$LOGDIR/iteration_$stamp.txt" 2>&1
	status=$?
	after=$(git rev-parse HEAD)

	echo "opencode exit=$status; last commit: $(git log -1 --format=%s)"
	if [ "$before" = "$after" ]; then
		echo "No commit was made in iteration $i; stopping. See $LOGDIR/iteration_$stamp.txt"
		exit 1
	fi
	if [ -n "$(git status --porcelain --untracked-files=no)" ]; then
		echo "Uncommitted changes left behind; stopping. See $LOGDIR/iteration_$stamp.txt"
		exit 1
	fi
done
echo "Reached $MAX iterations."
