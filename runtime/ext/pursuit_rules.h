#pragma once

// PUR3: pursuit rules on top of PU's cop AI (docs/findings/PUR0, PUR1, PUR2).
// PU keeps the wanted flag (perp AI +78, set by the offence detector 00403990)
// and the per-perp level fields (+94 level, +9C level record) but never raises
// the level, never busts and never lets a perp escape. This module runs once
// per simulation tick (wrapping the AI scheduler call 004150A9 -> 00406720):
// escalation by pursuit time (own level records with more cops), bust ->
// pull over -> ticket -> arrest after N tickets, and evade (no chasing cop
// near for a while). Defaults follow NFS4 High Stakes. [pursuit] rules=1.
struct PursuitRulesConfig {
    bool enabled = false;
    // PUR13 ticket meter (user design 2026-10-15), 0..1, full = ticket. With a
    // cop within meter_dist it fills by the car's speed: up to 5 km/h 0.5/s, up
    // to 10 km/h 0.2/s, up to 15 km/h 0.1/s; faster it drains 0.1/s; with no cop
    // that close it drains 0.1/s too.
    float meterDist = 15.0f;
    // PUR14: an AI racer being pulled over (meter filling) loses this share of its speed per
    // rules step (the wreck flag alone let it roll on and drive off); 0 = off.
    float aiStop = 0.0f;
    float meterRate5 = 0.5f;
    float meterRate10 = 0.2f;
    float meterRate15 = 0.1f;
    float meterDrain = 0.1f;      // a cop within meter_dist, the car faster than 15 km/h
    float meterDrainFar = 0.5f;   // no cop within meter_dist
    int arrestTickets = 0;        // 0 = half the laps rounded up (sprint: 1)
    float cooldownS = 14.0f;      // no new ticket (meter or reset) this long after a ticket
    float evadeDist = 250.0f;     // no chasing cop this close ...
    float evadeS = 15.0f;         // ... for this long -> evaded
    float graceS = 20.0f;         // after an evade or arrest the perp is not wanted for this long
    float levelUpS = 45.0f;       // pursuit time per level
    int maxLevel = 4;
    int levelCops[6] = { 2, 2, 3, 3, 4, 4 };   // chasing cop quota per level
    bool speedLimits = true;      // NFS4 per-slice speed limits on the converted HS tracks (else stock 22 m/s)
    float arrestEndS = 8.0f;      // seconds between the arrest and the end of the race (radio line)
    int arrestAction = 1;         // 1 = the perp is out of the race (+B50 = 3, ends it like a knock-out), 0 = log only
    // PUR10: AI racers are hunted too. Stock checks offences only for the human;
    // an AI racer becomes wanted when it speeds within ai_wanted_m of any cop.
    // Told to pull over it coasts to a stop (wreck flag +42C, which cuts the
    // puppet's throttle); arrested it stays stopped and is out of the race.
    bool huntAi = true;
    float aiWantedM = 80.0f;      // speeding counts only this close to a cop (the human too: seen=1)
    bool seen = true;             // the stock detector's speeding needs a cop within ai_wanted_m
    // Stock offences besides speeding (user: only speeding starts a pursuit):
    // 2 = oncoming lane (racers use both lanes) - off; 3 = any touch of a cop (a
    // cop bumping a car on the grid made it wanted) - off; 4 = a hard hit, kept
    // only when this car was the faster one (it rammed the cop).
    bool oncomingOffence = false;
    bool touchOffence = false;
    // PUR13 pursuit mode (user 2026-10-15): one level, the highest, from the
    // start; every racer is wanted from the start (cops hunt at once, after
    // an evade only for grace_s not); a pursuit of a car counts (HUD, radio,
    // evade) once a cop chasing it is within engage_m; arrest_tickets 0 =
    // laps + 1 with lag_back, else half the laps rounded up (point to point = 1).
    bool levels = false;          // false: fixed at max_level, no escalation
    bool splitCops = true;        // cop quota per wanted car = cops / wanted cars (rounded up)
    bool wantedFromStart = false; // true: no offence needed (no calm phase before the pursuit)
    float engageM = 120.0f;
    // PUR13: a reset (respawn) of a wanted car with a cop within reset_ticket_m
    // is an immediate ticket (not within cooldown_s of the last one).
    float resetTicketM = 60.0f;
    // NFS4: a ticket ends the pursuit; the car is wanted again only for a new
    // offence, and not within grace_ticket_s (time to drive away from the cop).
    float graceTicketS = 10.0f;
    float debugResetS = 0.0f;     // test: reset the human's car every this many sim seconds (0 = off)
    bool perf = false;            // log the time of the AI scheduler and our tick
    bool log = true;
};

// What a HUD needs (PUR4).
struct PursuitState {
    bool wanted = false;
    bool inPursuit = false;
    bool pullingOver = false;
    bool arrested = false;
    int level = 0;
    int tickets = 0;
    int ticketLimit = 0;          // tickets that mean arrest
    float pullOverLeftS = 0;      // unused since the meter
    float meter = 0;              // ticket meter 0..1
    float evadeProgress = 0;      // 0..1 towards an evade
    int lastEvent = 0;            // 1 pull over, 2 ticket, 3 arrested, 4 evaded
    float lastEventAgoS = 1e9f;
    unsigned eventSeq = 0;        // +1 on every event (pull over, ticket, arrest, evade)
    float pursuitS = 0;           // time in pursuit in this race (every pursuit, evades between them)
};

void PursuitRules_Configure(const PursuitRulesConfig& cfg);
bool PursuitRules_Wanted();
bool PursuitRules_Install();
bool PursuitRules_Get(int carIndex, PursuitState* out);
bool PursuitRules_Held(int carIndex);
// PUR9 phase 2, the player as a cop (class HumanCop, +52C 0x200): the human cop's
// car (0 = none), and the result for the cop team: 0 open, 1 every racer out
// (cops win), 2 a racer finished (cops lose).
int PursuitRules_HumanCop();
int PursuitRules_CopResult();   // the rules stop this car (pulled over, held, arrested)
