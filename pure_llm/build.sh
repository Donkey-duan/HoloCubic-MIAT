#!/bin/bash
# build.sh - build and test commands of the project (run from the project root, Git Bash / sh)
#
#   bash build.sh pc      PC simulation build      -> build/app.exe
#   bash build.sh k10     ESP32-S3 (UNIHIKER K10)  -> k10/.pio/build/k10/firmware.bin (build only, no upload)
#   bash build.sh test    all software tests       -> tests/results/*.txt
#   bash build.sh vhdl    accelerator test benches -> tests/results/vhdl.txt
#   bash build.sh all     everything above (default)
#
# Run the PC program by hand:
#   ./build/app.exe data/sd <scenario.csv> <events.jsonl> [--fail-imu] [--tail-ms N]
set -eo pipefail
cd "$(dirname "$0")"
P=platform
REF=upstream/AIO_Firmware_PIO/lib/TJpg_Decoder/src
R=tests/results
mkdir -p build $R

pc() {
	# the command of platform/README.md (-Wno-comment: cmp_config.h has "/*" inside a comment)
	gcc -O2 -Wall -Wextra -Wno-comment -pthread -I$P -o build/app.exe src/*.c $P/hal_neutral.c $P/main_neutral.c
	echo "PC build: build/app.exe"
}

k10() {
	python -m platformio run -d k10 -e k10 | tee $R/k10_build.txt
	python tests/elf_ram.py k10/.pio/build/k10/firmware.elf 20 | tee $R/k10_ram.txt
}

tests() {
	pc
	# reference decoder: upstream TJpgDec compiled unchanged (test only, not part of src/)
	gcc -O2 -w -include tests/pre_tjpgd.h -c -o build/tjpgd_ref.o $REF/tjpgd.c
	gcc -O2 -w -I$REF -o build/ref_compare.exe tests/ref_compare.c src/jpeg_dec.c src/pixpipe.c build/tjpgd_ref.o
	gcc -O2 -Wall -Wextra -o build/golden_check.exe tests/golden_check.c src/jpeg_dec.c src/pixpipe.c
	gcc -O2 -w -include tests/pre_tjpgd.h -I$REF -o build/stress_vectors.exe tests/stress_vectors.c src/pixpipe.c
	gcc -O2 -w -o build/bench_split.exe tests/bench_split.c src/pixpipe.c

	echo "== 1. decoder vs TJpgDec (images, all movie frames, 2 x 1000 corrupted inputs)"
	./build/ref_compare.exe data/sd 1000 1 | grep -v "^ok" | tee $R/ref_compare.txt
	./build/ref_compare.exe data/sd 1000 99 | grep -v "^ok" | tee -a $R/ref_compare.txt

	echo "== 2. entropy decoder + pixel pipeline vs golden/pp_photos.txt"
	./build/golden_check.exe golden/pp_photos.txt data/sd/image/photo1.jpg data/sd/image/photo2.jpg \
		data/sd/image/photo3.jpg data/sd/image/photo4.jpg data/sd/image/photo5.jpg data/sd/image/photo6.jpg \
		| tee $R/golden_check.txt

	echo "== 3. extra accelerator vectors: stress (reference = TJpgDec static functions) and video frames"
	./build/stress_vectors.exe build/pp_stress.txt 3000 7 | tee $R/stress_vectors.txt
	./build/golden_check.exe - $(python tests/split_mjpeg.py build/frames 20 data/sd/movie/*.mjpeg) \
		--dump build/pp_video.txt | tail -1 | tee -a $R/stress_vectors.txt

	echo "== 4. system tests on the PC platform"
	python tests/system_test.py build/app.exe build/ref_compare.exe data/sd build/systest
	cp build/systest/system_test_report.txt $R/system_test.txt

	echo "== 4b. CR1 slideshow: system tests on data/sd_cr1, album/video logs vs. the logs before CR1"
	python tests/system_test_cr1.py build/app.exe build/ref_compare.exe data/sd_cr1 build/systest_cr1 \
		tests/results/baseline_before_cr1
	cp build/systest_cr1/system_test_cr1_report.txt $R/system_test_cr1.txt
	python tests/compare_logs.py build/app.exe tests/results/baseline_before_cr1 build/systest build/regress \
		| tee $R/regression_cr1.txt

	echo "== 5. time split CPU / accelerator part"
	./build/bench_split.exe 3 data/sd/movie/*.mjpeg data/sd/image/*.jpg | tee $R/bench_split.txt
}

vhdl() {
	bash vhdl/run_tb.sh 2>&1 | tee $R/vhdl.txt
	# negative test: the test bench must catch injected faults (needs build/pp_stress.txt)
	bash vhdl/run_fault_check.sh 2>&1 | tee $R/vhdl_faults.txt
}

case "${1:-all}" in
	pc) pc ;;
	k10) k10 ;;
	test) tests ;;
	vhdl) vhdl ;;
	all) pc; k10; tests; vhdl ;;
	*) echo "usage: bash build.sh [pc|k10|test|vhdl|all]"; exit 2 ;;
esac
