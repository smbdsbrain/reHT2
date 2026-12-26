#!/bin/bash
# New stage and prefix. Full originals first, native Windows runs can follow.
set -euo pipefail

program=${1:?path to Linux reht2_delivery}
stage=${2:?prepared data stage}
prefix=${3:?fresh session prefix}
probe=$(dirname "$program")/tests/test_steering
out=.local/ref0/bench/$prefix
[[ -x $probe ]]
# Collect all independent measurements even if a tolerance is exceeded.
status=0
bash research/reference/bench.sh "$program" "$stage" "$prefix" || status=$?
if ((status!=0)) && [[ $status != 2 || ! -f $out/linux64.json ]]; then
    exit "$status"
fi
python3 research/ref_docks.py --stage "$stage" --sessions "$out/sessions.json" \
    --label "${prefix}dock" 2>&1 | tee "$out/docks.log"
python3 research/ref_docks.py --stage "$stage" --sessions "$out/sessions.json" \
    --label "${prefix}dock" --summary "$out/arrivals.json"
python3 research/road_checks.py --report "$out/linux64.json" --evidence "$out" \
    --probe "$probe" --dock "" --fresh-dock "${prefix}dock" --out "$out/road-linux64.json"
exit "$status"
