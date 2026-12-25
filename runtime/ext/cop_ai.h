#pragma once

// PUR2: a chasing AI cop that keeps up with its target. PU's cop is a traffic
// puppet with a chase brain bolted on (docs/findings/PUR1-cop-ai.md): its
// formation slots sit ahead of the perp, the speed target is a step function of
// the perp's lagged speed, it has no corner planning, it re-decides its travel
// direction 16 times a second with no hold-off, a lane-mask test sends it into
// "recover" and it despawns 216 m from a stale anchor car. The stock chase update
// (AIState_Chase vtable 005B26C8[0] = 0040CF70) still runs for its bookkeeping;
// afterwards this module overwrites what the puppet physics reads: direction
// (+EAC), speed set-point (+EB8), lateral target and gain (+1078/+107C) and the
// power / top-speed multipliers (+1098/+109C). [pursuit] cop_ai=1 enables it.
struct CopAiConfig {
    bool enabled = false;
    bool lagFree = true;          // chase perception filter 005CBEDC -> 1.0 (no lag)
    bool noRecover = true;        // keep the barrier counter S+90 at 0 (no state 9)
    bool anchorTarget = true;     // despawn reference +ED4 = the chased car
    float despawnM = 300.0f;      // 005B25C8 (stock 216)
    float holdoffS = 3.0f;        // minimum time between two direction changes
    float confirmS = 0.5f;        // a new direction must be wanted this long
    float followMinSpeed = 5.0f;  // slower target: drive at it instead of following
    float rearGap = 7.0f;         // slot 0 aims this far behind the target (rammer)
    float backGap = 16.0f;        // slots 3+ aim this far behind
    float sideGap = 1.0f;         // slots 1/2 ride alongside with this clearance
    float stopGap = 6.0f;         // stop this far from a slow target
    float aheadWaitM = 80.0f;     // a slow target this close behind the cop: stop and block, no U-turn
    float aheadWaitS = 3.0f;      // ... for at most this long; then turn and drive at it
    float kp = 0.6f;              // speed set-point per metre of gap (1/s)
    float dvFwd = 20.0f;          // max set-point above the target's speed (m/s)
    float dvBack = 8.0f;          // max set-point below the target's speed (m/s)
    float farGap = 60.0f;         // further behind: flat out (corner cap still applies)
    float boostGap = 15.0f;       // further behind: power x boostPower, top speed x boostSpeed
    float boostPower = 1.2f;      // user 2026-10-15: power x1.2 at most (was 5: cops flew)
    float chasePower = 1.2f;      // power multiplier while in position
    float boostSpeed = 1.2f;
    float ramPower = 1.2f;        // slot 0 close behind the target (push)
    float cornerMargin = 1.5f;    // curvature cap: x the puppet's lateral grip (+1084); the centre
                                  // line is tighter than the racing line, so > 1
    float trailSlack = 3.0f;      // on slices the target drove in the last trailMaxAge s:
    float trailMaxAge = 30.0f;    //   cap = the target's speed there + trailSlack (m/s)
    float trailSlackPerM = 0.03f; // + this per metre the cop is behind its slot ...
    float trailSlackMax = 4.0f;   //   ... up to this much more
    float brakeDecel = 8.0f;      // m/s^2 assumed for the braking look-ahead
    float lookaheadM = 200.0f;
    float ramHoldS = 2.5f;        // slot 0: hold position this long, then
    float ramAttackS = 2.5f;      //   drive into the target's rear for this long (0 = never)
    float sideHoldS = 3.0f;       // slots 1/2: ride alongside this long, then
    float sidePushS = 1.5f;       //   lean into the target's side for this long (0 = never)
    float stunS = 2.5f;           // a cop wrecked by a heavy hit (+42C = 1, set by 00494500 and never
                                  // cleared for cops) is disabled this long, then drives again
    float trailLineGap = 15.0f;   // further behind than this: steer along the target's own line
    float farGripGap = 60.0f;     // further behind than this (out of sight): lateral grip +1084
    float farGrip = 1.4f;         //   x this, so the puppet keeps up on twisty roads
    float chaseGrip = 1.25f;      // lateral grip multiplier while chasing (police-tuned car)
    // Roles around one target (PUR10): the most advanced cop blocks (passes,
    // merges onto the target's line ahead of it and brakes), the next rides
    // alongside on the side with more road, the rearmost rams; a lone cop
    // alternates ramming (solo_rear_s) with a block attempt (solo_block_s).
    int boxLevel = 0;             // perp level (+94) from which a cop blocks ahead
    float blockGap = 10.0f;       // block position: centre distance ahead of the target
    float brakeCheck = 0.8f;      // a blocker at the target's bumper slows to this x the target's speed
    float brakeDv = 0.0f;         // > 0: a blocker at the bumper drives this much slower instead (rolling block; worse in race_test)
    // PIT: the side cop's attack (and every other attack of a lone rear cop)
    // puts its nose at the target's rear quarter and steers into it.
    bool pit = true;
    float pitPushS = 1.5f;        // steering into the rear quarter this long
    float pitOverlap = 2.5f;      // lateral aim inside the target (m)
    // PIT assist: when the push touches the rear quarter of a car on real
    // physics, its yaw rate (+38C, 0.149 per rad/s of heading change) gets
    // this much once, turning the nose towards the cop (0 = contact only).
    float pitYaw = 0.5f;
    float blockLead = 0.4f;       // a blocker aims where the target's lateral motion takes it in this many seconds
    float soloRearS = 5.0f;
    float soloBlockS = 10.0f;
    int roadblockLevel = 3;       // perp level (+94) from which a far-behind cop jumps ahead as a roadblock (0 = off)
    float roadblockFromM = 150.0f;//   only a cop at least this far behind (out of sight) ...
    float roadblockAheadM = 220.0f;//  ... placed this far ahead of the target, across its lane
    float roadblockHoldS = 25.0f; //   held at most this long
    float roadblockCooldownS = 30.0f;
    float roadblockReleaseM = 15.0f; // released when the target is this close (or has passed)
    // PUR13 spawn director (pursuit races only, RACE_TYPE 1): the cops are placed
    // by the wrapper instead of the .cop points. The first ones start behind the
    // grid, ahead_cops of them wait ahead along the track as a roadblock pair; a
    // cop that dropped out (despawned) comes back as an ambush ahead of the
    // leading racer.
    bool director = true;
    int aheadCops = 2;
    float aheadFrac = 0.4f;       // roadblock pair this far along the lap (circuit) / the rest of the route (sprint) ...
    float aheadMaxM = 1500.0f;    // ... but at most this far ahead of the leader
    float aheadMinM = 400.0f;
    // Circuit (user 2026-10-16: on a lap race the cops just stood behind the grid while the
    // field drove off): circuit_grid cops start behind the grid, the others are spread
    // evenly around the lap (no roadblock pair); a cop with nobody to chase patrols the lap
    // in the race direction on the right side at patrol_kmh, so the racers come up behind it.
    bool circuitSpread = true;
    int circuitGrid = 1;
    float patrolKmh = 70.0f;      // 0 = the stock patrol / silent hunt
    float patrolSideM = 2.0f;     // patrol lane: this far right of the racers' line ...
    float patrolEdgeM = 4.0f;     // ... and at least this far from the slice's right edge
    float patrolGain = 15.0f;     // weight of the patrol's lateral target (+107C) against the lane logic (00402790)
    bool lineEdges = true;
    bool forceLat = true;         // a cop's lateral target +1078 always wins the puppet's lane test (00402790)
    int latDebug = 0;             // test: log this car's lateral state (ed0 / eb4 / 1078) twice a second        // road edges centred on the racers' line where it is outside the slice lanes
    // A stuck cop (wants to drive, moved < 5 m in 5 s) gets the game's respawn on its slice; stuck again
    // there within 20 s, it is put on the racers' line stuck_move_m further on (no racer within
    // stuck_seen_m of either spot); 0 = respawn only.
    float stuckMoveM = 25.0f;
    float stuckSeenM = 80.0f;
    // PUR14 encounters (user 2026-10-16: cops ahead escorted the racers; catching three in a lap is
    // hard): a cop ahead of its target on a circuit (target behind it on the route within
    // encounter_m) prepares a meeting. 0 off, 1 roadblock (stops and turns across the target's lane,
    // no teleport), 2 rolling block (crawls ahead, matches the target's speed in its lane, brake check),
    // 3 head-on (turns round and drives at it), 4 mixed: 1 / 2 by cop, 3 once the target has been
    // in pursuit head_on_after_s.
    int encounter = 0;
    float encounterM = 600.0f;
    float rbSetupM = 300.0f;
    float rbHoldS = 25.0f;
    float rollKmh = 40.0f;        // rolling block: crawl speed until the target is roll_go_m behind
    float rollGoM = 70.0f;
    float rollBrakeM = 9.0f;      // ... brake check once it is this close behind
    float rollBrakeS = 2.0f;
    float rollBrake = 0.5f;       //   down to this x its speed
    float headOnAfterS = 60.0f;
    float headOnKmh = 70.0f;
    float lateRamS = 0.0f;        // > 0: after this much pursuit the rear cop rams without pauses
    // (4 = mixed above; 5 = roadblocks, head-on once the target has been in pursuit head_on_after_s)
    float rbApproachKmh = 30.0f;  // roadblock: crawl until the target is rb_setup_m behind
    float encounterMinM = 150.0f; // no roadblock / head-on set up closer than this (no time to)
    // lag_back (circuit, user 2026-10-16): a lagging cop does not patrol on and wait for the field;
    // it turns back and drives flat out against the race at the first racer coming, braking so that
    // it stops rb_setup_m before it, and sets up the roadblock there (needs encounter=1).
    bool lagBack = true;
    // An AI racer (puppet) that hits an encounter cop faster than ai_crash_kmh is wrecked for
    // ai_crash_s (+42C), as a car on real physics would be; 0 = off (the player is never touched).
    float aiCrashKmh = 0.0f;
    float aiCrashS = 2.5f;
    // A target the rules hold (pulled over: the ticket meter fills only with a cop within 15 m):
    // every cop within converge_m drives up to stop_gap of it, a cop ahead of it too (no waiting).
    float convergeM = 0.0f;
    // A cop within attend_m of a held racer stays with it (whatever racer the stock AI gave it)
    // until the meter is done: the meter drains as soon as no cop is within 15 m.
    float attendM = 0.0f;
    float respawnBehindM = 300.0f;// a cop back in purgatory (rare: no despawn in a pursuit race) returns this far behind the last racer
    float respawnDelayS = 2.0f;
    // Lagging cop (PUR9 design): no racer within lag_m of it. Sprint: full power
    // after the leading racer (top speed x lag_speed); circuit: it turns back and,
    // meeting a racer within ambush_turn_m, waits for it on the racers' line.
    // A cop ahead of every racer on a sprint waits the same way.
    float lagM = 250.0f;
    float lagExitM = 150.0f;
    float lagSpeed = 1.2f;        // top speed multiplier allowed while catching up ...
    float lagDv = 100.0f;         // ... above the fastest racer (m/s); user 2026-10-15: no racer cap (cops too slow)
    float ambushTurnM = 350.0f;
    float ambushReleaseM = 130.0f;// an ambush cop at the roadside drives off when a racer is this close behind it
    float ambushHoldS = 150.0f;   // ... or after this long
    // PUR13 side shove (user request): the side cop gets alongside on the side
    // with more road, level with the target's front half, and steers into it,
    // pushing it to the near edge and into the wall. With a car on real physics
    // the contact gets an assist: lateral velocity into the push (m/s^2, cap).
    int sideAttack = 2;           // side cop's attack: 0 PIT, 1 shove, 2 alternate
    bool shove = true;
    float shoveS = 2.5f;
    float shoveOverlap = 2.5f;
    float shoveAccel = 12.0f;
    float shoveMaxV = 5.0f;
    // PUR13 pounce: when the target loses crash_drop of its speed within a
    // second (a wall, a spin), every cop drives straight at it for pounce_s.
    float crashDrop = 0.35f;
    float pounceS = 3.0f;
    // PUR9 "change cop car" (NFS4): a key swaps the player's cop with the next AI cop
    // (position, heading, speed) - seamless when the AI cops use the player's model.
    int swapKey = 'N';            // virtual-key code (letters = their capital ASCII)
    bool swapAny = false;         // test: allow it when the player is a racer too
    float swapTestS = 0.0f;       // test: swap every this many sim seconds (0 = off)
    bool realPhysics = false;     // PUR8 experiment: a chasing cop drives like an AI-driven player car
                                  // (real physics 0049FD30 + control 004991E0 with the racers' driver),
                                  // its target speed capped by the pursuit governor
    bool log = true;
    bool dumpCaps = false;        // write dx11z_copcaps.csv (slice, x, z, kappa, corner speed) once
};

void CopAi_Configure(const CopAiConfig& cfg);
void CopAi_Tick();
unsigned CopAi_Roadblocks();       // roadblocks placed so far (for the radio)
void CopAi_NetRoadblocks(int from, uint8_t count);   // HPNET1: ... by the player whose game runs the police
void CopAi_TakeOver(int car, bool road);             // HPNET1: this game runs that cop from now on
void CopAi_PullOver(int car);
int CopAi_LastSwapTick();         // sim tick of the last change-cop-car swap (its jump is not a reset)      // steer a stopping (puppet) car to the race's right-hand roadside
bool CopAi_Wanted();
bool CopAi_LagBack();               // lagging cops drive back to block (the arrest limit follows it)
bool CopAi_Install();
