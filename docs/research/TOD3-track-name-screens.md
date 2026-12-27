# TOD3: "(day)" / "(night)" behind the track's name

Built 2026-12-26 after the user's answers (the discussion page "День и ночь в меню"); what was decided and the code are at the end. The
findings below are from before it, with a prototype that is gone.

## Who asks 004E06D0 for a track's name

| caller | screen | name |
|---|---|---|
| 004FA84E | closed box: quick race, hot pursuit, 24 hours, quick knockout, location*, create game, race info | +40 short |
| 004FA58C | plate bottom right, rows of the open list, test drive's list | +0 long |
| 004FA60F | knockout: table and plate | +60 short, upper case |
| 004FCFC3 | career "evolution": list of the event's races | +20 long, upper case |
| 005069B6 | career "race info": plate | +0 |
| 0050C00D | online, joiner's page | +40 short |
| 004BA23F | online, list of rooms | +40 short |
| 00519D20 | factory driver's map | +20 |

No name: race HUD, pause, results, lap records after a race, load replay, the web page. The loading picture has the name
painted into it.

## Found

- The boxes (162 of 640) are too narrow: "Country Woods (night)", "Monte Carlo 1 (night)" run over the label. 210 is
  enough for "Zone Industrielle (night)"; the four right-hand boxes grow to the right, the five left-hand ones to the left
  (`pos` x - 48). The knockout's table needs 34 more to the left. The room list's column just fits.
- `selectionboxwidth` does not have to change: the open list takes the box's width.
- Before this the room list knew nothing of the time: `gameEntry` in `web/online/netgather.mjs` has the creator's settings in
  `game.setup`; bit 1 of +0x37 is free.
- Bug, fixed in the tree and not deployed: `runtime/pu_lobby.c` compared 15 letters of TRACKDIRECTION in place of 14, so the
  joiner's page never said "forward, night".
- The choice is one for all day tracks and one for Monte Carlo, and it is kept in the player's profile (the game saves every
  list accessor).
- The career, the knockout and the test drive use the track's own light; the prototype's test drive list is wrong there (it
  shows the quick race's choice).

## What the user decided and what was built (2026-12-26)

- A small box "time" beside "location" on the quick race, hot pursuit, quick knockout and the online creator's page; the box
  "time of day" stays in the location setup.
- (day) / (night) in the closed box, the plate, the knockout's table, the career's list and race info, the joiner's page, the list
  of games. Not in an open list, the test drive's list, the factory driver, the records, the loading picture and "24 hours".
- Every track remembers its own choice. Each line of the knockout's table has its own; "make random list" mixes day and night.
- The career's own events stay as they are; night only in the new (Reforged) ones, as (day) / (night), without a clock time.

Code: `runtime/pu_daytime.c` (rows "Track1.TimeOfDay" .. "Track7.TimeOfDay", "Knockout.TimeOfDay", "TimeOfDay.<folder>" for what a
track remembers; overrides 004B7FD0 = a profile is read, 0050D570 = the random list), `tools/daytime_layouts.py` (all boxes; the
list of games gives 22 of the name's column to the location), `web/online/netgather.mjs` (+0x36 of a game's record: 1 day, 2 night;
+0x37 stays "racing" for pages already open).

For a Reforged night stage `pu_daytime_track_name` has to know the event's stage (returns 005069B6, 004FCFC3 and the list
`Tournament.RemainingTracks`), and `pu_daytime_setup` the race types 4 and 5: both take the track's own light now.

## Tests

`NETTEST_TOUR` (runtime/nettest.c) opens screens and picks rows one after the other; `TRACKNAMELOG=1` logs the callers. The commands
`SETTYPE...` work from the main menu only (class 005B9D64), so one tour = one mode. Checked: every screen above by picture; quick
race, race, back, other track, back again; the profile; a quick knockout by night; a real knockout driven by the computer (Monte
Carlo 2 by day, then the Autobahn by night); online night for both players; a room of "24 hours"; a player who comes during the race.

## All screens again, 2026-12-27

Every screen of the page "День и ночь в меню" by picture on the merged tree (main 44c25ce + TOD). Three faults found and fixed:

- The knockout's table: 004FA190 draws the lines between its columns 113, 164 and 204 from the left edge, so in the table that
  had grown to the left they ran through "(DAY)", "FWD" and "NONE". Hooks 004FA3A2, 004FA3E3, 004FA42A add the table's extra width
  (`pu_daytime_table`; 217 = the stock width = nothing added). The table grows by 42 now, not 34: "ZONE INDUSTRIELLE (NIGHT)" fits.
- The career's list has the long names, and "MONTE CARLO CIRCUIT 2 (NIGHT)" ran over the edge of the oval: it takes the short name
  ("MONTE CARLO 2 (NIGHT)").
- The same list did not say which races go the other way; the page had promised "ALPS (REVERSE, NIGHT)". The direction is at +4 of
  the event's race (`event_reverse`: events of 0xD40 bytes at [00691E58], races +3A0, 0xA4 each; checked against 11 events of
  `nfs5.trn`). The text's scale belongs to the font (00536CE0) and the last line's counts for the whole list, so all lines of an event
  get the scale of its longest one (more than 25 letters = narrower, `evolution_width`).

Also run: a race on each of the 34 tracks at the time that is not its own (no trap, no hang), a night pursuit, two races one after the
other, online by night, the choices of two tracks through a race and a reload. Autobahn, day and night side by side: 95.7 and 92.5
frames a second.
