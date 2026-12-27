# STUCK1: a room whose race never starts (2026-12-27)

State: done, tested locally, not released (needs a restart of the online server).

Seen on the live server, room #126, 17:15 to 18:41 UTC: four players, "race start", then the creator's line broke for about 10 s (his page came back from another
address), after 33 to 40 s three of them reloaded their pages, the fourth page stayed open and its race never started. The room stood as "racing" for 85 minutes, until the
server's restart for the release (it also kept the release waiting: "wait until the lobby is empty").

Why it stood: `loadingWatch` puts out who is behind the others, so never the last one, nor anybody when all are equally far. The page answered the server's keepalives, so it
did not time out.

Now (`web/online/netgather.mjs`):
- nobody in a room that loads has sent anything for 5 min: everybody is detached, the room is gone from the list and the counts. A game that comes out of its loading later
  drives alone; back in the menu its player reads "The race did not start, the game is closed." in the lobby.
- one who was detached and is silent for 15 min is no player any more.
- found on the way: a detached player's return stopped the 0.5 s watch of the others' race (who drives the bots), `detach` copied its timer.

Tests: `lobby_test.mjs --only STUCK1` (3 cases; they fail with the server of 7a785e9). The test's player said "taken" for messages it had only just got: corrected.

Not known: why that fourth game hung. Tried with three real games (`lab_test.mjs`): the creator's line dead for 10 s at 0.2 / 0.3 / 3 s after the start, a joiner's line dead, both
leaving, two lines dead for good, the last tab in the background: whenever somebody stayed in the race it ran, 12 s after the start without a break, 20 to 31 s with one.
In the logs since 9 December 9 of 318 starts never ran; in six of them a player went back to the menu in the first 1.5 s, all before the fixes of 2026-12-25.
