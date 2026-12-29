# SAVE1 - the Evolution is saved at once (2026-12-29)

A player's report (2026-12-28): "saving is inconsistent for me. Sometimes evolution saves after a race sometimes not."

## What the game does

- `004D3420` (the frontend's session) reads the profile from its file (`004DE9B0`), applies the last race's money, damage and progress
  **in memory** (`004EDD00`), runs the menus and writes the profile (`004DEDA0`) only at its end: when the next race starts or the game
  is left by its own Exit.
- A tab that is closed or reloaded in the menus after a race loses that race and all that was bought, sold or repaired since.
  Reproduced: 10 250 / 1956 / Golden era before the reload, 0 / 1950 / Classic era after it.
- It "sometimes" saved because leaving Options (OPT1) and a camera picked in a race write the profile too.

## What is done

`runtime/pu_ext.c`, `pu_career_save`, called at the frontend's tick (`004D2B80`, `runtime/pu_hooks.c`):

- the first tick after a race loop in mode 4 (Evolution; not its replay) writes the profile. By then `004EDD00` has run;
- in the menus the money (`00691D90`), the number of cars in the garage (`00691DF8`) and the price asked for each car on the market
  (car `+68Ch`, on sale `+691h`, set by `0050FCB0`) are compared at every tick. 20 ticks after the last change the profile is written, so a
  few clicks in a row are one save;
- another player's name: what is there is taken as his, nothing is written;
- **a career without a car is never written.** After a race whose profile file cannot be read the game holds the player's name with an empty
  career (11 000, no cars); that must not go over the file. A new career is written by the game itself;
- the cloud copy follows by itself (`onSaved` in `web/src/main.ts`).

`CAREER_SAVE=0` (`?env=CAREER_SAVE=0`) turns it off.

## The mark (user 2026-12-29)

`web/src/savemark.ts`: a small see-through floppy disk with "Saved" at the upper left, under the menu's title, for 1.1 s after every write of
the player's profile (not of the game's own XXDefXX). On a touch screen the disk alone. It takes no clicks. After a race it lies over the last
second of the loading picture.

Red "Not saved" for 10 s when the browser did not take the write. For this `web/src/host/io-worker.ts` marks a file whose write failed or was cut
short (no room: `QuotaExceededError`) and tells the page `lost` instead of `saved`; before, such a file counted as saved and went to the cloud.
A profile that cannot be opened for writing is told the same way. Tried with every write refused on purpose, then allowed again.

## Checked locally (headless Chrome, the page reloaded without Exit each time)

| what | after the reload |
| --- | --- |
| a new car bought | money and car kept |
| a used car bought | kept |
| a car put on the market for 9 000 | still on the market at 9 000 |
| a part bought | in the inventory, money kept |
| repair | 100 %, money kept |
| a race, and the race that ends an era | money, year, era and the event's races kept |
| two players switched in one visit | each has his own career |
| the profile's file removed during a race | no empty career written |
| a quick race | no extra save |

A part sold: the save was seen in the log, no reload after it. A save holds the menu up for 0.07 s at most.

## To know

- After the last race of an era the era's end is saved at once: closing the page on the prize car's screen loses the prize race, as leaving
  the original game there does.
- A lost race can no longer be undone by closing the tab.
- Fitting a part that is already owned, or the car's setup, costs nothing and does not trigger a save by itself; it is written with the next one.
- The Factory Driver mode is not covered.
