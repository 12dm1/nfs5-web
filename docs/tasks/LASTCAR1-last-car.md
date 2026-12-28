# LASTCAR1: the last car outside career (2026-12-27)

User: every start and every return from a race put the '50 356 into quick race and online. Now it is the car the player had last.
**Status: released 2026-12-27; the car just bought 2026-12-28.** Code: `runtime/pu_lastcar.c`; `LAST_CAR=0` turns it off.

- One car per profile for quick race, knockouts, hot pursuit, 24 hours and online; kept in `SaveData/lastcar.txt` (profile, car id, which one of the
  garage or -1, colour), so it travels with a cloud save. Career and Factory Driver are not touched; career gets its own row of the garage back.
- Nothing kept yet: a demo profile has its tuned 996 Turbo with the GT3 lid (part 732), anybody else a stock 993 Turbo (id 157).
- The lid is new in the demo garage: `opp_similar_full_build` did not choose it. Demo profiles of before get it once, and the profile is saved.
- The car is not in this list (single player has what the shop has had, online has all): the nearest stock car by the index of "similar
  opponents". It is a stand-in only: the GT1 picked online is a 911 GT2 in quick race and the GT1 again online. Picking a car changes the last car.
- The colour of a car of the list is kept, too, mixed ones as well; a garage car has its own.

- Career (2026-12-28): a car just bought is the car of career's row (`OwnedCars.Car`) at once. The game left the old one there; a player
  who had won the first tournament and bought the 356 A got "Your car does not meet the restrictions" until he found the list.
  Seen on the frontend's tick: one car more, all the others still there, less cash. The garage is sorted, so the new row is not the last.

## Learned

- The row is `zMergedList.Car` (+18h; garage first, then the stock cars). Who puts it to 0 or elsewhere without the player: a new frontend after every
  race, 004F3E40 (lists), 00510C98 ("quick race"), 0050935D (a new room's page), 004BC49B (a loaded profile). All set it through 004F49F0.
- A profile changed outside career is not saved by itself: 00510AF0 saves it, on the frontend's tick, not inside a load.

## Tests

`node web/tools/lastcar_test.mjs --case demo|plain|old|list|lid --port <free port>`: a real game page each, up to 80 s, four at a time are fine.
`demo` 996 first, the 959 after a race, the main menu and a new start; `plain` 993 first, GT1 online in a mixed colour, its stand-in, the GT1 again;
`old` a profile of before, career's row; `list` the first row with the mouse; `lid` a demo garage without the lid.
Not tested: a police car as the last car, selling the last car, a phone.
