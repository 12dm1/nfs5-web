# LAMP-NET: horn, headlights and turn signals between online players

User request 2026-12-10: the horn (H), the lights (L), the turn signals and the hazards must be seen by the other players of an
online race.

## How the stock game sends them

- The race input packet `005E99DC` (GP1, `_mod/docs/findings/GP1-race-input-path.md`): byte 0 bit 0 handbrake, bit 1 horn,
  bits 3..7 the event of this input frame (10 / 11 left / right signal, 12 hazards, 13 lights, 15 high beams).
- The car control step `004991E0` applies the events to `car+D87` (03 lights, 04 high beams, 08 / 10 the signals, both =
  hazards) and the blinker phases `car+1230` / `car+1232`. The renderer `00439360` draws every car's lamps from `car+D87`.
- A network race moves the other players' cars by car state packets (BE, 0x28 bytes, built by `004A0110`, applied by
  `004A0DF0`). Its byte 3 is the car's raw input byte `car+D8A`. A remote car (`car+DAC`) takes only the handbrake and
  the horn from it (`004991E0`, `car+3B`). Its event comes from the global input packet, and for a remote car that
  packet has no event.

So before this change the horn was synced (the per-car sound code `004A7080` plays it from `car+D86`), but a lamp switch
lived for one input frame and never reached the other players.

## The change (runtime/pu_net.c)

- Sending (`0055D4D0`): in every BE car state this game sends for its own car, and in the creator's packets for the bots,
  byte 3 becomes `(raw & 3) | 4 | (car+D87 & 1F) << 3`: the lamp state, not the event, with bit 2 as the mark.
- Receiving (`004A0DF0`): a packet with the mark that the stock code applied (newer than the last one) sets the remote car's
  `D87` bits 0..4. A signal that comes on also sets its blinker phase the way the switch event does.
- The PC game's packets have no mark, so their cars are left as they were. The PC game reads only bits 0..1 of the byte,
  so our extra bits do not change anything there.

## Test

`node web/tools/online_test.mjs --mode 0 --hold 40 --seed player.lst,8NetHost.sav,NetHost1.hud,NetHost2.hud --env NETTEST_UI=1,NETTEST_PROFILE=NetHost,NETTEST_LIGHTS=1`

`runtime/nettest.c lamps_test` presses the keys in the input packet. The creator does horn 4..6 s, lights 8 s, left
signal 11 s, hazards 14 s and lights off 17 s. The joiner does horn 19..20 s, hazards 20 s, high beams 22 s and hazards
off 24 s. Every game logs each racer's horn and lamp bits whenever they change. Result 2026-12-10 (PASS):

| from | event | own car | the other game, same car |
|---|---|---|---|
| creator | lights (tick 513) | `03` at 515 | `03` at 521 |
| creator | left signal | `0b` at 707 | `0b` at 713 |
| creator | hazards | `1b` at 899 | `1b` at 905 |
| creator | lights off | `18` at 1091 | `18` at 1097 |
| joiner | horn 19..20 s | | horn 1 at 1225, 0 at 1289 |
| joiner | hazards / high beams / hazards off | `18` / `1c` / `04` | the same, 6..8 ticks later |

Before the change the second column stayed `00` on the other side. The horn was already synced.
`NETTEST_LIGHTS=2`: both games turn on the lights and the hazards on the grid. A race shot from the creator
(`--shot '^\[H\].*sim tick ([5-9][0-9][0-9]) '`) shows the joiner's car in the rear-view mirror with its headlights lit.

Not checked: the horn sound and the blinker on screen by a person; a PC player in the same race.

## Test environment note (2026-12-10)

The online test failed at the login (stuck on the main menu, "no answer from the server"). This was not a code regression:
the 2026-12-06 worktree incident emptied `out/mod`, `out/save` (the test profile seeds in `out/save/SaveData`, the menu
music), and `out/addon_cars`. Without a seeded profile the frontend never reaches the server list. Restored locally:
`out/mod` (`tools/make_mod_layer.py --pc M:/Games/nfspu_nglide`) and a seed profile copied from the PC install
(`8NetHost.sav`, `NetHost1/2.hud`, `player.lst` = `8NetHost`). The old seed `5îïðïðî` and `out/addon_cars` are still missing.
`online_test.mjs` now logs every HTTP error of the pages.
