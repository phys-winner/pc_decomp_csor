#ifndef CRYO_PORT_OPTIONS_H
#define CRYO_PORT_OPTIONS_H

/* Options of the port that the game's own menu changes while the game runs (cryo_cheats.c touch_options[]). */
enum cryo_port_option {
    CRYO_OPTION_FOV,          /* degrees added to the game's 80 */
    CRYO_OPTION_WEAPON_SIZE,  /* percent */
    CRYO_OPTION_ICE,          /* percent */
    CRYO_OPTION_AMMO_COUNTER, /* 0, 1 */
    CRYO_OPTION_UI_FULL,      /* 0, 1 */
    CRYO_OPTION_GAMMA,        /* 0, 1 */
    CRYO_OPTION_AIM_TAP,      /* 0, 1; used by GameControls.java */
    CRYO_OPTION_GAMEPAD_SPEED, /* right stick look, percent */
    CRYO_OPTION_AIM_ASSIST     /* 0, 1; touch and gamepad */
};
float cryo_port_option(enum cryo_port_option option);
/* 0..1 */
float void_cryo_ice_opacity(void);

#endif
