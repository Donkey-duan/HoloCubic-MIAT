#!/bin/sh
# check_cr1.sh - Task 6 acceptance: the oracle's own tests, every arm's CR1 result all-pass, B's baselines unchanged
set -e
cd "$(dirname "$0")/.."
python -I oracle/tests/test_oracle.py | tail -1
for a in B A1 A2 A3; do
	python -I -c "import json,sys; r=json.load(open('results/${a}_cr1.json')); bad=[i['id'] for i in r['checks'] if i['pass'] is not True]; print('$a', r['build'], 'not passed:', bad or 'none'); sys.exit(1 if bad or r['build']!='ok' else 0)"
done
bash ../work/tools/check_baselines.sh | tail -1
