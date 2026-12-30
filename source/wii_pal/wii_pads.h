/*
 * wii_pads.h
 *
 * One reading of every controller the port accepts: four Wii remote slots
 * (with a Classic Controller, Classic Controller Pro or Wii U Pro Controller)
 * and four GameCube ports. All of them control player one.
 */

#ifndef WII_PADS_H
#define WII_PADS_H

/* Buttons in the order the PlayStation pad reports them (bits 0 to 15), plus
 * HOME, which the PlayStation pad does not have. */
enum
{
    WII_PADS_SELECT   = 1 << 0,  WII_PADS_START  = 1 << 3,
    WII_PADS_UP       = 1 << 4,  WII_PADS_RIGHT  = 1 << 5,
    WII_PADS_DOWN     = 1 << 6,  WII_PADS_LEFT   = 1 << 7,
    WII_PADS_L2       = 1 << 8,  WII_PADS_R2     = 1 << 9,
    WII_PADS_L1       = 1 << 10, WII_PADS_R1     = 1 << 11,
    WII_PADS_TRIANGLE = 1 << 12, WII_PADS_CIRCLE = 1 << 13,
    WII_PADS_CROSS    = 1 << 14, WII_PADS_SQUARE = 1 << 15,
    WII_PADS_HOME     = 1 << 16
};

/* Starts the controller libraries. Safe to call more than once. */
void wii_pads_init(void);

/* Buttons held right now on any controller. 0 before wii_pads_init(). */
unsigned int wii_pads_read(void);

/* Turns the motor on or off on the controller that was used last. */
void wii_pads_motor(bool on);

#endif
