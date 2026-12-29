# ERR6 - crashes in the game's own memory functions

Module d6d1db53490c (release 2026-12-28 15:53 UTC). Two different crashes. Both fixed, released 2026-12-29 09:37 UTC (module 908f0c4098a5).
A: fixed 2026-12-29. B: the game no longer dies of it, the cause itself is open.

## A. "Cop 356B German" kills the game while the race loads

Stack `531F90 < 533F80 < 442790 < 441A10 < 410D60`. Reports (UTC): 2026-12-28 17:55 (Le Mans), 2026-12-29 03:14, 03:15:49, 03:15:51.
All four visits had loaded `cop356_german`. The last two are the two players of one online room: one drove this car, both games died.

- Cause: the stock `GameData/CarModel/cop356_german.tpg`. Its texture pages 8 and 9 are 32x32 (4444) and 64x64 (32 bit), but files 7 and 8,
  drawn into them, are `suit.fsh` and `head.fsh` with 128x128 pictures. The right sizes (128x128, 1555) stand in the same file as pages 10
  and 11, which nothing uses (`numtpages=9`). 442790 makes the page and draws without a check, so the next blocks of the heap are overwritten.
- It is the only car with this: all 40 `.crp` were unpacked and each picture's place compared with its page. Others stick out by 1 pixel
  (944 `full`, eas2, eas3).
- Reproduced here in both runs with pursuit on Coastal, `NETTEST_PICK=zMergedList.Car=#18`: the live module dies at 34 s; the heap check
  build shows `BAD LINKS` first, with picture data in place of a block's header.
- Proof: the same race with a corrected copy of the `.tpg` (pages 8 and 9 = 128x128, 1555) runs in both builds, no damage found.
- Fix: `pu_cop_pages` (runtime/pu_cars.c), hooks 00442A7F (442790, the car is loaded) and 00442F83 (442D50, its pages are drawn again):
  a car with 9 pages whose page 8 or 9 is smaller than 128 gets 128x128 in 1555, as the five other police cars have. The stock file stays
  as it is. The lift was regenerated with the two hooks (gen.sh); nothing else in it changed.
- Checked: a room of two, the creator in the 935 and the joiner in this car, as at 03:15 UTC: both games die with the live module, both
  race with the new one. Pursuit on Coastal and Le Mans; the heap check build finds no damage (both hooks were used); the car looks right
  from all four cameras beside `cop356`; full_test ALL PASS.

## B. A crash 35-55 s into a race on Coastal (open)

Stack `569640 < 5345A0 < 448010 < 4451E0 < 438230`. Reports 2026-12-29 03:06, 03:09, 03:11, 03:13, all from one player.
Own car 993 Turbo 3.6 in all four; pursuit in three, an online race in the third. With a 356 on another track the same player drove on.
None of the four visits loaded `cop356_german`, so A does not explain it.

- What the code does: when a car's damage changes, 448010 copies the texture page and draws the damage on it. 5345A0 does not check that the
  copy was made; 569640 then reads at address -0Eh. So the page's texture is missing or its header (width, height) is wrong.
- In the first three the game had shown a message box before "Loading track sounds"; its text is not in the report.
- Not reproduced: 993 Turbo, 964, 944 Turbo S, 356, GT3 in the same pursuit with 2-5 opponents; driven into walls; damage of every car raised
  step by step to the maximum by writing the levels (car+4E4h, ten floats). No crash, no damage found by the heap check.
- Not the reason: two threads in the allocator (guest code runs under one lock); full memory at the start of a race (49 of 64 MB and
  29 of 48 MB free); files (all delivered with status 200).
- Same stack made here on purpose with the live module: a texture handle of 0 (the page's object +18h -> +8), or a wrong width and height in
  the picture's header. A picture pointer of 0 does no harm there. So one of the first two is what the player had. A handle of 0 fits a
  texture that could not be made while the race loaded, which a message box would go with: a guess, the next report will tell.
- Guard (`sub_00448010` in runtime/pu_cars.c, override in gen.sh): each page is looked at before its damage is drawn: the page's number, the
  texture, the picture, its size, the clean copy, and whether the window for it can be made. A page that would break keeps the damage it
  showed, the others are drawn. A line `[guard] damage not drawn: <what>, page, car, texture and header words` goes to the log.
- Reports: a new kind `guard` (twice a visit at most, the player sees nothing), and in `crash` and `guard` a new field `state`: which race
  of the visit, kind and mode, this player's car, the other cars' models (`[race]` line, told before the first model is read, so a crash
  while loading has it too), free memory and its largest piece of each pool (web/src/gamestate.ts). `more` has the text of the game's
  message boxes now, a repeated one as `x110`; of a box about a save only the function's name is kept (the file has the player's name).
- Checked: all three spoilt cases on all 8 cars of a race: the live module dies in two of them, the new one drives on and reports; a real
  crash comes with its state; a car damaged to the maximum looks as with the live module; the room of two PASS; full_test ALL PASS; no
  `[guard]` line in ordinary races.
- web/server.mjs has the new field: an old server drops it.
