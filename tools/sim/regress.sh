#!/bin/sh
# Render a fixed set of scenes with the simulator's virtual clock (SIM_VCLOCK=1: same pictures on every run) into
# OUTDIR/<scene>/f_*.ppm. Run it before and after a drawing change and compare the two folders:
#   tools/sim/regress.sh /tmp/before   (old code)   ...   tools/sim/regress.sh /tmp/after
#   diff -r /tmp/before /tmp/after && echo identical
set -e
cd "$(dirname "$0")/../.."
OUT=${1:?usage: regress.sh OUTDIR}
tools/sim/build.sh >/dev/null
S=build/sim/sim
T=1796842800  # a fixed calendar time (UTC)
export SIM_VCLOCK=1
run() {  # scene, then env assignments + sim args (the sim's OUTDIR is $OUT/scene)
    name=$1; shift
    mkdir -p "$OUT/$name"; rm -f "$OUT/$name"/*.ppm
    env "$@" >/dev/null 2>&1 || { echo "scene $name failed"; exit 1; }
}
run xmas        $S "$OUT/xmas" 1 "" 4000 10
run xmas_toast  $S "$OUT/xmas_toast" 1 "1000:right" 2500 10
run menu        $S "$OUT/menu" 1 "500:short,1500:right,2500:right,3500:right,4500:right,5500:right,6500:right,7500:left" 8500 10
run menu1key    $S "$OUT/menu1key" 2 "500:short,1500:short,2500:double" 3500 10
run settings    $S "$OUT/settings" 1 "500:short,800:right,1100:right,1400:right,1700:right,2000:right,2600:short" 3500 10
run lights      $S "$OUT/lights" 1 "500:short,800:left,1600:short,2200:right,2600:right,3000:down" 4000 10
run claude_idle $S "$OUT/claude_idle" 2 "" 3000 10
run claude_work SIM_CLAUDE=working $S "$OUT/claude_work" 2 "" 3000 10
run claude_wait SIM_CLAUDE=waiting SIM_CLAUDE2=1 $S "$OUT/claude_wait" 2 "" 3000 10
run claude_done SIM_CLAUDE=done $S "$OUT/claude_done" 2 "1500:right" 3000 10
run cal         SIM_TIME=$T $S "$OUT/cal" 3 "1000:long,2000:long,3000:long,4000:long" 5000 5
run cal_nosync  SIM_NOWEATHER=1 $S "$OUT/cal_nosync" 3 "1000:long,2000:long,3000:long" 4000 5
run todo        SIM_TODO=9 $S "$OUT/todo" 4 "1000:long,2000:long" 3000 5
run todo_empty  $S "$OUT/todo_empty" 4 "" 1000 5
run games       $S "$OUT/games" 5 "800:right,1200:short,2500:left,2700:left,3000:right,3200:down,3400:up,6000:back,6600:right,7000:short,8000:back,8500:back" 9500 10
run snake       $S "$OUT/snake" 5 "800:long,1500:short,2500:short,3500:short" 6000 10
run blocks      $S "$OUT/blocks" 5 "800:right,1000:right,1300:short,2000:left,2500:up,3000:down,3300:right,3600:down" 7000 10
run alarm       SIM_ALARM=1 SIM_TIME=$T $S "$OUT/alarm" 3 "" 2500 10
run setup       SIM_SETUP=1 $S "$OUT/setup" 1 "" 1500 10
echo "$OUT: $(find "$OUT" -name '*.ppm' | wc -l | tr -d ' ') frames"
