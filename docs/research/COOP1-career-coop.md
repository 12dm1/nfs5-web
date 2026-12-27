# COOP1: a co-op career, proposals

Research 2026-12-25. **Status: the user has decided the main points (section 9), five follow-up questions are open, nothing is
built.** The discussion runs on a private page with screens, questions and the full table of rules. **Section 9 overrides
sections 5 to 8**, which keep the first proposal: no helper role, no loaned car, joining only before the first race, up to
three players. How the career works inside and what each piece costs: `COOP1-career-internals.md` (static reading). New
events that will probably come first: `RFG1-reforged-tournaments.md`.

## 1. The request

- User 2026-12-25: the online mode "Career tournament" is unfinished and leaves the online modes. The career is much more
  than a list of races: fees, damage that stays, prizes, rally time, car restrictions, free order of the tracks. A co-op
  way through the **career itself** is wanted, separate from the present online, e.g. with a search for a partner for a
  tournament.
- "The idea is that you can go through a tournament with friends as well as with random people, with whoever you want."

## 2. What other games do

| Game | What it does | What it teaches |
|---|---|---|
| [Forza Horizon 3](https://gamedeveloper.com/design/game-design-deep-dive-i-forza-horizon-3-i-s-online-co-op-multiplayer) | whole campaign in co-op; every race is humans against AI; an event done ahead of your own progress is marked done when you get there; a player without the car borrows one | progress always counts; owning a car is never a barrier |
| [GRID Legends](https://news.xbox.com/en-us/2022/02/16/knocking-down-barriers-with-grid-legends-multiplayer/) | a friend takes over an AI car, also in the career; the AI takes the car back when he leaves | nobody waits for anybody |
| [F1 2011](https://www.co-optimus.com/review/896/page/2/f1-2011-co-op-review-updated.html) | two-player seasons, one shared save, no search for a partner | criticised: without the same partner online the save is dead |
| [Redfall](https://gamerant.com/redfall-co-op-multiplayer-progression-flaw-game-reception-impact/) | only the host's story moves on | complaints: the guest has played for nothing |
| [The Crew Motorfest](https://www.co-optimus.com/game/14446/pc/the-crew-motorfest.html) | the crew wins when one member wins | a weaker friend is no burden |
| [Le Mans Ultimate](https://traxion.gg/le-mans-ultimates-co-op-mode-everything-you-need-to-know/) | drivers of one car take turns, the state is kept on the server | co-op without being online at the same time |
| Deep Rock Galactic | alone / join / open to friends / open to all, in one menu | friends and strangers are one switch, not two modes |

## 3. How many people there are to meet (December, live server)

- Two or more in the online lobby at the same moment: 0.5 % of the time (players inside rooms not counted).
- Two or more open pages of the game: about two thirds of the time (own and forgotten tabs included), at most 12 to 21.
- Median visit about 5 minutes.

So a search that waits in a lobby finds nobody. It has to reach **every open page, also a player who is in single
player**, and it must not make anybody wait.

## 4. The screens (walked through 2026-12-25, 356 Challenge, two of three races)

1. **evolution** (`tournament.lay`): car, garage, event type, event, race info; fee, restrictions, prizes, tracks. Free
   row on the left under "garage...".
2. **race info** (`prerace.lay`): the tracks not yet driven, practice run, forfeit, garage, repair. Free row on the right
   under "repair". RACE is in the bottom bar.
3. Race: 8 cars, the player starts 8th in the first race. The pause menu shows "race again", but in a tournament the
   button does nothing (tried; the code refuses it as well).
4. After the finish three pages: Race Summary (points 8 to 1), Tournament Standings (points and winnings), Track Records.
   Then the replay, Escape leads back to **race info** with the next track selected.
5. Damage stays: after race 1 engine 87 %, brakes 69 %, bodywork 75 %, repair of everything 3,720.
6. Starting another event while one is half done: a question, then the half-done one is reset.

7. End of a tournament (seen 2026-12-25): Race Summary, a large place number, Tournament Standings with the winnings, replay.
   End of an era: the names of the won events, a film, "Congratulations", the prize-car room (decline / practice run / info /
   RACE); decline leads to the main menu, which drops a network session.

## 5. Variants

| | A. Partner in my tournament | B. One team, common points | C. Taking turns |
|---|---|---|---|
| Idea | both drive the same race, two humans + six of the event's opponents | as A, the better place of the two counts for both | one drives race 1, the other race 2, not online together |
| Results | each has his own points, prize, fee, damage and progress | common table | common table on the server |
| Friends / strangers | both | friends mostly | friends only |
| Fits the stock game | yes, everybody keeps an ordinary career | needs own tables and rules | needs a shared tournament outside both profiles |
| Effort | about five medium pieces | A + small | A's server part + a shared save |

**Recommendation: A.** C can come later on the same server record.

**User 2026-12-25: variant A, start with the trial; "to pass you need third, second or first place, that is exactly what
we need".** So the stock rule stays as it is: each player's own final place 1 to 3 passes the event for him. Two humans
fit into the first three together, nobody needs the other's place (an earlier draft had "won by one = passed for both").

## 6. How A looks for the player

1. evolution or race info: **partner...** opens a small page: *invite a friend* (by name or a link) / *anybody* / *join
   somebody* (a list: player, event, tracks left, allowed cars).
2. "Anybody" shows a yes/no question on every open page whose player is in the menus, never in a race. Meanwhile one
   goes on alone: the partner joins **before the next race**.
3. race info shows the partner's line: name, car, condition, "in the garage" / "ready". Each repairs his own car with
   his own money. The one who opened the tournament picks the track. RACE = ready, the race starts when both are ready.
4. The race: own cars with their own parts, colours and damage. The usual result pages.
5. Back on race info. The partner may leave at any time: one goes on alone, the results so far stay.

## 7. Rules (the first is decided, the others are proposals)

| Question | Proposal |
|---|---|
| Passing an event | the stock rule, each by his own final place 1 to 3 (decided) |
| Event the partner has not reached yet | money at once, the event is marked done when his career gets there |
| Event he has already done | money as for a repeat, no year step |
| He has no allowed car | a borrowed stock car: prize yes, no damage cost, nothing enters his garage |
| Somebody leaves in the race | a bot finishes for him; the race counts for the one who finished |
| Driving a lost race again | only when both agree |
| The 5 club events with traffic (40, 46, 47, 55, 59) | not in co-op at first |
| Prize-car race at the end of an era | alone, as today |

## 8. Order of work

1. **Trial, no screens** (E1 + E4 of the internals document): two local games drive event 1 as a network race with the
   career's data; compare money, points, damage and year with the same places in single player. If this fails, A is off.
2. Race and results complete: opponents, grid, damage in and out, exactly one payment after a break or a closed page.
3. Partner by invitation: the control line outside the lobby, hidden room, partner's line on race info.
4. Anybody / join list, the question on open pages.
5. Borrowed car, results kept for later.

Cost known only after step 1; the internals document lists five medium pieces (M) and several small ones. The largest
risks: the network race has no rubber band for the AI, so opponents may be stronger or weaker than in the career (E5),
and results must not be paid twice.

## 9. Decisions of the user (2026-12-25, all questions answered)

| Point | Decision |
|---|---|
| Players | up to three |
| Finding | friends and strangers on one page; a stranger's question goes to everybody in the menus, at most once in 10 minutes, can be switched off |
| Joining | only before the first race |
| Who may drive | only participants: event open to him, own allowed car, fee. The others are listed greyed with the reason ("another era: Golden"). Clubs and Reforged events are easier, they do not depend on the era |
| Tracks, garage | the opener picks the track; no timer in the garage |
| Money | everybody pays and earns for himself |
| Seats | Backlash, the slowest, gives up his seat; the partner counts in my table |
| Contacts | as with opponents, the damage is paid for |
| Traffic events | driven without traffic |
| Finish | wait without a limit |
| Leaving a race | last place, no second run |
| Line lost and not back | the bot's result counts |
| Prize-car race | everybody alone |
| Order | trial, then friends, then strangers; shown to the user after each step |

Open (recommendation first):

1. Leaving = last place but a lost line = the bot's result, so pulling the cable pays off: a closed game counts as leaving, a
   broken line as lost / everything last place / everything the bot's result.
2. Which two opponents go with three players: Dylan and Backlash / Backlash and Amazon / Dylan and Parise. A simple model with
   three players as good as Parise (alone 85 %): each passes in 68 / 51 / 85 %, all three together in 15 / 2 / 56 %.
3. A partner leaves for good between races: the others go on and the opponent returns / last places / the event ends.
4. Somebody stands still in the race: a bot takes over after two minutes / wait / those at the finish vote.
5. Going on another day: yes with the same people / only in one sitting.
