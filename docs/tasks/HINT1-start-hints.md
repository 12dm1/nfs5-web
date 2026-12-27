# HINT1: why the game does not start, in the player's words (2026-12-27)

State: done, tested, in the evening release of 2026-12-27.

A start that failed showed one technical line in the corner ("Error: no WebGPU adapter"), a lost graphics card nothing at all: the picture stood still. About
150 such reports in two days, most of them from browsers that cannot run the game at all. Now a window says what is wrong and what to do, with Reload and the
start page; the technical line stays under it, small.

`web/src/cannot.ts`: `checkBrowser()` looks at the browser before the module (6 MB) is loaded; what fails later is matched by its text (`hintOf`).
Error reports carry the id as `hint`.

| hint | when | what it says |
|---|---|---|
| `old` | no exnref, tail calls or SIMD: Chrome before 137, Safari before 18.4, Firefox before 131 | update; Windows 7 and 8: needs Windows 10; iPhone: iOS 26 |
| `strict` | a new browser that refuses the module: Edge's enhanced security (its interpreter has no exnref), Lockdown Mode, no JIT | how to allow this site |
| `window` | not cross-origin isolated: inside another app or site | a tab of its own in a browser |
| `nogpu` | no `navigator.gpu` | update; Firefox on Linux, Android and Intel Macs: Chrome |
| `adapter` | WebGPU gives no card | graphics acceleration on, driver, a card with DirectX 12 |
| `gpu` | the card's device does not start | restart the browser, driver |
| `memory`, `net`, `files` | no 1 GB of memory; the download broke off; the files did not open | |
| `lost` | the card stopped in the game (UP1's Intel hangs) | reload; the driver |
| `other` | anything else | reload, "Report a bug" |

Checked: `web/tools/hint_test.mjs --part fake` (19 cases by user agent and a missing part, desktop and phone sizes) and `--part real` (Chrome without a GPU, Edge
159 with `--wasm-jitless`, the card lost in the menu and Reload by the keyboard, a start with nothing wrong). Not checked on a real iPhone, Mac or old browser.
The way to Edge's switch: https://learn.microsoft.com/en-us/DeployEdge/microsoft-edge-security-browse-safer
