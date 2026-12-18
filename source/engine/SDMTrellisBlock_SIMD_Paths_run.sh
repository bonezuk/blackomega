#!/usr/bin/env bash
# Runs the SDMTrellisBlock_SIMD_Paths task, one step per fresh opencode session, so no
# session ever has to compact its context. The log file carries state between steps.
#
# Usage: source/engine/SDMTrellisBlock_SIMD_Paths_run.sh [maxSteps]   (default 4)

set -u
cd "$(dirname "$0")/../.." || exit 1

BRANCH=sdm_trellis_v3_cpu_work
SPEC=source/engine/SDMTrellisBlock_SIMD_Paths.md
LOG=source/engine/SDMTrellisBlock_SIMD_Paths_LOG.md
MAX=${1:-4}
LOGDIR=Build/agent_runs
mkdir -p "$LOGDIR"

PROMPT="Read AGENTS.md, AGENTS.local.md and $SPEC. Do exactly one step of the spec, commit it, then stop."

if [ ! -f AGENTS.local.md ]; then
	echo "AGENTS.local.md is missing: write this machine's settings first (see AGENTS.md)."
	exit 1
fi

for ((i = 1; i <= MAX; i++)); do
	if [ "$(git branch --show-current)" != "$BRANCH" ]; then
		echo "Not on branch $BRANCH; stopping."
		exit 1
	fi
	if [ -f "$LOG" ] && grep -m1 -A3 '^## STATE' "$LOG" | grep -qE 'DONE|STOP'; then
		echo "STATE says DONE or STOP; task finished."
		exit 0
	fi

	before=$(git rev-parse HEAD)
	stamp=$(date +%Y%m%d_%H%M%S)
	echo "=== step session $i ($stamp) ==="
	opencode run --auto --archived --title "SIMD paths step $stamp" "$PROMPT" \
		> "$LOGDIR/paths_step_$stamp.txt" 2>&1
	status=$?
	after=$(git rev-parse HEAD)

	echo "opencode exit=$status; last commit: $(git log -1 --format=%s)"
	if [ "$before" = "$after" ]; then
		echo "No commit was made in session $i; stopping. See $LOGDIR/paths_step_$stamp.txt"
		exit 1
	fi
	if [ -n "$(git status --porcelain --untracked-files=no)" ]; then
		echo "Uncommitted changes left behind; stopping. See $LOGDIR/paths_step_$stamp.txt"
		exit 1
	fi
done
echo "Reached $MAX step sessions."
