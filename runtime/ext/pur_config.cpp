// nfs5-web PUR-W: the pursuit's settings and its start-up order, as the PC wrapper's thrash_exports.cpp reads them from
// dx11z.ini [pursuit] (the PC install's values as of 2026-11-29 below). Env PUR_<key>=<value> (?env= on a dev server)
// overrides a key, e.g. PUR_quick_race=1 makes every Quick Race a pursuit; PURSUIT=0 leaves the pursuit out entirely.
#include "pur_compat.h"
#include "cop_ai.h"
#include "pursuit_rules.h"
#include "pursuit_fx.h"
#include "pursuit_radio.h"
#include "hot_pursuit_menu.h"

static const char kIni[] =
    "cop_ai=1\n" "rules=1\n" "fx=1\n" "quick_race=0\n" "hp_menu=1\n" "eight_cars=1\n" "perf=0\n"
    "hud_dx=0\n" "hud_dy=0\n" "hud_line=20\n" "circuit_spread=1\n" "circuit_grid=1\n" "patrol_kmh=70\n"
    "encounter=1\n" "ai_crash_kmh=60\n" "ai_stop=0.15\n" "converge_m=80\n" "attend_m=40\n"
    "cop_strong_ix=200\n" "cop_356_ix=150\n" "force_lat=1\n" "line_edges=1\n" "stuck_move_m=25\n"
    "lag_back=1\n" "arrest_tickets=0\n" "hp_exclude_tracks=gt1,gt2,gt3\n" "arrest_action=1\n"
    "radio=0\n" "radio2=1\n" "radio2_accent=0\n";

void Log(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fprintf(stderr, "[pur] %s\n", buf);
}

bool ReadIniString(const char* section, const char* key, char* out, size_t size) {
    if (strcmp(section, "pursuit") != 0) return false;
    char env[96];
    snprintf(env, sizeof env, "PUR_%s", key);
    const char* e = getenv(env);
    if (e) { snprintf(out, size, "%s", e); return true; }
    const size_t kl = strlen(key);
    for (const char* p = kIni; *p;) {
        const char* nl = strchr(p, '\n');
        if (!nl) break;
        if ((size_t)(nl - p) > kl && !strncmp(p, key, kl) && p[kl] == '=') {
            const size_t n = (size_t)(nl - p) - kl - 1;
            snprintf(out, size, "%.*s", (int)n, p + kl + 1);
            return true;
        }
        p = nl + 1;
    }
    return false;
}

int ReadIniInt(const char* section, const char* key, int def) {
    char v[64];
    return ReadIniString(section, key, v, sizeof v) ? atoi(v) : def;
}

static int VirtualKey(const char* kv, int def) {
    if (!kv[0]) return def;
    return (kv[1] == 0 && kv[0] >= 'a' && kv[0] <= 'z') ? kv[0] - 32 : (kv[1] == 0 ? kv[0] : (int)strtol(kv, nullptr, 0));
}

extern "C" void pur_init(void) {
    {
        const char* off = getenv("PURSUIT");
        if (off && *off == '0') { Log("PUR-W: off (PURSUIT=0)"); return; }
    }
    {
        HotPursuitMenuConfig hm;
        hm.enabled = ReadIniInt("pursuit", "hp_menu", 1) != 0;
        hm.log     = ReadIniInt("pursuit", "log", 1) != 0;
        char ex[128] = {};
        if (ReadIniString("pursuit", "hp_exclude_tracks", ex, sizeof ex))
            snprintf(hm.excludeTracks, sizeof hm.excludeTracks, "%s", strcmp(ex, "-") == 0 ? "" : ex);
        HotPursuitMenu_Configure(hm);
        if (HotPursuitMenu_Wanted()) HotPursuitMenu_Install();
    }
    {
        CopAiConfig ca;
        char v[32] = {};
        auto f = [&](const char* key, float& out) {
            if (ReadIniString("pursuit", key, v, sizeof v)) out = (float)atof(v);
        };
        ca.enabled      = ReadIniInt("pursuit", "cop_ai", 0) != 0;
        ca.lagFree      = ReadIniInt("pursuit", "lag_free", 1) != 0;
        ca.noRecover    = ReadIniInt("pursuit", "no_recover", 1) != 0;
        ca.anchorTarget = ReadIniInt("pursuit", "anchor_target", 1) != 0;
        ca.log          = ReadIniInt("pursuit", "log", 1) != 0;
        f("despawn_m", ca.despawnM);       f("holdoff_s", ca.holdoffS);
        f("confirm_s", ca.confirmS);       f("follow_min_speed", ca.followMinSpeed);
        f("rear_gap", ca.rearGap);         f("back_gap", ca.backGap);
        f("side_gap", ca.sideGap);         f("stop_gap", ca.stopGap);
        f("kp", ca.kp);                    f("dv_fwd", ca.dvFwd);
        f("dv_back", ca.dvBack);           f("far_gap", ca.farGap);
        f("boost_gap", ca.boostGap);       f("boost_power", ca.boostPower);
        f("boost_speed", ca.boostSpeed);   f("ram_power", ca.ramPower);
        f("chase_power", ca.chasePower);
        f("corner_margin", ca.cornerMargin); f("brake_decel", ca.brakeDecel);
        f("lookahead_m", ca.lookaheadM);
        f("trail_slack", ca.trailSlack);   f("trail_max_age", ca.trailMaxAge);
        f("ram_hold_s", ca.ramHoldS);      f("ram_attack_s", ca.ramAttackS);
        f("side_hold_s", ca.sideHoldS);    f("side_push_s", ca.sidePushS);
        f("stun_s", ca.stunS);
        f("trail_slack_per_m", ca.trailSlackPerM); f("trail_slack_max", ca.trailSlackMax);
        f("trail_line_gap", ca.trailLineGap);
        f("ahead_wait_m", ca.aheadWaitM);
        f("ahead_wait_s", ca.aheadWaitS);
        f("far_grip_gap", ca.farGripGap);  f("far_grip", ca.farGrip);
        f("chase_grip", ca.chaseGrip);
        ca.roadblockLevel = ReadIniInt("pursuit", "roadblock_level", ca.roadblockLevel);
        f("roadblock_from_m", ca.roadblockFromM); f("roadblock_ahead_m", ca.roadblockAheadM);
        f("roadblock_hold_s", ca.roadblockHoldS); f("roadblock_cooldown_s", ca.roadblockCooldownS);
        f("roadblock_release_m", ca.roadblockReleaseM);
        ca.boxLevel = ReadIniInt("pursuit", "box_level", ca.boxLevel);
        f("block_gap", ca.blockGap);       f("brake_check", ca.brakeCheck);
        f("solo_rear_s", ca.soloRearS);    f("solo_block_s", ca.soloBlockS);
        f("brake_dv", ca.brakeDv);         f("block_lead", ca.blockLead);
        ca.pit = ReadIniInt("pursuit", "pit", ca.pit ? 1 : 0) != 0;
        ca.director = ReadIniInt("pursuit", "director", ca.director ? 1 : 0) != 0;
        ca.aheadCops = ReadIniInt("pursuit", "ahead_cops", ca.aheadCops);
        f("ahead_frac", ca.aheadFrac);
        f("ahead_max_m", ca.aheadMaxM);
        f("ahead_min_m", ca.aheadMinM);
        ca.circuitSpread = ReadIniInt("pursuit", "circuit_spread", ca.circuitSpread ? 1 : 0) != 0;
        ca.circuitGrid = ReadIniInt("pursuit", "circuit_grid", ca.circuitGrid);
        f("patrol_kmh", ca.patrolKmh);
        f("patrol_side_m", ca.patrolSideM);
        f("patrol_edge_m", ca.patrolEdgeM);
        f("stuck_move_m", ca.stuckMoveM);
        f("stuck_seen_m", ca.stuckSeenM);
        f("patrol_gain", ca.patrolGain);
        ca.latDebug = ReadIniInt("pursuit", "lat_debug", 0);
        ca.forceLat = ReadIniInt("pursuit", "force_lat", ca.forceLat ? 1 : 0) != 0;
        ca.lineEdges = ReadIniInt("pursuit", "line_edges", ca.lineEdges ? 1 : 0) != 0;
        ca.encounter = ReadIniInt("pursuit", "encounter", ca.encounter);
        ca.lagBack = ReadIniInt("pursuit", "lag_back", ca.lagBack ? 1 : 0) != 0;
        f("encounter_m", ca.encounterM);   f("rb_setup_m", ca.rbSetupM);   f("rb_hold_s", ca.rbHoldS);
        f("roll_kmh", ca.rollKmh);         f("roll_go_m", ca.rollGoM);     f("roll_brake_m", ca.rollBrakeM);
        f("roll_brake_s", ca.rollBrakeS);  f("roll_brake", ca.rollBrake);
        f("head_on_after_s", ca.headOnAfterS); f("head_on_kmh", ca.headOnKmh);
        f("late_ram_s", ca.lateRamS);
        f("rb_approach_kmh", ca.rbApproachKmh); f("encounter_min_m", ca.encounterMinM);
        f("ai_crash_kmh", ca.aiCrashKmh);  f("ai_crash_s", ca.aiCrashS);
        f("converge_m", ca.convergeM);     f("attend_m", ca.attendM);
        f("respawn_behind_m", ca.respawnBehindM);
        f("lag_m", ca.lagM);
        f("lag_exit_m", ca.lagExitM);
        f("lag_speed", ca.lagSpeed);
        f("lag_dv", ca.lagDv);
        { char kv[16] = {}; if (ReadIniString("pursuit", "swap_key", kv, sizeof kv)) ca.swapKey = VirtualKey(kv, ca.swapKey); }
        ca.swapAny = ReadIniInt("pursuit", "swap_any", 0) != 0;
        f("swap_test_s", ca.swapTestS);
        f("ambush_turn_m", ca.ambushTurnM);
        f("respawn_delay_s", ca.respawnDelayS);
        f("ambush_release_m", ca.ambushReleaseM);
        f("ambush_hold_s", ca.ambushHoldS);
        ca.sideAttack = ReadIniInt("pursuit", "side_attack", ca.sideAttack);
        ca.shove = ReadIniInt("pursuit", "shove", ca.shove ? 1 : 0) != 0;
        f("shove_s", ca.shoveS);
        f("shove_overlap", ca.shoveOverlap);
        f("shove_accel", ca.shoveAccel);
        f("shove_max_v", ca.shoveMaxV);
        f("crash_drop", ca.crashDrop);
        f("pounce_s", ca.pounceS);
        f("pit_push_s", ca.pitPushS);      f("pit_overlap", ca.pitOverlap);
        f("pit_yaw", ca.pitYaw);
        CopAi_Configure(ca);
        if (CopAi_Wanted()) CopAi_Install();
    }
    {
        PursuitRulesConfig pr;
        char v[64] = {};
        auto f = [&](const char* key, float& out) {
            if (ReadIniString("pursuit", key, v, sizeof v)) out = (float)atof(v);
        };
        pr.enabled       = ReadIniInt("pursuit", "rules", 0) != 0;
        pr.log           = ReadIniInt("pursuit", "log", 1) != 0;
        pr.arrestTickets = ReadIniInt("pursuit", "arrest_tickets", pr.arrestTickets);
        pr.maxLevel      = ReadIniInt("pursuit", "max_level", pr.maxLevel);
        pr.arrestAction  = ReadIniInt("pursuit", "arrest_action", pr.arrestAction);
        pr.speedLimits   = ReadIniInt("pursuit", "speed_limits", 1) != 0;
        f("meter_dist", pr.meterDist);     f("meter_rate5", pr.meterRate5);
        f("ai_stop", pr.aiStop);
        f("meter_rate10", pr.meterRate10); f("meter_rate15", pr.meterRate15);
        f("meter_drain", pr.meterDrain);   f("cooldown_s", pr.cooldownS);
        f("meter_drain_far", pr.meterDrainFar);
        f("evade_dist", pr.evadeDist);     f("evade_s", pr.evadeS);
        f("grace_s", pr.graceS);           f("level_up_s", pr.levelUpS);
        f("arrest_end_s", pr.arrestEndS);
        pr.huntAi = ReadIniInt("pursuit", "hunt_ai", pr.huntAi ? 1 : 0) != 0;
        f("ai_wanted_m", pr.aiWantedM);
        pr.levels = ReadIniInt("pursuit", "levels", pr.levels ? 1 : 0) != 0;
        pr.wantedFromStart = ReadIniInt("pursuit", "wanted_from_start", pr.wantedFromStart ? 1 : 0) != 0;
        f("engage_m", pr.engageM);
        pr.perf = ReadIniInt("pursuit", "perf", 0) != 0;
        f("reset_ticket_m", pr.resetTicketM);
        f("grace_ticket_s", pr.graceTicketS);
        f("debug_reset_s", pr.debugResetS);
        pr.seen = ReadIniInt("pursuit", "seen", pr.seen ? 1 : 0) != 0;
        pr.oncomingOffence = ReadIniInt("pursuit", "oncoming_offence", 0) != 0;
        pr.touchOffence = ReadIniInt("pursuit", "touch_offence", 0) != 0;
        if (ReadIniString("pursuit", "level_cops", v, sizeof v)) {     // e.g. 2,2,3,3,4,4
            char* p = v;
            for (int i = 0; i < 6 && *p; ++i) {
                pr.levelCops[i] = atoi(p);
                while (*p && *p != ',') ++p;
                if (*p == ',') ++p;
            }
        }
        if (pr.maxLevel > 5) pr.maxLevel = 5;
        PursuitRules_Configure(pr);
        if (PursuitRules_Wanted()) PursuitRules_Install();
    }
    if (ReadIniInt("pursuit", "fx", 0) != 0) {
        PursuitFxConfig fx;
        char v[32] = {};
        fx.sirenSafe = ReadIniInt("pursuit", "siren_safe", 1) != 0;
        fx.sirenBank = ReadIniInt("pursuit", "siren_bank", 1) != 0;
        fx.sirenRegion = ReadIniInt("pursuit", "siren_region", 1) != 0;
        fx.lightBar  = ReadIniInt("pursuit", "light_bar", 1) != 0;
        fx.lightBarRear = ReadIniInt("pursuit", "light_bar_rear", 1) != 0;
        if (ReadIniString("pursuit", "blink_hz", v, sizeof v)) fx.blinkHz = (float)atof(v);
        fx.quickRace = ReadIniInt("pursuit", "quick_race", 0) != 0;
        fx.hud       = ReadIniInt("pursuit", "hud", 1) != 0;
        fx.hudLevel  = ReadIniInt("pursuit", "levels", 0) != 0;
        fx.radio     = ReadIniInt("pursuit", "radio", 1) != 0;
        fx.radio2    = ReadIniInt("pursuit", "radio2", 0) != 0;
        fx.sirenTest = ReadIniInt("pursuit", "siren_test", 0) != 0;
        { char kv[16] = {}; if (ReadIniString("pursuit", "siren_key", kv, sizeof kv)) fx.sirenKey = VirtualKey(kv, fx.sirenKey); }
        if (ReadIniString("pursuit", "radio_volume", v, sizeof v)) fx.radioVolume = (float)atof(v);
        if (ReadIniString("pursuit", "radio_duck", v, sizeof v)) fx.radioDuck = (float)atof(v);
        fx.hudDx     = ReadIniInt("pursuit", "hud_dx", fx.hudDx);
        fx.hudDy     = ReadIniInt("pursuit", "hud_dy", fx.hudDy);
        fx.hudW      = ReadIniInt("pursuit", "hud_w", fx.hudW);
        fx.hudCharW  = ReadIniInt("pursuit", "hud_char_w", fx.hudCharW);
        if (ReadIniString("pursuit", "cop_strong_ix", v, sizeof v)) fx.copStrongIx = (float)atof(v);
        if (ReadIniString("pursuit", "cop_356_ix", v, sizeof v)) fx.cop356Ix = (float)atof(v);
        fx.log       = ReadIniInt("pursuit", "log", 1) != 0;
        PursuitFx_Configure(fx);
        PursuitFx_Install();
    }
    {
        PursuitRadioConfig rc;
        char v[32] = {};
        rc.enabled    = ReadIniInt("pursuit", "radio2", 0) != 0;
        rc.autoEvents = ReadIniInt("pursuit", "radio2_auto", 1) != 0;
        if (ReadIniString("pursuit", "radio2_volume", v, sizeof v)) rc.volume = (float)atof(v);
        if (ReadIniString("pursuit", "radio2_gap_ms", v, sizeof v)) sscanf(v, "%d,%d", &rc.gapMinMs, &rc.gapMaxMs);
        rc.clicks     = ReadIniInt("pursuit", "radio2_clicks", 1) != 0;
        rc.accent     = ReadIniInt("pursuit", "radio2_accent", 0);
        rc.callsign   = ReadIniInt("pursuit", "radio2_callsign", 0);
        rc.pan        = ReadIniInt("pursuit", "radio2_pan", rc.pan);
        if (ReadIniString("pursuit", "radio2_chatter_s", v, sizeof v)) rc.chatterS = (float)atof(v);
        rc.arrestTickets = ReadIniInt("pursuit", "arrest_tickets", rc.arrestTickets);
        rc.log        = ReadIniInt("pursuit", "log", 1) != 0;
        PursuitRadio_Configure(rc);
        if (rc.enabled) PursuitRadio_Install();
    }
}
