#!/bin/bash
# run_tb.sh - simulation of the pixel reconstruction accelerator with GHDL (VHDL-2008)
# usage (from the project root):  bash vhdl/run_tb.sh [vector files...]
#   default: golden/pp_photos.txt (normal and overlapped protocol, reset in the middle),
#            plus build/pp_stress.txt and build/pp_video.txt when they exist (made by build.sh test)
set -e
GHDL=${GHDL:-C:/Users/MIAT/Desktop/small_project/final_project/tools/ghdl/bin/ghdl.exe}
W=build/ghdl
mkdir -p $W
$GHDL -a --std=08 --workdir=$W vhdl/pixpipe_top.vhd vhdl/tb_pixpipe.vhd
$GHDL -e --std=08 --workdir=$W tb_pixpipe
run() { $GHDL -r --std=08 --workdir=$W tb_pixpipe "$@" --assert-level=failure; }

if [ $# -gt 0 ]; then
  for f in "$@"; do run -gVEC_FILE=$f; done
  exit 0
fi
run -gVEC_FILE=golden/pp_photos.txt
run -gVEC_FILE=golden/pp_photos.txt -gOVERLAP=true
run -gVEC_FILE=golden/pp_photos.txt -gRESET_MID=true -gMAX_MCUS=60
[ -f build/pp_stress.txt ] && run -gVEC_FILE=build/pp_stress.txt
[ -f build/pp_video.txt ] && run -gVEC_FILE=build/pp_video.txt -gOVERLAP=true
echo "VHDL: all test benches passed"
