# CARRULE: the creator says which cars the room allows (2026-12-29)

The user: a switch for the creator of an online room that limits the cars; the players' lists of cars change with it.

## What a player sees
- The creator's page has a box "cars" on the left under "eject player"; a joiner reads the rule on his page ("cars:", above "mode:").
- Everybody's list of cars has only the allowed ones. Whose car is not among them gets the nearest one, is not READY any more and is told
  in the chat; his own car is back when the rule changes or he leaves the room. The rule stays for the room's next races.
- The bots drive allowed cars only (a short list is gone through again and again).

| row | the list | tuned garage cars |
|---|---|---|
| any car | all | all |
| no tuning | all | no |
| same car | the creator's; offered only while his car has no tuning | no |
| similar cars | 0.865 .. 1.12 of the strength of the creator's car, at least two others | as strong as that |
| similar, no tuning | the same | no |
| 356 only, 914 only, 944 only, 993 / 996 Turbo, 959 GT2 GT3, Moby Dick GT1 | those | no |

- Strength = the index of "similar opponents": root of (hp per tonne x top speed), `runtime/ext/opp_similar.cpp`. The 959 has two cars above it
  (GT3 Cup, GT2) and three below (996 Turbo, 993 Turbo, 964 Turbo 3.6), a 356 between 14 and 24.
- A GT1 or a Moby Dick, "similar cars": the two of them and a garage's 993 / 996 Turbo with full tuning (95 % of its strength); a creator with
  such a Turbo allows the GT1 and the Moby Dick.
- "similar, no tuning" measures by the creator's car as it is, tuned or not, as the similar opponents do.
- The creator picks freely under "similar" (his car is what the others are measured by); every other rule is for him, too.
- Police cars are in the list only in a hot pursuit, under any rule but "any car" (there they always are). A creator in one counts as the racer
  it is built on.
- A garage car counts as not tuned when every part is one it came with or changes only its look (rims, roof, the GT3 lid).

## How
- `web/online/carrules.mjs` decides (pure, tested by `web/tools/lobby_test.mjs`), `netgather.mjs` keeps `g.cars`, tells the games, picks the bots.
- `runtime/pu_carrule.c`: the box (`Comms.CarRule`), the list. `[006919EC]`, the cars behind the garage, is shortened in place after 004F3E40;
  the garage is the profile's own vector and is never touched: `OwnedCars.Car` +2C (stock 00501AC0) is a function of ours that gives a
  copy with the allowed cars. The race setup asks the same function, so a row means the same car there.
- `pu_lastcar.c`: `pu_lastcar_again` puts the player's car back after a change; which garage car it is, is counted in the whole garage.
- The row is made with the car lists: after a race the creator's page opens before the first frame's tick ("CANTFINDSTRING" otherwise).
- Lines (UDP 9443, the control channel): `cars rule= id= ix= stock=` from the creator, `cars rule= police= ids= own= plus=` to everybody,
  `cars moved <id>` from a player whose car was replaced.
- `LAN_PROTO` / `FORMAT` are 2: a page from before has no such list, it is asked to reload.
- The server does not check a car it is told: a PC player without the web page is not limited.

## Release
Module + page + `tools/lobby_layouts.py` then `tools/daytime_layouts.py` (creategame.lay, joingame.lay) + the online server, all together.

## Tests
`node web/tools/lobby_test.mjs cars`; with real pages `web/tools/overlay_test.mjs --case cars | carsbox | carscop`.
