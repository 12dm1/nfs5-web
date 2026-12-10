# TEX1 — HUD textures broken after several races in one session (TEXTURE_converttype)

Reported by the user 2026-12-09 while shooting the demo video (wasm 726017b20ddb, release 847e00d, the frozen copy in
`M:\Games\nfs5-demo-video\build`). Status: **fixed 2026-12-10** (patches/exe_v35.txt, texture pool 24 -> 48 MB), checked
headless, not committed, not deployed.

## Cause and fix (2026-12-10)
- The game's texture memory is one VirtualAlloc with its own heap: 00553FC0, called with 24 MB (push 1800000h) at start
  (004679DA, from 004677E0) and again when a race loads (00467F45); textures are allocated from it by 00554B20/00554B90.
- 31 cars (15 opponents + doubled traffic, Autobahn: eden4/eden5 among them) filled it. The HUD files load last
  (gamedata/dashhud: car, circletach, speedK, tach, ... then circlefull, circleoutline, 321go, congrats, replay, Pointer):
  the first ones came out wrong without a message, from circlefull on every file gave 10 boxes (110 in all). The file reads
  were complete (READLOG): the data was fine, the texture heap was not.
- Fix: both pushes and their log lines 1800000h -> 3000000h (48 MB); the log says "Increased texture allocation passed
  [50331648]" twice. Costs 24 MB more of guest memory.
- Check: NETTEST quickrace, 15 opponents, Autobahn, heavy traffic, the demo's browser profile (copy), demo mod files:
  before 110 boxes (3 runs out of 3), after 0; race shot 20 s after the start: dials, damage outline, minimap, standings
  all drawn.

## What happens
- One browser session, several Quick Races in a row (the user counts the 5th race; the log has 3 PLAYGAME, the others were
  restarts). Autobahn, 15 opponents, traffic on, the user drives.
- In that race the HUD is broken: the speedometer and the tachometer have no dial faces (only needles and knobs), the
  damage panel shows the same needle sprites instead of the car outline. Track, cars and the HUD text are fine.
- Screenshot: `M:\Games\nfs5-demo-video\logs\bug_textures_1209_game.png` (the game window).
- Log: `M:\Games\nfs5-demo-video\logs\bug_textures_1209.log`.

## In the log
- While that race loads (t=327.9-328.4) the guest shows a message box **110 times**:
  `TEXTURE_converttype - UNABLE TO CONVERT TO TARGET TEXTURE TYPE. Initial texture type ($00). Target texture type ($07)`
  `[FILE=\real\cmn\depthconv.c, LINE=848]`. Not in the earlier races of the session.
- Right before it: `[thrash] about -> 0x08000110` (1902 times in the session), the car models of the field (993, 996,
  eden4, eden5, EAS2/3/7, 930, GT2) and 15x `CANNOT OPEN ".\gamedata\simulation\cardata\.sim"` / `aicardata\.ais` (empty
  name; also in race 1, which was fine).
- **Not a leak over the session (update, same day):** after a restart of the game the very first race broke the same way
  (`M:\Games\nfs5-demo-video\logs\02_userb.log`, t=76.5). Both broken races: Autobahn with traffic on. Both load the
  traffic models `eden4.tpg` (5x) and `eden5.tpg`; the races without the error did not load eden4 (race 1: EAS2/6/8;
  Schwarzwald heavy traffic loads eden3 + eden5 and has no error; Autobahn with traffic none has no error).
  Suspect: `GameData\CarModel\eden4` (stock file in nfs5_clean) when it spawns as traffic, maybe only with the doubled
  traffic count. The HUD textures are the victims.

## To check
- Reproduce: `NETTEST=quickrace,NETTEST_PICK=Track1.Track=autobahn;Track1.Traffic=heavy` (one race is enough), look for the message box and the HUD. Then the same with eden4 out of the traffic list.
- Which pool / handle table `depthconv.c` reads, and why the texture type is $00 (an empty or reused slot?).
- Related, seen in the same sessions: after leaving a race for the menu and starting a new one, the keyboard does not
  drive the car any more (only the mouse works). Maybe the same "state not reset between races" class.
