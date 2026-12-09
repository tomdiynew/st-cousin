#!/bin/sh
# Build the desk-buddy simulator (tools/sim/sim.c) -> build/sim/sim
set -e
cd "$(dirname "$0")/../.."
mkdir -p build/sim
cc -std=gnu11 -O2 -Itools/sim/stub -Imain \
  tools/sim/sim.c main/main.c main/modes.c main/dance.c main/gfx.c main/ui.c main/settings.c main/setup_screen.c \
  main/calendar.c main/cal_data.c \
  -lpthread -lm -o build/sim/sim
echo build/sim/sim
