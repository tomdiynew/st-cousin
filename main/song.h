#pragma once
/* Plays the MP3 in the "song" partition in a loop: I2S to the MAX98357A (default) or the internal DAC GPIO25. */
void song_start(void);

/* Play the song once more (when repeating is off) */
void song_replay(void);
