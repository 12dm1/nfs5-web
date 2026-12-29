# BEST1 - "buy best", "sell all", "install best" (2026-12-29)

User 2026-12-29: on the parts shop page, while no part is chosen, "sell" is "sell all" (everything that can be sold goes on the list) and
"buy" is "buy best" (with enough money, a list of the best parts this car can take; not a part it already has as good; no looks such as rims
and bumpers). On the car setup page a button "install best".

## What it does

- **Nothing chosen** in the upper list (a group's header counts as nothing): "buy best" / "sell all". A chosen part: the game's own "buy" / "sell".
- "sell all" puts every spare part, for any car, on the transaction list. "buy best" puts the best part of each kind there. Nothing is
  bought or sold before "accept".
- What the car has: the fitted parts, the spare parts that fit it (unless they are on the list for sale) and the parts already on the list.
  Only a better part is added.
- Money: the account and the list's total together have to pay for all of them, or the game's own message 810 comes and nothing is added.
  So "sell all" first can pay for "buy best".
- "install best" fits the best spare part of each kind when it beats the fitted one, or is the same part less worn.
- The buttons are grey when there is nothing to buy, sell or fit.

## What counts as best (`score()` in `runtime/pu_best.c`)

By what the race does with a part (0049CB50): engine parts by the sum of their torque curve, brakes / springs / shocks / sway bars by their
main value, doors / hood / body by the weight saved, a shifter by its shift time, tyres by dry grip (**slicks win**, also over rain tyres).
Gear boxes differ in ratios only and cost the same: the first one, close ratio; one that is fitted is never replaced by another.

Left alone: type 10 (rims, roof), type 6 (front dam, spoiler, engine lid) and whatever changes the car's look. A spoiler gives some
downforce, so a car after "install best" can still gain a little from one.

## How

- `tools/parts_layouts.py` adds three hidden buttons (texts 30200..30205, `pu_best_string`); on the setup page the two buttons under the
  list became three. A module without `pu_best.c` never shows them; `pu_best.c` without them in the layout leaves the pages as they were.
- The pages' ticks (00519410, 004F1AC0) are virtual: `dispatch_patch`, no new lift. 0050D910's last argument is **hide**, not show.
- The game fits parts in the order of the car's list, and an "Engine" part sets the torque anew: engine parts before it in the list are
  lost (0049CB50). "install best" moves the engine to the front. Fitting by hand can still leave it behind the others: the game's own bug,
  not touched.

`PARTS_BEST=0` turns it off, `PARTS_LOG=1` logs `[best]` lines.

## Test

`web/tools/best_test.mjs`: `--case shop` (all button states, lists, money, accept, install) and `--case cars --rows 0-8` / `9-17` (the test
profile's 18 cars: the best parts bought and fitted, compared with the dearest part of each kind in nfs5.prt).
