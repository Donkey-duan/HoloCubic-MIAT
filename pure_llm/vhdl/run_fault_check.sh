#!/bin/bash
# run_fault_check.sh - negative test of the test bench: injects small faults into copies of
# pixpipe_top.vhd and checks that tb_pixpipe reports a failure for each of them.
# usage (from the project root): bash vhdl/run_fault_check.sh
GHDL=${GHDL:-C:/Users/MIAT/Desktop/small_project/final_project/tools/ghdl/bin/ghdl.exe}
W=build/mut
mkdir -p $W
fail=0
check() {   # $1 name, $2 old text, $3 new text, [$4 vector file, $5 MCU count (0 = all)]
	python -c "import sys; s=open('vhdl/pixpipe_top.vhd').read(); o,n=sys.argv[1],sys.argv[2]; assert o in s, o; open('$W/pixpipe_top.vhd','w').write(s.replace(o,n,1))" "$2" "$3"
	$GHDL -a --std=08 --workdir=$W $W/pixpipe_top.vhd vhdl/tb_pixpipe.vhd
	$GHDL -e --std=08 --workdir=$W tb_pixpipe
	if $GHDL -r --std=08 --workdir=$W tb_pixpipe -gVEC_FILE=${4:-golden/pp_photos.txt} -gMAX_MCUS=${5:-225} > $W/out.txt 2>&1; then
		echo "fault '$1': NOT detected"; fail=1
	else
		echo "fault '$1': detected ($(grep -o 'mismatching_mcus=[0-9]*\|latency not constant' $W/out.txt | head -1))"
	fi
}
check "IDCT constant M13 + 1"        "M13 : integer := 5792"   "M13 : integer := 5793"
check "floor instead of trunc in DC" "q := -shift_right(-a, 8);" "q := shift_right(a, 8);"
# real photos never overflow int16: this fault needs the stress vectors (bash build.sh test)
check "no int16 wrap of samples"     "w := shift_right(y(k), 8);" "w := shift_right(y(k), 8); if w > 32767 then w := to_signed(32767, 32); end if;" build/pp_stress.txt 0
check "G coefficient 731 -> 730"     "C_GCR : integer := 731"  "C_GCR : integer := 730"
check "chroma of wrong 2x2 cell"     "cb := to_integer(smp(256 + cidx)) - 128;" "cb := to_integer(smp(256 + (cidx + 1) mod 64)) - 128;"
exit $fail
