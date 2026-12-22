/*
 * wii_screens.h
 *
 * Screens that belong to the Wii build only: the fan-project notice shown at
 * start-up and the confirmation asked before returning to the Wii Menu.
 */
#ifndef WII_SCREENS_H
#define WII_SCREENS_H

/* Shows the notice until the confirm button is pressed. */
void wii_notice_screen(void);

/* Asks "Return to the Wii Menu?". Returns 1 to quit, 0 to carry on. */
int wii_quit_prompt(void);

/* Time spent in the prompt, so that movie playback can leave it out. */
unsigned long long wii_prompt_us(void);

/* Defined in wii_boot.cpp. */
void wii_return_to_menu(void);
int  wii_take_reset(void);

#endif
