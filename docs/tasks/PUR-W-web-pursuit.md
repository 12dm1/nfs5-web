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
| cop_cars.cpp (N1) | pur_cop_cars.cpp | police cars in the car list (catalogue + "installed" test), 356 police models |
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

## Online (user 2026-11-29: "do the pursuit online")

The PC's NET2 (`net_pursuit.cpp`) in `runtime/ext/pur_net_pursuit.cpp`:
- MODE combo row 3 "Hot pursuit" on the create-game screen (`runtime/pu_ext.c` row table 006C1F40, now 4 rows);
  `web/online/netgather.mjs` RACE_MODE_PURSUIT = 3 fills the racers up to 3 with bots (as the PC server.js); police players
  do not count, and they start behind the racers (HPNET1).
- Every client appends the same cops at the network race build (`0048D6A0` from 004B5051, `runtime/pu_net.c` after its
  bot-car fixes): the track's cop list (German / French by country), a clean cop setup block (built in code from the PC's
  dumped template: class 8, GEOMCONFIG FF), NUMCARS += cops (up to 5), COPS 1, RACE_TYPE 1.
- The driver (the lowest slot still in the race, `docs/tasks/HPNET1-online-pursuit.md`; until 2026-12-25 always the creator)
  runs them and sends one BE packet per AI cop after its own car state (`0055D4D0` override in pu_net.c):
  `[BE][0x80|car][flags 1 chase, 2 on the road, 4 police][slips][36 B state][slice][dir][0]`, 0x2C bytes; the server
  relays any slot byte.
- A client takes them at the hook 0048F61E (the stock code then drops them: no member has slot 0x80+), lets a parked cop
  out at the host's slice (00407890), makes it a remote car (real physics + human control tasks, +DAC 1), applies the
  state (004A0DF0) and the chase flag (+ECC bit 2: light bar / siren); `00490140` from 0049B9C8 says "fresh" for those
  cops so the physics tick moves them. A host bot becomes a remote car on a client at its first packet.
- Rules per PC: each judges its own player, the driver the bots too; since HPNET1 the others learn it from a state packet and the
  results say ARRESTED (before: the arrest left the network race, DNF for the others).
- Who is arrested stays in the race, marked out (status 3); when the driver goes, the next player takes the cops and the bots over.
- Test: `node web/tools/online_test.mjs --mode 3 --env NETTEST_UI=1,NETTEST_TRACK=coastal [--hold 150] [--shot <regex>]`
  (PASS = race start, cars move, every game logs a wanted racer, every joiner applied the host's cop packets).
  2026-11-29 Coastal, host + joiner + 1 bot: PASS; 5 cops on both, cop slices equal on both sides (168/167/165/325/328),
  chase + light bar on both, the host BUSTED and still running the cops, the joiner wanted / evaded twice after that.
- Fixed on the way (`runtime/nettest.c`): the tests' AI drove the car block at the player's slot, not its dense car index;
  with a slot gap (a bot left before the joiner came) that was a cop's block and the joiner's car never moved.

### HUD text in online races (fixed, was an ON1 known problem)
The HUD config of a race is `XX<profile>1XX.hud` / `XX<profile>2XX.hud`; 0041EA50 falls back to `XXhud1XX.hud` /
`XXhud2XX.hud`, which no install ships: with no file the config stayed empty and every HUD font had no name
(`.\gamedata\dashhud\` + "", DTEX "Invalid shape type"), so no time panel and an empty pursuit tray. Single player
never hit it because the tests seed the profile's HUD files. `runtime/fileio.c` now answers a missing `XXhud1XX.hud` /
`XXhud2XX.hud` with the game's own `FEData\Data\nfs5-1.hud` / `nfs5-2.hud`. Checked online with no HUD seed: time panel,
"PURSUIT TICKETS 0/1".

## Police car by the field's strength (PUR14)
- Single player: at the track record (004ED1DE) the setup blocks are not filled yet, so the field comes from the frontend
  accessors (`PurSpFieldIndex`: the merged list's player car + parts, "OpponentCar.Car" slots), each car's index by OS1's
  `opp_similar_rec_index` (stock parts or the given ones). Log `PUR14 police cars: N opponents, ... strongest IX`.
- Online: after the build (004B5051) the setup blocks are filled and equal on every PC (`PurFieldIndex`): a player's car
  by its spec / parts (`opp_similar_setup_index`), a bot (spec "default") by its nfs5.car record with stock parts, police
  cars skipped. Same pick on host and joiner. `PursuitFx_CopFor` picks the model, then the German / French swap.
- Checked: a 356 field (IX 130) gets the 930, a strong field (IX 290) the 993; online "IX 85 -> 131 x5" on both PCs.

## The player as a cop
- `runtime/ext/pur_cop_cars.cpp` (PC `cop_cars.cpp`): after the car-list build 004F3E40 the police records go into the
  catalogue (every mode, as the PC's cop_cars=1), 004F4450 "installed" says yes for them, the two 356 police records get
  their own models (cop356 / cop356_german). In a Hot Pursuit race the player in a police car is a HumanCop: hunts the
  racers, siren key, cop HUD ("WANTED n/m" beside SIREN).
- Online: the player cop's siren rides in its own car packet (byte [2] bit 0, `pu_net.c` -> `pur_net_flags`); other PCs
  read it per slot (`NET2: player in slot N: siren on`).
- Fixed on the way: the lap function 00416310 stores lap times at `+0xB28 + 4*lap` without a bound; a cop never finishes,
  so past lap 8 it wrote over the car position (+0xB48) and the position board read out of range (hang / trap after the
  finish). `H_Lap` keeps the word past lap 8.
- Tests: `NETTEST_CAR=<text>` (host) / `NETTEST_CAR_J=<text>` (joiners) pick a car row by lowercase text, e.g.
  `--mode 3 --env "NETTEST_UI=1,NETTEST_TRACK=coastal,NETTEST_CAR_J=cop 993"`; single player
  `NETTEST_PICK=zMergedList.Car=cop 993;Track1.Track=coastal`. Checked: HumanCop on both PCs, siren seen by the host,
  PASS, no trap past the finish; single player "ALL SUSPECTS BUSTED".
- Native build: `pur_compat.h` maps Log / ReadIniInt / ReadIniString to Pur* (clash with the dx11z renderer), nettest uses
  `_putenv_s`. The native link still lacks `win32_gil_report` (from PERF2 2da3acb, not this task).

## Not ported (yet)

- Real-physics cops (PUR8, off on the PC too), the hp_menu_test drive, car probe dumps.

## Checks (headless Chrome, `web/tools/race_look.mjs`)

- Quick Race Coastal, `PUR_quick_race=1`, 2 AI opponents, AI drives the player: 5 cops (3 behind the grid, roadblock pair at
  slice 322), chase from tick 2732, roles solo/rear/side/block/back, ambush drive-off, meter -> pull over -> ticket 1/1 ->
  arrested -> BUSTED, radio in French accent (SND_radio_fr), siren bank SND_cop_fr; no faults. Shots: cop 930 with the
  red/blue light bar, the HUD block "PURSUIT / PULL OVER / TICKETS 0/1", "BUSTED 1/1".
- Menu: Single Player shows "hot pursuit...", its screen is "hot pursuit" (2 opponents, GT1-3 removed from both lists).
- `NETTEST_HP=1` (runtime/nettest.c): the autotest's quick race through the Hot Pursuit entry.
