#!/bin/bash
# compare.sh <folder A> <folder B>: 7 pairs in the order AB, BA, AB, ... of the speed of the trellis,
# in million steps per second. ratio is the speed of B divided by that of A: above 1, B is faster.
# Each folder keeps its own compiled shaders, so A and B never use each other's.
run() {
	XDG_CONFIG_HOME="$1/config" LD_LIBRARY_PATH="$1" "$1/OmegaUnitTests" --gtest_filter='SDMTrellisVulkanTest.speed_Trellis' 2>/dev/null |
		sed -n 's/^BENCH trellis paths=\([0-9]*\) blocks=\([0-9]*\) msteps=\([0-9.]*\)$/\1 \2 \3/p'
}
out=$(mktemp -d)
run "$1" > /dev/null; run "$2" > "$out/first"
lines=$(wc -l < "$out/first")
if [ "$lines" -lt 6 ]; then echo "FAILED: no speeds"; exit 1; fi
for pair in 1 2 3 4 5 6 7; do
	if [ $((pair % 2)) = 1 ]; then run "$1" > "$out/a"; run "$2" > "$out/b"
	else run "$2" > "$out/b"; run "$1" > "$out/a"; fi
	if [ "$(wc -l < "$out/a")" -ne "$lines" ] || [ "$(wc -l < "$out/b")" -ne "$lines" ]; then echo "FAILED: no speeds from pair $pair"; exit 1; fi
	paste -d ' ' "$out/a" "$out/b" >> "$out/all"
done
median() { sort -n | sed -n 4p; }
while read -r paths blocks speed; do
	grep "^$paths $blocks " "$out/all" > "$out/one"
	a=$(awk '{ print $3 }' "$out/one" | median)
	b=$(awk '{ print $6 }' "$out/one" | median)
	ratio=$(awk '{ printf "%.4f\n", $6 / $3 }' "$out/one" | median)
	wins=$(awk '$6 > $3 { n++ } END { print n + 0 }' "$out/one")
	echo "BENCH paths=$paths blocks=$blocks A=$a B=$b ratio=$ratio wins=$wins/7"
done < "$out/first"
rm -rf "$out"
