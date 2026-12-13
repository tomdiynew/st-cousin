#pragma once
#include <stdbool.h>
/* Plays the MP3 in the "song" partition in a loop: I2S to the MAX98357A (default) or the internal DAC GPIO25. */
void song_start(void);

/* Play the song once more (when repeating is off) */
void song_replay(void);

/* Stop (silence, amplifier off) / start again from the beginning */
void song_stop(void);
void song_play(void);

/* true while the song task writes no sound (not started, stopped, or waiting for LAN music to end) */
bool song_quiet(void);
