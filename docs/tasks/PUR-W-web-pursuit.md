# PUR-W — Hot Pursuit in the browser (port of the PC mod's PUR2-PUR14)

User 2026-11-29: "try to port hot pursuit from our PC version". Branch `pursuit` (from release e9fd28f).

## What came over

The PC wrapper's pursuit sources (`_mod/wrapper/src`, _mod 6b84805), almost unchanged, in `runtime/ext/`:

| PC file | web file | what |
|---|---|---|
| cop_ai.cpp | pur_cop_ai.cpp | PUR2/10/13/14 chase governor, spawn director (grid + roadblock pair), ambush, lag-back, PIT/shove, stuck move |
| pursuit_rules.cpp | pur_pursuit_rules.cpp | PUR3/13/14 wanted (offence seen by a cop), ticket meter, tickets -> arrest (laps + 1, sprint 1), evade, NFS4 speed limits on HS tracks |
| pursuit_fx.cpp | pur_pursuit_fx.cpp | PUR4/9/11 siren slot + NFS4 regional sirens (US wail/yelp), blinking light bar (+ rear glow), cop count, cop models by country, HUD block, no records, player cop bits |
| pursuit_radio.cpp + radio_phrases.h | pur_pursuit_radio.cpp | PUR12/14 radio dialogue (386 NFS4 phrases, US/UK/DE/FR by track); the phrase table is game-derived text, NOT in git: gen.sh copies it from the PC mod to gen/radio_phrases.h, without it the radio is off |
| hot_pursuit_menu.cpp | pur_hot_pursuit_menu.cpp (rewritten, same logic) | PUR9 "hot pursuit..." in Single Player, 2 AI racers, GT1-3 out, back to the Hot Pursuit screen |
| thrash_exports.cpp (config) | pur_config.cpp | the PC dx11z.ini [pursuit] values; env `PUR_<key>` overrides, `PURSUIT=0` off |

How it runs in wasm: the guest's memory starts at linear address 0, so the PC code's pointer reads/writes of game
addresses work as they are. What changed (`runtime/ext/pur_compat.h`):
- game calls through native function pointers -> `GCall` / `GThis` / `GCallF` (guest stack, `runtime/pu_pur.c pur_call`);
  the stock body of an overridden function -> `GOrig*` (`pur_orig`, the lifted `sub_x_orig`);
- every PC call redirect / vtable slot -> an override in `runtime/pu_pur.c` (27 functions, gen.sh OVERRIDE) that checks the
  return address on the guest stack (the PC touched one call site; an override sees every caller);
- code byte patches -> `patches/exe_v35.txt` (siren slot, cop loop limit, NET2 jne, minimap blip, 5-cop permit, return-screen
  immediates -> guest buffer 006E2F00) + instruction hooks (004ED1D9 cop count, 004ED279 loop end, 004AAF2C / 004AB00E siren
  slot, 004A8D68 bank name);
- moved car tables (CARS1, runtime/pu_cars.h): racers 6C8A40, cops 6C8800, AI objects 6CB040, cars 6C88C0, finish 6CC060,
  setup cars 6C3000;
- HUD block placed in the HUD's virtual space (6C1F00/6C1F04);
- Windows calls: GetTickCount/QPC (clock_gettime), GetAsyncKeyState (page key state `host_vk_down`), files through
  `fileio_resolve_game`; `__try/__except` -> plain blocks.

Data (`tools/make_mod_layer.py`, local out/mod; the VPS needs them uploaded): SND_cop*.bnk + LilSND_cop*.bnk (5 regions),
SND_radio*.bnk (4 languages), FEData/Layouts/singleplayer.lay + HotPursuit.lay. 16 files, 25 MB.

Native build: the pursuit stays off (`enter` in pu_pur.c), the static patches keep the stock behaviour there (4 cops, slot 6).

## Not ported (yet)

- Police car by the field's strength (PUR14 `cop_strong_ix`): needs OS1's field index; the web uses the track's own cop list
  (country still picks the German / French model).
- Network pursuit (NET2 `net_pursuit.cpp`), the player as a cop (the car list's police cars, `cop_cars.cpp`; the hooks are in).
- Real-physics cops (PUR8, off on the PC too), the hp_menu_test drive, car probe dumps.

## Checks (headless Chrome, `web/tools/race_look.mjs`)

- Quick Race Coastal, `PUR_quick_race=1`, 2 AI opponents, AI drives the player: 5 cops (3 behind the grid, roadblock pair at
  slice 322), chase from tick 2732, roles solo/rear/side/block/back, ambush drive-off, meter -> pull over -> ticket 1/1 ->
  arrested -> BUSTED, radio in French accent (SND_radio_fr), siren bank SND_cop_fr; no faults. Shots: cop 930 with the
  red/blue light bar, the HUD block "PURSUIT / PULL OVER / TICKETS 0/1", "BUSTED 1/1".
- Menu: Single Player shows "hot pursuit...", its screen is "hot pursuit" (2 opponents, GT1-3 removed from both lists).
- `NETTEST_HP=1` (runtime/nettest.c): the autotest's quick race through the Hot Pursuit entry.
