#!/bin/bash
# WSL/Linux from the repository root. Start the private reference lab,
# finalize independent observations, then start the native build.
set -euo pipefail

run_bench() {
    local program=${1:?path to the Linux reht2_delivery binary}
    local stage=${2:?prepared stage for both editions}
    local prefix=${3:?fresh alphanumeric label}
    [[ -x "$program" && -x "$(dirname "$program")/reht2_replay" ]]
    [[ $prefix =~ ^[a-z0-9]+$ && $stage =~ ^[a-z0-9]+$ ]]
    local out=".local/ref0/bench/$prefix"
    mkdir -p .local/ref0/bench
    local action=--run
    if [[ ${4:-} == --resume ]]; then
        [[ -d $out && ! -f $out/linux64.json ]]
        action=--resume
    else
        [[ $# == 3 ]]
        mkdir "$out"
    fi
    python3 -c 'from PIL import Image'
    python3 research/ref_pilot.py "${prefix}route" "${prefix}stop" "$action" "$stage" \
        --blind "${prefix}blind" --coast "${prefix}coast" --rolling "${prefix}roll" \
        --jobs "${REHT2_LABS:-1}" --retries "${REHT2_RETRIES:-2}" --out "$out" 2>&1 | tee -a "$out/session.log"
    python3 research/compare_pilot.py --program "$program" --stage "$stage" \
        --evidence "$out" --out "$out/linux64.json"
    printf 'Reports in %s\n' "$out"
}
run_bench "$@"
