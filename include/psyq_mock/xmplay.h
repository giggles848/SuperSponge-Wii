/*
 * psyq_mock/xmplay.h
 *
 * Module (XM) music player interface. The original player is a separate
 * closed-source library; this header only declares the entry points the game
 * calls, and source/wii_pal/ supplies silent bodies for them for now.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code.
 */
#ifndef PSYQ_MOCK_XMPLAY_H
#define PSYQ_MOCK_XMPLAY_H

#include <sys/types.h>

#define XM_NTSC         0
#define XM_PAL          1
#define XM_Loop         1
#define XM_NoLoop       0
#define XM_Music        0
#define XM_SFX          1
#define XM_UseXMPanning 0
#define XM_UseS3MPanning 1
#define XM_STOPPED      0
#define XM_PLAYING      1
#define XM_PAUSED       2

typedef struct XM_Feedback
{
    u_char  Volume;
    short   Panning;
    int     CurrentStart;
    short   PlayNext;
    u_short SongLength;
    u_char  Status;
    u_short PatternPos;
    short   SongPos;
    u_short CurrentPattern;
    u_short SongSpeed;
    u_short SongBPM;
    int     SongLoop;
    int     ActiveVoices;
} XM_Feedback;

#ifdef __cplusplus
extern "C" {
#endif

void XM_OnceOffInit(int pal);
void XM_Update(void);
void XM_PlayStop(int songId);
void XM_Quit(int songId);
int  XM_Init(int vabId, int xmId, int songId, int firstCh, int loop, int playMask, int playType, int sfxNum);
int  InitXMData(u_char *data, int xmId, int s3mPan);
int  XM_VABInit(u_char *vhData, u_char *vbData);
void XM_CloseVAB(int vabId);
int  XM_GetFeedback(int songId, XM_Feedback *feedback);
void XM_SetMasterPan(int songId, short pan);
void XM_SetMasterVol(int songId, u_char vol);
int  XM_SetSFXRange(int firstCh, int amount);
void XM_ClearSFXRange(void);
void XM_StopSample(int channel);
void XM_PlaySample(int addr, int channel, int voll, int volr, int pitch);
int  XM_GetSampleAddress(int vabId, int sampleNum);
void XM_SetSongAddress(u_char *address);
int  XM_GetSongSize(void);
void XM_SetFileHeaderAddress(u_char *address);
int  XM_GetFileHeaderSize(void);
void XM_SetMono(void);
void XM_SetStereo(void);

#ifdef __cplusplus
}
#endif

#endif
