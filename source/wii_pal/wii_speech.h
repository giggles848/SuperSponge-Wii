/*
 * wii_speech.h
 *
 * Speech playback for the Wii port. The PlayStation game streamed speech from
 * CD-XA channels; here the clips come from sd:/supersponge/SPEECH.BIN (see
 * Utils/wii_speech/pack_speech.cpp) and are mixed into the XM output.
 */
#ifndef WII_SPEECH_H
#define WII_SPEECH_H

#ifdef __cplusplus
extern "C" {
#endif

void wii_speech_play(unsigned int key);        /* key is a SpeechEquate value */
void wii_speech_stop(void);
int  wii_speech_playing(void);                 /* 1 from the request until the clip ends */
void wii_speech_pause(int paused);

/* Called by the mixer for each chunk. Adds speech into L and R at 48 kHz. */
void wii_speech_mix(float *L, float *R, int n);

#ifdef __cplusplus
}
#endif

#endif
