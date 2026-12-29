/* CTRL1: what the page tells a race about the player's devices, once per display frame (web/src/controls.ts has the same numbers). */
#ifndef PU_CONTROLS_H
#define PU_CONTROLS_H
#include <stdint.h>
enum {                      /* bits of CtlIn.act: held */
    ACT_HAND, ACT_HORN,
    ACT_UP, ACT_DOWN, ACT_RESET, ACT_LSIG, ACT_RSIG, ACT_HAZARD, ACT_LIGHTS, ACT_HIGH,                      /* events of the packet, on the press */
    ACT_BACK, ACT_LEFT, ACT_RIGHT, ACT_FORWARD, ACT_CAMERA,
    ACT_HUD, ACT_CLEARHUD, ACT_MIRROR, ACT_MAP, ACT_MAPMODE, ACT_MAPUP, ACT_MAPDOWN, ACT_SKY, ACT_MUSIC, ACT_FX,
};
#define ACT_EVENTS ((1u << (ACT_HIGH + 1)) - (1u << ACT_UP))
typedef struct {
    uint32_t act;
    float steer, gas, brake, clutch;        /* -1 .. 1, the others 0 .. 1 (clutch: 1 = down) */
    int gear;                               /* the gear held: 0 R, 1 N, 2 = 1st .. 7 = 6th; -1 none */
    int digital;                            /* the steering is keys or buttons: eased */
} CtlIn;
#endif
