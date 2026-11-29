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

## Online (user 2026-11-29: "do the pursuit online")

The PC's NET2 (`net_pursuit.cpp`) in `runtime/ext/pur_net_pursuit.cpp`:
- MODE combo row 3 "Hot pursuit" on the create-game screen (`runtime/pu_ext.c` row table 006C1F40, now 4 rows);
  `web/online/netgather.mjs` RACE_MODE_PURSUIT = 3 fills the racers up to 3 with bots (as the PC server.js).
- Every client appends the same cops at the network race build (`0048D6A0` from 004B5051, `runtime/pu_net.c` after its
  bot-car fixes): the track's cop list (German / French by country), a clean cop setup block (built in code from the PC's
  dumped template: class 8, GEOMCONFIG FF), NUMCARS += cops (up to 5), COPS 1, RACE_TYPE 1.
- The creator (slot 0) runs them and sends one BE packet per AI cop after its own car state (`0055D4D0` override in
  pu_net.c): `[BE][0x80|car][flags 1 chase, 2 on the road][0][36 B state][slice][dir][0]`, 0x2C bytes; the server
  relays any slot byte.
- A client takes them at the hook 0048F61E (the stock code then drops them: no member has slot 0x80+), lets a parked cop
  out at the host's slice (00407890), makes it a remote car (real physics + human control tasks, +DAC 1), applies the
  state (004A0DF0) and the chase flag (+ECC bit 2: light bar / siren); `00490140` from 0049B9C8 says "fresh" for those
  cops so the physics tick moves them. A host bot becomes a remote car on a client at its first packet.
- Rules per PC: each judges its own player; an arrest leaves the network race (DNF for the others).
- The creator stays in the race when it is arrested (marked out, status 3): it runs the cops and the bots for every
  client (the PC left the race, and everybody else's cops and bots stopped). Other players leave as on the PC.
- Test: `node web/tools/online_test.mjs --mode 3 --env NETTEST_UI=1,NETTEST_TRACK=coastal [--hold 150] [--shot <regex>]`
  (PASS = race start, cars move, every game logs a wanted racer, every joiner applied the host's cop packets).
  2026-11-29 Coastal, host + joiner + 1 bot: PASS; 5 cops on both, cop slices equal on both sides (168/167/165/325/328),
  chase + light bar on both, the host BUSTED and still running the cops, the joiner wanted / evaded twice after that.
- Fixed on the way (`runtime/nettest.c`): the tests' AI drove the car block at the player's slot, not its dense car index;
  with a slot gap (a bot left before the joiner came) that was a cop's block and the joiner's car never moved.

### Known problem: no HUD text in online races (ON1, older than PUR-W)
A network race's HUD fonts are the broken "font with no name" (ON1 known problems: `.\gamedata\dashhud\` opened, DTEX
"Invalid shape type"): no time panel, and the pursuit block shows as an empty tray (no PURSUIT / TICKETS / BUSTED text).
Seen: the open comes from the "real" loader thread (call chain 568530 <- 55F53C <- 56870A ...); the frontend font table
(004DBEF0, 005B6A9C) is not it. To find: which HUD element asks for the font and why its name is empty online.

## Not ported (yet)

- Police car by the field's strength (PUR14 `cop_strong_ix`): needs OS1's field index; the web uses the track's own cop list
  (country still picks the German / French model).
- The player as a cop (the car list's police cars, `cop_cars.cpp`; the hooks are in), its siren over the network.
- Real-physics cops (PUR8, off on the PC too), the hp_menu_test drive, car probe dumps.

## Checks (headless Chrome, `web/tools/race_look.mjs`)

- Quick Race Coastal, `PUR_quick_race=1`, 2 AI opponents, AI drives the player: 5 cops (3 behind the grid, roadblock pair at
  slice 322), chase from tick 2732, roles solo/rear/side/block/back, ambush drive-off, meter -> pull over -> ticket 1/1 ->
  arrested -> BUSTED, radio in French accent (SND_radio_fr), siren bank SND_cop_fr; no faults. Shots: cop 930 with the
  red/blue light bar, the HUD block "PURSUIT / PULL OVER / TICKETS 0/1", "BUSTED 1/1".
- Menu: Single Player shows "hot pursuit...", its screen is "hot pursuit" (2 opponents, GT1-3 removed from both lists).
- `NETTEST_HP=1` (runtime/nettest.c): the autotest's quick race through the Hot Pursuit entry.
