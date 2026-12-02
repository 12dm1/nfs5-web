#pragma once

// PUR4: what the player sees and hears of a pursuit, on top of PU's own code
// (docs/findings/PUR4-pursuit-fx.md):
//  - siren sound: PU already plays SND_coll slot 6/8 for a chasing cop
//    (004AAE90 / 004AAFB0); slot 8 loops from sample 352, the codec path of
//    the HS15 mixer overrun, so the siren is pinned to slot 6 (loops from 0);
//  - light bar: R3DCar::UpdateLights (vtable 005B3638 = 00439360) forces the
//    GlareSiren lamps 12 (blue) / 13 (red) on every frame; a chasing cop now
//    alternates them, an idle cop has them off;
//  - Quick Race pursuit without the "fuzzyfuz" cheat ([pursuit] quick_race=1),
//    with racers + cops clamped to 7 (the cheat overruns the 9 car slots, and
//    an 8th car always turns into a racer and crashes the minimap at 0043315C);
//  - HUD lines (level, tickets, pull over, BUSTED / ESCAPED) through the game's
//    HUD text queue (00419E10), using the wrong-way message's font.
struct PursuitFxConfig {
    bool sirenSafe = true;
    bool sirenBank = true;        // load SND_cop.bnk (NFS4 two-tone siren in slot 6) when it exists
    bool sirenRegion = true;      // PUR11: SND_cop_<fr|de|uk|us>.bnk by track, US wail/yelp alternation
    bool lightBar = true;
    float blinkHz = 4.0f;
    bool lightBarRear = true;     // draw the siren glows a second time facing backwards
    bool quickRace = false;
    bool hud = true;
    int sirenKey = 'H';           // PUR9: the player cop's siren / light bar toggle (the horn key; virtual-key code)
    bool sirenTest = false;       // test: the player cop's siren always on
    int carProbe = 0;             // test: raw car records every N sim ticks -> dx11z_carprobe.bin
    bool hudLevel = false;        // show "PURSUIT LEVEL n" (only with [pursuit] levels=1)
    bool radio = true;            // NFS4 cop radio lines from the extra slots of SND_cop.bnk (tools/audio/build_cop_bank --radio)
    float radioVolume = 1.0f;     // radio voice volume, 1 = the SFX volume setting at full scale (004A98E0 alone gives 65 %)
    float radioDuck = 0.5f;       // siren volume while the radio talks (1 = no ducking)
    bool radio2 = false;          // PUR12 radio (pursuit_radio.cpp) on: PUR5 lines off, duck the siren for it
    int hudDx = 0;                // offsets of the pursuit block from its place (bottom centre)
    int hudDy = 0;
    int hudW = 140;               // block width in HUD units (640 x 480 space)
    int hudCharW = 6;             // label glyph width, to right-align SIREN / PULL OVER
    // PUR14 police car by the racers (user 2026-10-16): the strongest racer's OS1 index (944 Turbo S
    // 196, 993 Carrera 237) above cop_strong_ix -> every cop is the 993 Turbo, else the 930 Turbo; the
    // track's 356 B police car stays for a field at or below cop_356_ix (356 / 914). 0 = the track's list.
    float copStrongIx = 200.0f;
    float cop356Ix = 150.0f;
    bool log = true;
};

void PursuitFx_Configure(const PursuitFxConfig& cfg);
bool PursuitFx_Install();
void PursuitFx_Tick();            // per sim tick (called by the PUR3 scheduler hook)
// PUR11 track region: "uk", "de", "fr" or "us" (sirens; PUR14 radio language too)
const char* PursuitFx_RegionOf(const char* track);

bool PursuitFx_PlayerSiren();   // the player cop's siren / light bar (key)

// PUR14: the police car for track cop id `id` (nfs5.trk +8A) against racers whose strongest
// OS1 index is fieldIx (0 = unknown: unchanged); French ids out (219 993, 131 930, 218 356 B),
// the caller maps them to the German ones.
int PursuitFx_CopFor(int id, float fieldIx);
