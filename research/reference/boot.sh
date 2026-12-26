#!/bin/bash
set -eu
mkdir -p "$HOME"
export WINEDLLOVERRIDES='mscoree,mshtml='
Xvfb "$DISPLAY" -screen 0 800x600x24 -nolisten tcp -noreset > /tmp/x.log 2>&1 &
sleep .25
xdpyinfo >/tmp/xdpy
wineboot -i > /tmp/boot.log 2>&1
wineserver -w
wineserver -p
touch /tmp/ready
trap 'exit 0' TERM
sleep 7200 &
wait "$!"
