/*
 * wii_pads.cpp
 *
 * Reads the Wii remote slots and GameCube ports and combines them.
 *
 * Wii remote held sideways:
 *   direction pad  moves (rotated to match the grip)
 *   2 = cross   1 = square   B = circle   A = triangle
 *   + = start   - = select   HOME = quit
 *
 * Classic Controller, Classic Controller Pro and Wii U Pro Controller:
 *   direction pad and left stick move, right stick up and down
 *   a = cross   b = square   y = circle   x = triangle
 *   L/R = L1/R1   ZL/ZR = L2/R2   + = start   - = select   HOME = quit
 *
 * GameCube controller:
 *   direction pad and stick move, C-stick up and down
 *   A = cross   B = square   Y = circle   X = triangle
 *   L/R = L1/R1   Z = R2   START = start
 *
 * libogc reports a Wii U Pro Controller as a Classic Controller. It also puts
 * the Pro's two stick clicks in the bits a Wii remote uses for 1 and 2, so the
 * Wii remote buttons are not read for that controller.
 */

#include <gccore.h>
#include <wiiuse/wpad.h>

#include "wii_pads.h"

enum { REMOTES = 4, PORTS = 4, USERS = REMOTES + PORTS };

/* How far a stick has to move before it counts, as a percentage of its range
 * from the center. The GameCube value is in the raw units PAD_StickX() gives. */
enum { CLASSIC_STICK_PERCENT = 40, GC_STICK_THRESHOLD = 40 };

static bool s_started;
static int  s_user;        /* 0-3 Wii remote slot, 4-7 GameCube port */
static bool s_motorOn;

void wii_pads_init(void)
{
    if (s_started) return;
    s_started = true;
    PAD_Init();
    WPAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC_IR);
}

/* -1, 0 or 1 for one axis of a Classic or Pro stick, using the controller's
 * own calibration. */
static int stickAxis(int pos, int min, int center, int max)
{
    const int offset = pos - center;
    const int range = offset < 0 ? center - min : max - center;
    if (range <= 0) return 0;
    if (offset * 100 > range * CLASSIC_STICK_PERCENT) return 1;
    if (offset * 100 < -range * CLASSIC_STICK_PERCENT) return -1;
    return 0;
}

static unsigned int readRemoteButtons(u32 b)
{
    unsigned int in = 0;

    /* Sideways grip: the pad's Up arrow points left. */
    if (b & WPAD_BUTTON_UP)    in |= WII_PADS_LEFT;
    if (b & WPAD_BUTTON_DOWN)  in |= WII_PADS_RIGHT;
    if (b & WPAD_BUTTON_LEFT)  in |= WII_PADS_DOWN;
    if (b & WPAD_BUTTON_RIGHT) in |= WII_PADS_UP;
    if (b & WPAD_BUTTON_2)     in |= WII_PADS_CROSS;
    if (b & WPAD_BUTTON_1)     in |= WII_PADS_SQUARE;
    if (b & WPAD_BUTTON_B)     in |= WII_PADS_CIRCLE;
    if (b & WPAD_BUTTON_A)     in |= WII_PADS_TRIANGLE;
    if (b & WPAD_BUTTON_PLUS)  in |= WII_PADS_START;
    if (b & WPAD_BUTTON_MINUS) in |= WII_PADS_SELECT;
    if (b & WPAD_BUTTON_HOME)  in |= WII_PADS_HOME;
    return in;
}

/* Only call this with a Classic-type controller attached: a Nunchuk uses some
 * of the same bits for C and Z. */
static unsigned int readClassic(u32 b, const classic_ctrl_t &cc)
{
    unsigned int in = 0;

    if (b & WPAD_CLASSIC_BUTTON_UP)     in |= WII_PADS_UP;
    if (b & WPAD_CLASSIC_BUTTON_DOWN)   in |= WII_PADS_DOWN;
    if (b & WPAD_CLASSIC_BUTTON_LEFT)   in |= WII_PADS_LEFT;
    if (b & WPAD_CLASSIC_BUTTON_RIGHT)  in |= WII_PADS_RIGHT;
    if (b & WPAD_CLASSIC_BUTTON_A)      in |= WII_PADS_CROSS;
    if (b & WPAD_CLASSIC_BUTTON_B)      in |= WII_PADS_SQUARE;
    if (b & WPAD_CLASSIC_BUTTON_X)      in |= WII_PADS_TRIANGLE;
    if (b & WPAD_CLASSIC_BUTTON_Y)      in |= WII_PADS_CIRCLE;
    if (b & WPAD_CLASSIC_BUTTON_FULL_L) in |= WII_PADS_L1;
    if (b & WPAD_CLASSIC_BUTTON_FULL_R) in |= WII_PADS_R1;
    if (b & WPAD_CLASSIC_BUTTON_ZL)     in |= WII_PADS_L2;
    if (b & WPAD_CLASSIC_BUTTON_ZR)     in |= WII_PADS_R2;
    if (b & WPAD_CLASSIC_BUTTON_PLUS)   in |= WII_PADS_START;
    if (b & WPAD_CLASSIC_BUTTON_MINUS)  in |= WII_PADS_SELECT;
    if (b & WPAD_CLASSIC_BUTTON_HOME)   in |= WII_PADS_HOME;

    const joystick_t &left = cc.ljs;
    const int x = stickAxis(left.pos.x, left.min.x, left.center.x, left.max.x);
    const int y = stickAxis(left.pos.y, left.min.y, left.center.y, left.max.y);
    if (x < 0) in |= WII_PADS_LEFT;
    if (x > 0) in |= WII_PADS_RIGHT;
    if (y < 0) in |= WII_PADS_DOWN;
    if (y > 0) in |= WII_PADS_UP;

    /* The right stick only looks up and down. */
    const joystick_t &right = cc.rjs;
    const int look = stickAxis(right.pos.y, right.min.y, right.center.y, right.max.y);
    if (look < 0) in |= WII_PADS_DOWN;
    if (look > 0) in |= WII_PADS_UP;
    return in;
}

static unsigned int readRemote(int chan)
{
    u32 type = 0;
    if (WPAD_Probe(chan, &type) != WPAD_ERR_NONE) return 0;

    const WPADData *data = WPAD_Data(chan);
    const u32 b = WPAD_ButtonsHeld(chan);
    const bool classic = data->exp.type == WPAD_EXP_CLASSIC;

    if (classic && data->exp.classic.type == CLASSIC_TYPE_WIIU)
        return readClassic(b, data->exp.classic);

    unsigned int in = readRemoteButtons(b);
    if (classic) in |= readClassic(b, data->exp.classic);
    return in;
}

static unsigned int readGameCube(int port)
{
    unsigned int in = 0;
    const u16 g = PAD_ButtonsHeld(port);

    if (g & PAD_BUTTON_UP)    in |= WII_PADS_UP;
    if (g & PAD_BUTTON_DOWN)  in |= WII_PADS_DOWN;
    if (g & PAD_BUTTON_LEFT)  in |= WII_PADS_LEFT;
    if (g & PAD_BUTTON_RIGHT) in |= WII_PADS_RIGHT;
    if (g & PAD_BUTTON_A)     in |= WII_PADS_CROSS;
    if (g & PAD_BUTTON_B)     in |= WII_PADS_SQUARE;
    if (g & PAD_BUTTON_X)     in |= WII_PADS_TRIANGLE;
    if (g & PAD_BUTTON_Y)     in |= WII_PADS_CIRCLE;
    if (g & PAD_TRIGGER_L)    in |= WII_PADS_L1;
    if (g & PAD_TRIGGER_R)    in |= WII_PADS_R1;
    if (g & PAD_TRIGGER_Z)    in |= WII_PADS_R2;
    if (g & PAD_BUTTON_START) in |= WII_PADS_START;

    const s8 x = PAD_StickX(port), y = PAD_StickY(port);
    if (x < -GC_STICK_THRESHOLD) in |= WII_PADS_LEFT;
    if (x >  GC_STICK_THRESHOLD) in |= WII_PADS_RIGHT;
    if (y < -GC_STICK_THRESHOLD) in |= WII_PADS_DOWN;
    if (y >  GC_STICK_THRESHOLD) in |= WII_PADS_UP;

    /* The C-stick only looks up and down. */
    const s8 look = PAD_SubStickY(port);
    if (look < -GC_STICK_THRESHOLD) in |= WII_PADS_DOWN;
    if (look >  GC_STICK_THRESHOLD) in |= WII_PADS_UP;
    return in;
}

static void driveMotor(int user, bool on)
{
    if (user < REMOTES)
        WPAD_Rumble(user, on ? 1 : 0);
    else
        PAD_ControlMotor(user - REMOTES, on ? PAD_MOTOR_RUMBLE : PAD_MOTOR_STOP);
}

void wii_pads_motor(bool on)
{
    s_motorOn = on;
    if (s_started) driveMotor(s_user, on);
}

unsigned int wii_pads_read(void)
{
    if (!s_started) return 0;

    WPAD_ScanPads();
    PAD_ScanPads();

    unsigned int perUser[USERS];
    unsigned int all = 0;
    for (int i = 0; i < USERS; i++)
    {
        perUser[i] = i < REMOTES ? readRemote(i) : readGameCube(i - REMOTES);
        all |= perUser[i];
    }

    /* Rumble follows whoever is playing: keep the current controller while it
     * is in use, otherwise move to the first one that is. */
    if (!perUser[s_user] && all)
        for (int i = 0; i < USERS; i++)
            if (perUser[i])
            {
                if (s_motorOn)
                {
                    driveMotor(s_user, false);
                    driveMotor(i, true);
                }
                s_user = i;
                break;
            }

    return all;
}
