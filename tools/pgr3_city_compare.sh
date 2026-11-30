#!/bin/bash
# pgr3-nx (2026-12-01, the user: "check some other tracks ingame for visual issues as well vs emulated renderer"): one
# Playtime street race (1 lap, no opponents, the default route and car) in each city, drawn by Renut and by the SDK's
# emulated GPU (banjo_renderer = emulated, the reference), PNG captures every 3 s, for side-by-side sheets
# (out/pc_runs/cmp_<city>_<renut|emu>).
#
# The route converges before it navigates: A skips the logos and the intro, then B six times backs out of whatever menu
# those presses reached, to the title screen, on either renderer (their load times differ by tens of seconds). Every
# press is held for 4 controller reads (input_script '@4r': one game frame on both renderers, about 4 reads a frame), so
# none is missed and none is accepted by two screens. Then: START (profile), A (main menu), DOWN (Playtime), A (Play on
# this Xbox 360), A (Street Race), A (Choose City), DOWN x city, A (route), A (options), A (lobby), START (start race),
# RT held from 120 s.
#   bash tools/pgr3_city_compare.sh [cities...]   (tokyo vegas newyork london nurburgring; all by default)
root="$(cd "$(dirname "$0")/.." && pwd)"
cities=("$@")
[ ${#cities[@]} -eq 0 ] && cities=(tokyo vegas newyork london nurburgring)
for city in "${cities[@]}"; do
  case $city in
    tokyo) downs=0 ;; vegas) downs=1 ;; newyork) downs=2 ;; london) downs=3 ;; nurburgring) downs=4 ;;
    *) echo "unknown city $city"; continue ;;
  esac
  s="6:A@4r,9:A@4r,12:A@4r,15:A@4r,18:A@4r,24:B@4r,26:B@4r,28:B@4r,30:B@4r,32:B@4r,34:B@4r,40:START@4r,48:A@4r"
  s="$s,54:DOWN@4r,58:A@4r,64:A@4r,70:A@4r"
  t=74
  for ((i = 0; i < downs; i++)); do s="$s,$t:DOWN@4r"; t=$((t + 2)); done
  s="$s,82:A@4r,88:A@4r,94:A@4r,100:START@4r,120:RT@40"
  for renderer in renut emu; do
    extra="--input_script=$s"
    [ $renderer = emu ] && extra="--banjo_renderer=emulated --gpu_plugin=xenos $extra"
    powershell -NoProfile -ExecutionPolicy Bypass -File "$root/tools/run_pc.ps1" -Seconds 165 -Name "cmp_${city}_$renderer" \
      -Every 3 -Visible -Extra "$extra" > /dev/null 2>&1
    echo "$city $renderer exit $? $(ls "$root/out/pc_runs/cmp_${city}_$renderer"/*.png 2>/dev/null | wc -l) captures"
  done
done
