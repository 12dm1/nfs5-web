# GAR1: no automatic start; no false "Connection lost" (2026-12-27)

State: done, tested locally; released with the next empty lobby (page + online server).

## The hang

Live, room #111 (made by the server), 21:19:29 UTC, four players: the race never ran, everybody reloaded after 40 to 55 s. One of the four had been at his cars. When the
others were gone his game made a room of its own: it was in the menus, not in the loading.

Cause: 4 s before its own start the server sent "room ready", and `runtime/pu_online.c` `room_tick` pressed GOBACK every 0.35 s until the room's page was up. The
page is known only after its transition, so it pressed on: room, lobby, server list, main menu (seen locally: 13 times in 4 s). The start then came for a player who was
not there, and the others wait for him in the loading without a limit.

A start by the creator cannot do that: READY goes off when a player opens another page of the room, and START RACE needs everybody READY.
Since the overlay went live: 4 starts by the server (1 never ran), 134 by creators (1 never ran: STUCK1).

Now (user: "надо убрать автостарт"): the creator starts every race. In a room the server had made the chat says who that is and, when everybody is READY, asks him
(again after 30 s). "room ready" / "room start" are not sent any more; their code in `pu_online.c` is dead, take it out with the next build of the module.

## "Connection lost, reconnecting..." on a good line

`web/src/net/lan.ts`: back in the tab the last word of the server was dated back by 2.5 s, so that a dead line is found soon, and the message looked at the same number:
it came at every return to the tab, and "Connected again." never did. Now it counts from the server's real last word, or from the return; and it is taken back
when the server is heard again on the same connection.

Tests: `lan_silence_test.mjs` (new; 3 of 5 fail with the code of 7a785e9), `lan_reconnect_test.mjs`, `lobby_test.mjs`, `overlay_test.mjs --case garage` (new) `| meet | twice`.
