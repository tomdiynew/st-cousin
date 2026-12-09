#!/bin/sh
# Record the demo run of the simulator into art/sim-demo.{mp4,gif}.
#   tools/sim/run_demo.sh path/to/game.nes
# Timeline: power on = mode 1 (dancing Santa), a short press opens the menu, four more walk it to 5, a long press opens
# it (restart into the game), long press = START on the title screen, again = pause, again = resume, a short press
# opens the menu, a long press on the running mode closes it.
set -e
cd "$(dirname "$0")/../.."
ROM="${1:?usage: $0 game.nes}"
tools/sim/build.sh >/dev/null
OUT=build/sim/frames; rm -rf $OUT; mkdir -p $OUT
SIM_ROM="$ROM" build/sim/sim $OUT 1 "6000:short,7000:short,7700:short,8400:short,9100:short,10300:long,17000:long,25000:long,28000:long,32000:short,33500:long" 36000 30 2> build/sim/demo.log
ffmpeg -loglevel error -y -framerate 30 -i $OUT/f_%05d.ppm -vf "scale=560:480:flags=neighbor,format=yuv420p" -c:v libx264 -crf 20 -movflags +faststart art/sim-demo.mp4
ffmpeg -loglevel error -y -framerate 30 -i $OUT/f_%05d.ppm -vf "fps=15,scale=560:480:flags=neighbor,split[a][b];[a]palettegen=max_colors=128[p];[b][p]paletteuse=dither=none" art/sim-demo.gif
grep -E "sim:|frames/s|fps" build/sim/demo.log
ls -l art/sim-demo.*
