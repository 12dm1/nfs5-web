// UPD1: the "Updates" button of the PLAY page (play.ts): what was added or fixed, the newest first, without dates.
// BEFORE EACH RELEASE that players notice: a new block on top, n one higher; the lamp of the button lights for everybody who has not opened
// the window since. A release without a line here does not light it. "* " in front: an important one, in bold.
// Only what the release really holds; short, in the players' words (docs/tasks/UPD1-updates-button.md).
export const UPDATES: { n: number; items: string[] }[] = [
  { n: 2, items: [
    '* New Controls window: set every key, button and pedal, for keyboard, gamepad and steering wheel, with H shifter and clutch',
    '* Online: the creator of a room chooses which cars are allowed, for example no tuning, the same car or 356 only',
    '* Evolution is saved after every race, purchase, sale and repair. A floppy disk in the corner shows it',
    '* Parts shop: "buy best" and "sell all". Car setup: "install best"',
    'Phones: resize the touch buttons, swap their sides, or steer by tilting the phone',
    'Fixed: the car "Cop 356B German" crashed the game, in online races for everyone in the room',
    'Fixed: a rare crash in the middle of a race',
    'Report a bug: you can attach your save',
  ] },
  { n: 1, items: [
    '* Press F11 for full screen. It no longer changes the draw distance',
    'HUD size in Mods: Normal, Large or Extra large',
    '* Fixed: error 134 after a race',
    'Fixed: a car you just bought in Evolution was not the chosen one, and the next tournament refused it',
    'Online races start only when the creator of the room starts them',
    '"24 hours" is now the "10 min race": a whole day and night, always 10 minutes',
    'Main page: point at open rooms or races to see the track, the mode and the players',
    'Fixed: a crash after looking at used cars',
    'Fixed: the last digit of your money in Evolution was hidden',
    'Fixed: a false "Connection lost" when you came back to the tab',
    'Fixed: online rooms whose race never started stayed open',
    '"Join when possible" no longer takes you out of a race for a prize car',
    '* Day or night: choose the time of day on the track screen, alone and online',
    '* Online panel in the menus: who is ready to race and which rooms are open. Tick "Join when possible" and it takes you there',
    '* Firefox on Windows: starts twice as fast, no more "Out of memory" in races',
    'Private online rooms with a two-letter code for your friends',
    'Quick race and online open with the car you had last',
    'Fewer graphics card hangs, mostly on laptops with Intel graphics',
    'If the game cannot start, a window says why and what to do',
    '* The game runs in private windows too, without saving',
    '* "Gulliver" cheat online: only your own car gets small',
    'Join the Discord: a button on the main page',
  ] },
];

/** seen: the n of the last window this browser opened, null: none yet. lit: the lamp is on; marks: the blocks above this n are marked as new
 *  (not for a newcomer: for him all of it is new) */
export function whatsNew(seen: string | null): { lit: boolean; marks: number } {
  const top = UPDATES[0].n, n = Number(seen);
  return seen === null || !Number.isInteger(n) || n < 1 ? { lit: true, marks: top } : { lit: n < top, marks: n };
}
