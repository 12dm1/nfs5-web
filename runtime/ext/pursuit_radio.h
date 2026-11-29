#pragma once

// PUR12: NFS4 High Stakes style cop radio exchanges (docs/findings/PUR12-radio-dialogue.md).
//
// The phrases live in their own race sound bank GameData/Sounds/SND_radio.bnk (UK accent:
// SND_radio_uk.bnk on the hills / uk tracks, SND_radio_de.bnk on the German and SND_radio_fr.bnk
// on the French tracks), built by tools/audio/build_radio_bank.py, which
// also generates radio_phrases.h (slot -> group, voice, unit number, colour, length, text).
//
// The bank is loaded with the game's own AudioCmn_LoadBank 004A6C90(name, 4) right after
// the race banks (004A8CD0), into race bank table entry 4 (006564E0: handle, +8 data,
// +C size), which no stock code uses. The race teardown 004A8A80 -> 004A6B80 frees every
// entry 0..6 (unregister + free), so ours goes with SND_coll: no own free, no leak, no
// double free. Lines are played 2D like the game's own SFX:
// 004A98E0(handle, slot, pan 0, vol 0x7F, bend 0x40, rate 0x10000, prio 0x7F), then the
// voice volume is set to the SFX volume x volume (00566340), one voice at a time.
//
// The sequencer runs per sim tick: its own hook on the odd-tick race audio update
// (004150E3 -> 004A8120), and Radio_Tick() may also be called from elsewhere (a second call
// in the same sim tick does nothing).
struct PursuitRadioConfig {
    bool enabled = false;         // [pursuit] radio2=1
    bool autoEvents = true;       // [pursuit] radio2_auto: watch PursuitRules / CopAi and call
                                  // Radio_Exchange itself (set 0 when the pursuit code calls it)
    float volume = 1.0f;          // [pursuit] radio2_volume: 1 = the SFX volume setting at full scale
    int gapMinMs = 150;           // [pursuit] radio2_gap_ms = min,max: pause between two lines
    int gapMaxMs = 300;
    bool clicks = true;           // [pursuit] radio2_clicks: squelch clicks around radio lines
    int accent = 0;               // [pursuit] radio2_accent: 0 by the track's country (PUR11 siren
                                  // regions: UK, German, French, else US), 1 US, 2 UK, 3 German, 4 French
    int callsign = 0;             // [pursuit] radio2_callsign: 0 random per race, 1 "Central" units
                                  // (217..371, officerA-C), 2 "County" units (20..51, officerD-F)
    int pan = 0x1400;             // [pursuit] radio2_pan: cops this far right, dispatch as far left
                                  // (004A98E0 pan: 0 centre, 0x3FFF right, 0xC000 left; 0 = mono)
    float chatterS = 35.0f;       // [pursuit] radio2_chatter_s: status call after this long without
                                  // radio during a pursuit (0 = never)
    int arrestTickets = 3;        // [pursuit] arrest_tickets (same key as PUR3): last-warning line
    bool log = true;
};

// What an exchange is about (HS event builders in brackets, nfshs.exe).
enum RadioKind {
    RK_PURSUIT_START = 0,  // call-in, go ahead, suspect description (+speed), all units broadcast (00414760)
    RK_REACQUIRE,          // "I see him" + description (00414D80)
    RK_BACKUP,             // "Requesting backup", "All available units, Unit NNN is requesting backup",
                           // a second unit answers "I'm en route" (00414FA0 + 004151F0)
    RK_ROADBLOCK_REQUEST,  // "Request permission to set up a roadblock" / "... has been granted" (004154E0)
    RK_ROADBLOCK_SET,      // "The roadblock is in place" / "All units, a roadblock has been set up" (004157E0)
    RK_EVADE,              // "I've lost sight of the suspect" + ack (00414C70)
    RK_SUSPECT_CRASHED,    // "The suspect has crashed" (00415B30)
    RK_COP_DISABLED,       // "My vehicle is out of commission" + "A wrecker is en route" (004158D0)
    RK_PULL_OVER,          // megaphone to the suspect: "Police! Pull over!" (cut from HS: copspch.bnk 0-9)
    RK_TICKET,             // to the suspect at the stop: "This is a warning ..." / last warning (copspchN 32-40)
    RK_ARREST,             // to the suspect: "You are under arrest ..." then radio "Suspect in custody" + ack
    RK_STATUS,             // dispatch asks "Unit NNN, what is your status?", the cop answers with the speed
    RK_ROADBLOCK_RUN,      // "The Porsche has run the roadblock" (00415C10)
    RK_NOT_STOPPING,       // the suspect ignored a pull over: "The suspect is not responding"
    RK_COUNT
};

void PursuitRadio_Configure(const PursuitRadioConfig& cfg);
bool PursuitRadio_Install();

// Queues one exchange. copCarIndex / suspectCarIndex are car indices (car+520); a cop index
// < 0 picks the nearest cop chasing the suspect (or a unit that is not on the road). Returns
// false when the radio is off, the bank is not loaded, the kind is cooling down or a more
// important exchange is talking. Pull over / ticket / arrest cut whatever plays.
bool Radio_Exchange(int kind, int copCarIndex, int suspectCarIndex);
void Radio_Tick();                // per sim tick; idempotent within one sim tick
void Radio_Stop();                // cut the current line and drop the queue
bool Radio_Talking();             // a radio line is playing now (siren ducking)
bool Radio_Ready();               // SND_radio is loaded for this race
