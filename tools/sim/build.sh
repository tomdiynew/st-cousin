#!/bin/sh
# Build the st-cousin simulator (tools/sim/sim.c) -> build/sim/sim
set -e
cd "$(dirname "$0")/../.."
mkdir -p build/sim
cc -std=gnu11 -O2 -DSIM -Itools/sim/stub -Imain \
  tools/sim/sim.c main/main.c main/modes.c main/dance.c main/gfx.c main/ui.c main/settings.c main/setup_screen.c \
  main/calendar.c main/cal_data.c main/clock.c main/alarm.c main/todo.c main/claude.c main/robot_eyes.c main/menu.c main/games.c main/lights_ui.c main/alarm_ui.c \
  -lpthread -lm -o build/sim/sim
echo build/sim/sim
