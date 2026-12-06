#!/bin/sh
# Record the demo run of the simulator into art/sim-demo.{mp4,gif}.
#   tools/sim/run_demo.sh path/to/game.nes
# Timeline: boot in mode 1, four short presses walk the overlay to 5, restart into the game, long press = START on
# the title screen, long press again = pause, again = resume, a short press opens the overlay, a long press cancels.
set -e
cd "$(dirname "$0")/../.."
ROM="${1:?usage: $0 game.nes}"
tools/sim/build.sh >/dev/null
OUT=build/sim/frames; rm -rf $OUT; mkdir -p $OUT
SIM_ROM="$ROM" build/sim/sim $OUT 1 "3000:short,3500:short,4000:short,4500:short,11000:long,19000:long,22000:long,27000:short,28200:long" 31000 30 2> build/sim/demo.log
ffmpeg -loglevel error -y -framerate 30 -i $OUT/f_%05d.ppm -vf "scale=560:480:flags=neighbor,format=yuv420p" -c:v libx264 -crf 20 -movflags +faststart art/sim-demo.mp4
ffmpeg -loglevel error -y -framerate 30 -i $OUT/f_%05d.ppm -vf "fps=15,scale=560:480:flags=neighbor,split[a][b];[a]palettegen=max_colors=128[p];[b][p]paletteuse=dither=none" art/sim-demo.gif
grep -E "sim:|frames/s|fps" build/sim/demo.log
ls -l art/sim-demo.*
