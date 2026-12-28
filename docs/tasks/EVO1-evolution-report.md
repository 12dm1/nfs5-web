# EVO1: a player's report about Evolution (2026-12-28)

State: released 2026-12-28 08:02 UTC (game module d59ed56677f0, with GAR1, STUCK1, HINT1 for old Macs and the "ready" count).

"money does not show correctly and once you won the first tournament can't play the others, not even change cars"

## The money: ACCOUNT1, fixed

- The account field showed 14,750 as "14,75" (every amount without its last digit, since the first builds). The amount in memory was right.
- The menus' pictures and texts wait in one sorted queue (tree 0065B958, drawn by 004DA5F0; compare 004D9450): depth, then a running number
  (0065B970), then the address of the texture or font. A picture (004D96B0, 004D98D0, 004D9B30, 004D9E70) takes ++number, a text (004DA350)
  took number++: the first text after a picture had the picture's own number, and the addresses decided which one is on top.
- The field (class NFS5.ACCOUNTTHING, 004BD5A0) draws its digits one by one from the last: the last digit was that first text, the field's
  background came out on top of it. Patch 004DA441: the text takes ++number, too.

## "Can't play the others": a rule of the game, made easier

- Not reproduced as a fault: first tournament won (new profile, AI at the wheel), next car bought and chosen, second tournament started; the same
  after a reload. Demo profile: in the middle of a club event other cars and events can be chosen (the game asks before it drops the event).
- What a player meets: the second tournament takes the 356 A only (from 11,400), with the old 356 RACE says "Your car does not meet the
  restrictions for this tournament"; with third places the prizes are at most 10,500, so the old car has to be sold.
- The car just bought is chosen at once now (LASTCAR1). Not known: whether the player had bought one, his browser; phones not tested.
