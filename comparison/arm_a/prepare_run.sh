#!/bin/sh
# prepare_run.sh <N> - builds the input folder of LLM-only run N: cmp/llm_only/run<N>/
# (its own git repository, so the agent's memory folder and its diffs are per run)
set -e
N=$1; [ -n "$N" ] || { echo "usage: prepare_run.sh <N>"; exit 2; }
FP=/c/Users/MIAT/Desktop/small_project/final_project
R=$FP/cmp/llm_only/run$N
[ -e "$R" ] && { echo "$R exists, not overwritten"; exit 1; }
mkdir -p "$R/upstream" "$R/platform" "$R/data" "$R/golden"
cp -r "$FP/upstream/HoloCubic_AIO/AIO_Firmware_PIO" "$FP/upstream/HoloCubic_AIO/README.md" "$FP/upstream/HoloCubic_AIO/LICENSE" "$R/upstream/"
cp "$FP"/cmp/platform/hal.h "$FP"/cmp/platform/hal_neutral.c "$FP"/cmp/platform/hal_neutral.h \
   "$FP"/cmp/platform/main_neutral.c "$FP"/cmp/platform/cmp_config.h "$FP"/cmp/platform/README.md "$R/platform/"
cp -r "$FP/cmp/platform/k10" "$FP/cmp/platform/accel" "$R/platform/"
cp -r "$FP/work/data/sd" "$R/data/"
cp "$FP/work/golden/pp_photos.txt" "$R/golden/"
cp "$FP/cmp/arm_a/task_base.md" "$R/TASK.md"
# the inputs must not name the methodology of the other arm
# ("MIAT" is also the Windows user name, so it is allowed inside "Users/MIAT" paths)
HITS=$(grep -rin "miat\|grafcet\|idef0" "$R/platform" "$R/TASK.md" | grep -iv "users[/\\]miat" || true)
if [ -n "$HITS" ]; then echo "forbidden word in the inputs:"; echo "$HITS"; exit 1; fi
cd "$R"
git init -q -b main
git config core.autocrlf false; git config user.name llm-only; git config user.email llm@localhost
printf 'upstream/\n.pio/\n*.exe\ntranscript_*.jsonl\nerr_*.txt\nisolation_*.txt\n' > .gitignore
git add -A && git commit -q -m "inputs"
echo "prepared $R"
