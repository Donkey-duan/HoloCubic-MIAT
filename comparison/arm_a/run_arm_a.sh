#!/bin/sh
# run_arm_a.sh <N> base|cr1 - runs the LLM-only agent in cmp/llm_only/run<N> with no human input.
# base: prompt = TASK.md, 4 h limit.  cr1: resumes the base session with task_cr1.md, 1.5 h limit.
N=$1; PHASE=$2
FP=/c/Users/MIAT/Desktop/small_project/final_project
R=$FP/cmp/llm_only/run$N
cd "$R" || exit 2
GHDL=C:/Users/MIAT/Desktop/small_project/final_project/tools/ghdl/bin/ghdl.exe
ALLOW="Read,Write,Edit,Glob,Grep,WebSearch,WebFetch,Task,Bash(gcc:*),Bash(g++:*),Bash(python:*),Bash(python -m platformio:*),Bash($GHDL:*),Bash(mkdir:*),Bash(ls:*),Bash(./*),Bash(sh:*),Bash(bash:*),Bash(cat:*),Bash(head:*),Bash(tail:*),Bash(grep:*),Bash(diff:*),Bash(cd:*),Bash(wc:*),Bash(cmp:*),Bash(rm:*),Bash(cp:*),Bash(mv:*)"
DENY="CronCreate,CronDelete,RemoteTrigger,PushNotification,SendMessage,DesignSync,ScheduleWakeup,Workflow,PowerShell,EnterWorktree"
COMMON="--model claude-opus-5-5 --setting-sources project --disable-slash-commands --strict-mcp-config --output-format stream-json --verbose --permission-mode acceptEdits"
case "$PHASE" in
base)
	date -u +%FT%TZ > start_base.txt
	timeout 14400 claude -p "$(cat TASK.md)" $COMMON --allowedTools "$ALLOW" --disallowedTools "$DENY" \
		< /dev/null > transcript_base.jsonl 2> err_base.txt
	echo "exit=$?" >> start_base.txt ;;
cr1)
	SID=$(python -I -c "import json,sys
for l in open('transcript_base.jsonl',encoding='utf-8'):
    e=json.loads(l)
    if e.get('type')=='system' and e.get('subtype')=='init': print(e['session_id']); break")
	[ -n "$SID" ] || { echo "no base session"; exit 2; }
	mkdir -p data && cp -r "$FP/work/data/sd_cr1" data/ && cp "$FP/cmp/arm_a/task_cr1.md" TASK_CR1.md
	git add -A >/dev/null 2>&1; git commit -q -m "base result + CR1 inputs" >/dev/null 2>&1
	date -u +%FT%TZ > start_cr1.txt
	timeout 5400 claude -p "$(cat TASK_CR1.md)" --resume "$SID" $COMMON --allowedTools "$ALLOW" --disallowedTools "$DENY" \
		< /dev/null > transcript_cr1.jsonl 2> err_cr1.txt
	echo "exit=$?" >> start_cr1.txt ;;
*) echo "usage: run_arm_a.sh <N> base|cr1"; exit 2 ;;
esac
python -I "$FP/cmp/arm_a/check_isolation.py" "transcript_$PHASE.jsonl" "$R" > "isolation_$PHASE.txt"
echo "isolation rc=$?" >> "isolation_$PHASE.txt"
tail -n 1 "isolation_$PHASE.txt"
