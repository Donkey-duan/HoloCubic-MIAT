#!/bin/sh
# cube_cmp.sh - the original against this project on the gift cube: same films, same photos, same panel clock, same commands.
# usage: sh tools/cube_cmp.sh <port> <build dir prefix> [up|ours|bench|prof|rst|all]     logs go to out/cmp_cube/<case>.log
# The free runs come first after a flash, so both start from the same temperature.
cd "$(dirname "$0")/.." || exit 2
PORT=${1:?port}; B=${2:?build dir prefix}; O=out/cmp_cube
mkdir -p $O
flash() {   # env, build folder
	n=$(env PLATFORMIO_BUILD_DIR="$B$2" python3 -m platformio run -d fw -e "$1" -t upload --upload-port "$PORT" 2>&1 | grep -c "Hash of data verified")
	echo "$(date +%H:%M:%S) $2: $n parts verified"; [ "$n" = 4 ] || exit 1
}
rec() { python3 tools/cube_cmp_rec.py "$PORT" "$O/$1.log" "$2" "$3" "$4"; echo "$(date +%H:%M:%S) $1: $(wc -l < "$O/$1.log") lines"; }
part_up() {
	flash cube_up cube_up
	rec up_free 190 "v 0 1"                      # the original slows the clock down after 90 s and 120 s
	rec up_240 42 "v 240 1"; rec up_160 50 "v 160 1"; rec up_80 80 "v 80 1"
	rec up_broken 25 "v 0 2"                     # butterfly, only its first half of bytes: an upload that broke off
	rec up_photo 30 "p" "\[P\] done"; rec up_switch 45 "s"
	rec up_leak253 60 "l 253" "Rebooting|\[L\] done"
	rec up_leak6 150 "l 6" "Rebooting|\[L\] done"
}
part_ours() {
	flash cube_fast cube_fast
	rec ours_free 190 "v 0 1 20"
	rec ours_240 42 "v 240 1 20"; rec ours_160 42 "v 160 1 20"; rec ours_80 42 "v 80 1 20"
	rec ours_240u 14 "v 240 1 0"; rec ours_160u 14 "v 160 1 0"; rec ours_80u 20 "v 80 1 0"        # as fast as it goes
	rec ours_broken 25 "v 0 2 20"
	rec ours_photo 30 "p" "\[P\] done"; rec ours_switch 45 "s"
	rec ours_leak253 330 "l 253" "\[L\] done"
}
part_leak() { flash cube_fast cube_fast; rec ours_leak253 330 "l 253" "\[L\] done"; }
part_bench() { flash cube_fastbench cube_fastbench; rec fastbench 45 "" "\[fast\] done"; }
part_rst() { flash cube_ours_rst cube_ours_rst; rec ours_rst 45 "" "\[rst\] done"; }
part_prof() { flash cube_prof cube_prof; rec prof 90 "" "\[pbench\] done"; }
case "${3:-all}" in all) part_up; part_ours; part_bench; part_prof; part_rst;; *) part_$3;; esac
echo "cube_cmp done"
