/*
 * wii_input.cpp
 *
 * Fills the game's controller buffers from Wii and GameCube hardware.
 *
 * The game polls two 34-byte buffers handed to PadInitDirect(), laid out the
 * way a PlayStation digital pad reports itself:
 *   byte 0  status, 0 = valid data
 *   byte 1  controller type in the high nibble (4 = digital pad)
 *   byte 2  select, L3, R3, start, up, right, down, left   (bit 0 .. 7)
 *   byte 3  L2, R2, L1, R1, triangle, circle, cross, square (bit 0 .. 7)
 * A bit is 0 while its button is held.
 *
 * Port 0 is player one and takes input from any controller read by wii_pads.cpp.
 * Port 1 reports "not connected".
 */

#include <string.h>
#include <gccore.h>
#include <ogc/conf.h>

#include <libpad.h>

#include "wii_pads.h"

static unsigned char *s_buf[2];

/* The game's two motor bytes: [1] is the large PlayStation motor's strength and
 * [0] switches the small one on. The Wii remote and the GameCube pad each have a
 * single motor that is only on or off, so weaker levels are made by running it
 * for part of every RUMBLE_PERIOD frames. */
static const unsigned char *s_motor;
static bool                 s_rumbling;
static int                  s_framesSincePoll;
static int                  s_duty;      /* motor-on frames per period */
static int                  s_phase;

enum { RUMBLE_PERIOD = 8, RUMBLE_TIMEOUT_FRAMES = 6 };

/* The large PlayStation motor does not turn below a strength of about 64. */
static int rumbleDuty(int large, int small)
{
    if (large >= 192) return RUMBLE_PERIOD;
    if (large >= 96)  return 6;
    if (large >= 64)  return 4;
    return small ? 3 : 0;
}

static void setRumble(bool on)
{
    if (on == s_rumbling) return;
    s_rumbling = on;
    wii_pads_motor(on);
}

extern "C" void wii_rumble_off(void)
{
    s_duty = 0;
    s_phase = 0;
    setRumble(false);
}

/* Called once per video frame. Pulses the motor, and stops it if the game has
 * stopped reading the controller, for example during a long load. */
extern "C" void wii_rumble_watchdog(void)
{
    if (s_duty && ++s_framesSincePoll > RUMBLE_TIMEOUT_FRAMES)
        s_duty = 0;

    if (!s_duty)
    {
        s_phase = 0;
        setRumble(false);
        return;
    }
    /* The console's Wii Remote rumble setting is honored. */
    setRumble(s_phase < s_duty && CONF_GetPadMotorMode() != 0);
    s_phase = (s_phase + 1) % RUMBLE_PERIOD;
}

extern "C" void wii_pad_poll(void)
{
    if (!s_buf[0]) return;

    /* Bits 0-7 are byte 2 of the report and bits 8-15 are byte 3. */
    const unsigned int held = wii_pads_read();

    s_buf[0][0] = 0;
    s_buf[0][1] = 0x41;
    s_buf[0][2] = (unsigned char)(~held & 0xff);
    s_buf[0][3] = (unsigned char)(~(held >> 8) & 0xff);

    s_framesSincePoll = 0;
    s_duty = s_motor ? rumbleDuty(s_motor[1], s_motor[0]) : 0;
}

void PadInitDirect(unsigned char *bufA, unsigned char *bufB)
{
    s_buf[0] = bufA;
    s_buf[1] = bufB;
    memset(bufA, 0xff, 34);
    memset(bufB, 0xff, 34);
    bufA[0] = 0;
    bufA[1] = 0x41;
    bufB[0] = 0xff;              /* no controller */
    wii_pads_init();
}

/* Like the PlayStation library, keep the pointer and read it as it changes. */
int PadSetAct(int port, unsigned char *data, int len)
{
    if ((port >> 4) == 0 && len >= 2) s_motor = data;
    return 1;
}

void PadStartCom(void) {}
void PadStopCom(void)  {}

int PadGetState(int port)
{
    if ((port >> 4) != 0)
        return PadStateDiscon;
    wii_pad_poll();
    return PadStateStable;
}
