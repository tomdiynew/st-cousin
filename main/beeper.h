#pragma once
#include <stdbool.h>

/* Short sounds on the amplifier, any mode: the alarm ring (repeats until beeper_stop) and one-shot chimes.
 * While a sound plays, the Christmas song waits (g_audio_hold) and then carries on. */
typedef enum { BEEP_ALARM, BEEP_ATTENTION, BEEP_DONE } beep_t;

void beeper_play(beep_t kind, int volume_pct);  // replaces a sound that is playing
void beeper_stop(void);
bool beeper_busy(void);

extern volatile bool g_audio_hold;  // the song task pauses while this is set
