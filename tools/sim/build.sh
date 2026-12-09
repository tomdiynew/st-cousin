#!/bin/sh
# Build the desk-buddy simulator (tools/sim/sim.c) -> build/sim/sim
set -e
cd "$(dirname "$0")/../.."
mkdir -p build/sim
N=components/nofrendo
NOF=$(ls $N/*.c $N/cpu/*.c $N/libsnss/*.c $N/nes/*.c $N/sndhrdw/*.c $N/mappers/*.c)
# nofrendo is old C: compile it on its own with warnings off (log_assert has an Xtensa break instruction)
for f in $NOF; do
  o=build/sim/nof_$(echo "$f" | tr / _).o
  [ "$o" -nt "$f" ] || cc -std=gnu11 -w -O2 "-Dasm(x)=abort()" -I$N -I$N/cpu -I$N/libsnss -I$N/nes -I$N/sndhrdw -c "$f" -o "$o"
done
cc -std=gnu11 -O2 -Wno-incompatible-pointer-types -Itools/sim/stub -Imain -I$N -I$N/cpu -I$N/libsnss -I$N/nes -I$N/sndhrdw \
  tools/sim/sim.c main/main.c main/modes.c main/dance.c main/game.c main/gfx.c main/ui.c build/sim/nof_*.o \
  -lpthread -lm -o build/sim/sim
echo build/sim/sim
