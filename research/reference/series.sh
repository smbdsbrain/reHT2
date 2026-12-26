#!/bin/bash
# New local campaign. Keep both GOG and Steam logs private, even on failure.
set -euo pipefail
stage=${1:?stage from ref_inputs.py}
prefix=${2:?fresh label prefix}
[[ $prefix =~ ^[a-z0-9]+$ ]]
dir=.local/ref0/lab
mkdir -p "$dir"
for ed in gog steam; do
    capture_game_session() {
        local label="$prefix$1" mode="$2" reps="$3"
        shift 3
        [[ ! -e "$dir/$ed-$label" && ! -e "$dir/$ed-$label.log" ]]
        bash research/reference/run.sh "$ed" "$stage" "$mode" "$label" --reps "$reps" "$@" \
            2>&1 | tee "$dir/$ed-$label.log"
    }
    capture_game_session sim2 sim 3
    capture_game_session sim3 sim 2
    capture_game_session sim4 sim 1 --probe
    capture_game_session arc1 arcade 3 --probe
    capture_game_session arc2 arcade 2
    capture_game_session maps sim 1 --survey
    for mode in sim arcade; do
        capture_game_session "ctrl${mode}1" "$mode" 3 --kickdown
        capture_game_session "ctrl${mode}2" "$mode" 2 --kickdown
    done
done
