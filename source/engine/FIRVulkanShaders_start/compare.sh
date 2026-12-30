#!/bin/bash
# compare.sh <folder A> <folder B>: 9 pairs in the order AB, BA, AB, ... of the GPU's time for the
# filter chain. ratio is the time of A divided by that of B: above 1, B is faster.
# Each folder keeps its own compiled shaders, so A and B never use each other's.
run() {
	XDG_CONFIG_HOME="$1/config" LD_LIBRARY_PATH="$1" "$1/OmegaUnitTests" --gtest_filter='FIRVulkanShaderSpeed.speed_stages' 2>/dev/null |
		sed -n "s/^BENCH gpu .*all=\([0-9.]*\) ours=\([0-9.]*\) .*/\1 \2/p" | tr '\n' ' '
}
run "$1" > /dev/null; run "$2" > /dev/null
lines=""
for pair in 1 2 3 4 5 6 7 8 9; do
	if [ $((pair % 2)) = 1 ]; then a=$(run "$1"); b=$(run "$2")
	else b=$(run "$2"); a=$(run "$1"); fi
	if [ "$(echo "$a $b" | wc -w)" -ne 8 ]; then echo "FAILED: no times from pair $pair"; exit 1; fi
	lines="$lines$a $b\n"
done
column() { printf "$lines" | awk -v c="$1" '{ print $c }' | sort -n | sed -n 5p; }
report() {
	ratio=$(printf "$lines" | awk -v a="$2" -v b="$3" '{ printf "%.4f\n", $a / $b }' | sort -n | sed -n 5p)
	wins=$(printf "$lines" | awk -v a="$2" -v b="$3" '$a > $b { n++ } END { print n + 0 }')
	echo "BENCH $1 A=$(column "$2") B=$(column "$3") ratio=$ratio wins=$wins/9"
}
report "stages=6 batch=8 all " 1 5
report "stages=6 batch=8 ours" 2 6
report "stages=10 batch=2 all " 3 7
report "stages=10 batch=2 ours" 4 8
