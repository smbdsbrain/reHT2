#!/bin/bash
# Keep the entire run (including export) in one parsed function. A checkout
# or edit during a long Wine session cannot change subsequent shell commands.
set -euo pipefail

launch_reference() {
    local edition=${1:?gog or steam}
    local stage=${2:?ref_inputs run id}
    local mode=${3:?sim or arcade}
    local label=${4:?unique trace id}
    shift 4
    [[ $edition =~ ^(gog|steam)$ && $mode =~ ^(sim|arcade)$ ]]
    [[ $stage =~ ^[a-z0-9_-]+$ && $label =~ ^[a-z0-9]+$ ]]
    [[ $(id -u) != 0 && -f research/reference/observe.py ]]
    local source_dir=$PWD/.local/ref0/$edition/$stage/game
    local out=$PWD/.local/ref0/lab/$edition-$label
    [[ -f "$source_dir/king.exe" && ! -e "$out" ]]
    mkdir -p "$(dirname "$out")"
    local image=localhost/reht2-ref0:bookworm
    local extra=()
    if [[ ${1:-} == --freight ]]; then
        if [[ ${2:-} == route ]]; then
            extra=(-v "$PWD/tests/check_delivery.py:/work/check_delivery.py:ro")
        else
            local checkpoint=$PWD/.local/ref0/road/$edition/before.pl1
            if [[ $2 != finish && -n ${REHT2_BRAKE_FROM:-} ]]; then
                [[ $REHT2_BRAKE_FROM =~ ^[a-z0-9]+$ && $REHT2_BRAKE_SHA =~ ^[0-9a-f]{64}$ ]]
                checkpoint=$PWD/.local/ref0/lab/$edition-$REHT2_BRAKE_FROM/before.pl1
                extra+=(-e REHT2_BRAKE_SHA="$REHT2_BRAKE_SHA")
            fi
            [[ -f "$checkpoint" ]]
            extra+=(-v "$checkpoint:/work/before.pl1:ro")
        fi
    fi
    cid=$(podman run -d --network none --userns=keep-id --user "$(id -u):$(id -g)" \
        -e HOME=/tmp/lab -e LP_NUM_THREADS=6 -e XDG_CACHE_HOME=/tmp/cache \
        --shm-size=256m -v "$source_dir:/data:ro" -v "$PWD/research/reference:/lab:ro" \
        "${extra[@]}" "$image" bash /lab/boot.sh)
    trap 'podman rm -f "$cid" >/dev/null' EXIT
    podman exec "$cid" timeout 100 bash -c 'until test -e /tmp/ready; do sleep .3; done'
    # Freeze all imports, even those used only after the driver reaches town.
    podman exec "$cid" bash -ec 'mkdir /tmp/ref-src
        cp /lab/*.py /tmp/ref-src/
        if test -f /work/check_delivery.py; then cp /work/check_delivery.py /tmp/ref-src/; fi'
    local status=0
    podman exec "$cid" python3 -B /tmp/ref-src/observe.py "$edition" "$mode" "$label" "$@" || status=$?
    if ! podman cp "$cid:/tmp/$label/trace" "$out"; then
        trap - EXIT
        podman stop -t 2 "$cid" >/dev/null
        echo "Export failed. Trace retained in stopped container $cid:/tmp/$label/trace" >&2
        exit 1
    fi
    exit "$status"
}
launch_reference "$@"
