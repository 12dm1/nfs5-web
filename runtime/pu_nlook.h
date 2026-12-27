/* TOD2 (runtime/pu_nlook.c): the look of a night, a table of values the night tool's panel changes while the race runs */
#ifndef PU_NLOOK_H
#define PU_NLOOK_H
enum { NL_ROAD, NL_GROUND, NL_THINGS, NL_HUE, NL_LAMPS, NL_TUNNEL, NL_CAVE, NL_CAR, NL_CARLAMP, NL_SKY, NL_SKYHUE, NL_STARS, NL_HILLS, NL_CLOUDS, NL_CLOUDLIGHT,
       NL_WIND, NL_STORM, NL_BOLT, NL_RAIN, NL_SNOW, NL_FOG, NL_FOGLIGHT, NL_N };
float pu_look(int id);                    /* the value now: the default by day, in between at dusk */
float pu_look_night(int id);              /* the value of the full night, whatever the hour */
int pu_look_clouds(const char *track);    /* a night race on this track takes the Autobahn's clouds (the sky files are read before the track) */
unsigned pu_look_changed(void);           /* goes up when a value changed */
void pu_look_load(const char *track);     /* a race's track is read: GameData\Track\night.nlk, then <track>.nlk */
void pu_look_frame(void);                 /* every frame of a race */
unsigned pu_look_block(void);             /* the block's address, for the page */
#endif
