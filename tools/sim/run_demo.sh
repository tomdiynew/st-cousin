#!/bin/sh
# Record the demo run of the simulator into art/sim-demo.{mp4,gif}.
#   tools/sim/run_demo.sh
# Timeline: power on = mode 1 (dancing Santa), a short press opens the menu, three more walk it to 4 Calendar, a long
# press opens it (restart), a short press opens the menu again, one more wraps round to 1, a long press goes back.
set -e
cd "$(dirname "$0")/../.."
tools/sim/build.sh >/dev/null
OUT=build/sim/frames; rm -rf $OUT; mkdir -p $OUT
build/sim/sim $OUT 1 "6000:short,7000:short,7700:short,8400:short,9600:long,14000:short,15000:short,16200:long" 21000 30 2> build/sim/demo.log
ffmpeg -loglevel error -y -framerate 30 -i $OUT/f_%05d.ppm -vf "scale=560:480:flags=neighbor,format=yuv420p" -c:v libx264 -crf 20 -movflags +faststart art/sim-demo.mp4
ffmpeg -loglevel error -y -framerate 30 -i $OUT/f_%05d.ppm -vf "fps=15,scale=560:480:flags=neighbor,split[a][b];[a]palettegen=max_colors=128[p];[b][p]paletteuse=dither=none" art/sim-demo.gif
grep -E "sim:|fps" build/sim/demo.log
ls -l art/sim-demo.*
