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
 * Port 0 is player one and takes input from the first Wii remote (held
 * sideways), a Classic Controller on that remote, or the first GameCube pad,
 * whichever is in use. Port 1 reports "not connected".
 *
 * Wii remote held sideways:
 *   direction pad  moves (rotated to match the grip)
 *   2 = cross   1 = square   B = circle   A = triangle
 *   + = start   - = select
 */

#include <string.h>
#include <gccore.h>
#include <ogc/conf.h>
#include <wiiuse/wpad.h>

#include <libpad.h>

static unsigned char *s_buf[2];
static bool           s_started;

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
    WPAD_Rumble(WPAD_CHAN_0, on ? 1 : 0);
    PAD_ControlMotor(PAD_CHAN0, on ? PAD_MOTOR_RUMBLE : PAD_MOTOR_STOP);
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

enum
{
    B2_SELECT = 1 << 0, B2_START = 1 << 3,
    B2_UP = 1 << 4, B2_RIGHT = 1 << 5, B2_DOWN = 1 << 6, B2_LEFT = 1 << 7,
    B3_L2 = 1 << 0, B3_R2 = 1 << 1, B3_L1 = 1 << 2, B3_R1 = 1 << 3,
    B3_TRIANGLE = 1 << 4, B3_CIRCLE = 1 << 5, B3_CROSS = 1 << 6, B3_SQUARE = 1 << 7
};

static void startInput(void)
{
    if (s_started) return;
    s_started = true;
    PAD_Init();
    WPAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
}

/* Returns the held buttons already converted to the PlayStation layout:
 * low byte = byte 2 of the report, high byte = byte 3. 1 means held. */
static unsigned int pollPlayerOne(void)
{
    unsigned int held2 = 0, held3 = 0;

    WPAD_ScanPads();
    PAD_ScanPads();

    u32 wtype = 0;
    if (WPAD_Probe(WPAD_CHAN_0, &wtype) == WPAD_ERR_NONE)
    {
        u32 b = WPAD_ButtonsHeld(WPAD_CHAN_0);

        /* Sideways grip: the pad's Up arrow points left. */
        if (b & WPAD_BUTTON_UP)    held2 |= B2_LEFT;
        if (b & WPAD_BUTTON_DOWN)  held2 |= B2_RIGHT;
        if (b & WPAD_BUTTON_LEFT)  held2 |= B2_DOWN;
        if (b & WPAD_BUTTON_RIGHT) held2 |= B2_UP;
        if (b & WPAD_BUTTON_2)     held3 |= B3_CROSS;
        if (b & WPAD_BUTTON_1)     held3 |= B3_SQUARE;
        if (b & WPAD_BUTTON_B)     held3 |= B3_CIRCLE;
        if (b & WPAD_BUTTON_A)     held3 |= B3_TRIANGLE;
        if (b & WPAD_BUTTON_PLUS)  held2 |= B2_START;
        if (b & WPAD_BUTTON_MINUS) held2 |= B2_SELECT;

        /* Classic Controller buttons share the same word. */
        if (b & WPAD_CLASSIC_BUTTON_UP)      held2 |= B2_UP;
        if (b & WPAD_CLASSIC_BUTTON_DOWN)    held2 |= B2_DOWN;
        if (b & WPAD_CLASSIC_BUTTON_LEFT)    held2 |= B2_LEFT;
        if (b & WPAD_CLASSIC_BUTTON_RIGHT)   held2 |= B2_RIGHT;
        if (b & WPAD_CLASSIC_BUTTON_A)       held3 |= B3_CROSS;
        if (b & WPAD_CLASSIC_BUTTON_B)       held3 |= B3_SQUARE;
        if (b & WPAD_CLASSIC_BUTTON_X)       held3 |= B3_TRIANGLE;
        if (b & WPAD_CLASSIC_BUTTON_Y)       held3 |= B3_CIRCLE;
        if (b & WPAD_CLASSIC_BUTTON_FULL_L)  held3 |= B3_L1;
        if (b & WPAD_CLASSIC_BUTTON_FULL_R)  held3 |= B3_R1;
        if (b & WPAD_CLASSIC_BUTTON_ZL)      held3 |= B3_L2;
        if (b & WPAD_CLASSIC_BUTTON_ZR)      held3 |= B3_R2;
        if (b & WPAD_CLASSIC_BUTTON_PLUS)    held2 |= B2_START;
        if (b & WPAD_CLASSIC_BUTTON_MINUS)   held2 |= B2_SELECT;
    }

    u16 g = PAD_ButtonsHeld(0);
    if (g & PAD_BUTTON_UP)      held2 |= B2_UP;
    if (g & PAD_BUTTON_DOWN)    held2 |= B2_DOWN;
    if (g & PAD_BUTTON_LEFT)    held2 |= B2_LEFT;
    if (g & PAD_BUTTON_RIGHT)   held2 |= B2_RIGHT;
    if (g & PAD_BUTTON_A)       held3 |= B3_CROSS;
    if (g & PAD_BUTTON_B)       held3 |= B3_SQUARE;
    if (g & PAD_BUTTON_X)       held3 |= B3_TRIANGLE;
    if (g & PAD_BUTTON_Y)       held3 |= B3_CIRCLE;
    if (g & PAD_TRIGGER_L)      held3 |= B3_L1;
    if (g & PAD_TRIGGER_R)      held3 |= B3_R1;
    if (g & PAD_TRIGGER_Z)      held3 |= B3_R2;
    if (g & PAD_BUTTON_START)   held2 |= B2_START;

    s8 sx = PAD_StickX(0), sy = PAD_StickY(0);
    if (sx < -40) held2 |= B2_LEFT;
    if (sx >  40) held2 |= B2_RIGHT;
    if (sy < -40) held2 |= B2_DOWN;
    if (sy >  40) held2 |= B2_UP;

    return held2 | (held3 << 8);
}

extern "C" void wii_pad_poll(void)
{
    if (!s_buf[0]) return;

    unsigned int held = pollPlayerOne();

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
    startInput();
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
