#pragma once

// PUR9 phase 1: the Hot Pursuit entry of the Single Player menu
// (docs/findings/PUR9-hot-pursuit-menu.md).
//
// The frontend side is plain data: FEData/Layouts/singleplayer.lay gets a fourth
// mode button (callback SETTYPEHOTPURSUIT, destination hotpursuit) and
// FEData/Layouts/HotPursuit.lay is QuickRace.lay without the two opponent
// comboboxes. Every screen is a generic window built from <name>.lay
// (004E0F90), so the new screen needs no code. The wrapper adds:
//  - the command: the FE command dispatcher (0050D6D0) is detoured;
//    SETTYPEHOTPURSUIT sets the flag, runs SETTYPEQUICKRACE (Game.GameType 0,
//    car lists) and forces Game.NumOpponents = 2 and OpponentCar.Car = entry 0
//    ("similar" with OS1), saving the player's values; any other SETTYPE
//    command clears the flag and puts the saved values back;
//  - the strings: GetString (004E06D0) is detoured at its entry, so it also
//    sees the calls HS8 / N1 repointed, and serves ids 30101..30103;
//  - the way back: after a race with Game.GameType 0 the frontend reopens the
//    "quickrace" screen by name (004D4FB2 / 004D4FC9 / 004D4FD4); the three
//    immediates point at a buffer that says "hotpursuit" while the flag is set.

struct HotPursuitMenuConfig {
    bool enabled = true;   // [pursuit] hp_menu
    bool log = true;       // [pursuit] log
    bool test = false;     // [pursuit] hp_menu_test: drive the frontend through the menu once (diagnostic)
    // [pursuit] hp_exclude_tracks: track dirs left out of the track lists while Hot Pursuit is
    // selected (user 2026-10-16: GT1-3 have no speed limit in NFS4, so no pursuit there)
    char excludeTracks[128] = "gt1,gt2,gt3";
};

void HotPursuitMenu_Configure(const HotPursuitMenuConfig& cfg);
bool HotPursuitMenu_Wanted();
bool HotPursuitMenu_Install();

// True from the moment the player picks Hot Pursuit in the Single Player menu
// until another SETTYPE command (Quick Race, Knockout, career, multiplayer...)
// is chosen. It stays set through the race and back to the setup screen.
bool HotPursuit_Selected();

// PUR9 phase 2: the player's car decides the team; a police car means 3 AI
// racers (the race setup asks for Game.NumOpponents after the player's car).
void HotPursuit_SetOpponents(int n);

// Game.NumOpponents as the race setup will read it (-1 = no accessor).
int HotPursuit_NumOpponents();
