// Bundles the page and its workers (TypeScript) into web/dist with esbuild.
import * as esbuild from 'esbuild';
import fs from 'node:fs';
import { touchIcon } from './icon.mjs';
const entries = {
  'main': 'src/main.ts',
  'play': 'src/play.ts',
  'host/game-worker': 'src/host/game-worker.ts',
  'host/io-worker': 'src/host/io-worker.ts',
  'host/ticker': 'src/host/ticker.ts',
  'host/clock': 'src/host/clock.ts',
  'audio/worklet': 'src/audio/worklet.ts',
  'nighttool': 'src/nighttool.ts',             // only with --tune, never on the site
};
for (const [k, v] of Object.entries(entries)) if (!fs.existsSync(v)) delete entries[k];
const BUILD = new Date().toISOString().slice(0, 16).replace(/[^0-9]/g, '');
await esbuild.build({ entryPoints: entries, outdir: 'dist', bundle: true, format: 'esm', target: ['chrome120'], sourcemap: true,
  define: { __BUILD__: JSON.stringify(BUILD) }, logLevel: 'warning', loader: { '.txt': 'text' } });
fs.writeFileSync('dist/build.txt', BUILD);          // the server tells it to the open pages (/here): theirs is another one = a new version is out
fs.copyFileSync('src/index.html', 'dist/index.html');
fs.copyFileSync('src/play.html', 'dist/play.html');
// the PLAY page's screenshots: 960 px copies (src/screens) and the README's full size (docs/screens)
fs.mkdirSync('dist/screens/full', { recursive: true });
for (const f of fs.readdirSync('src/screens')) fs.copyFileSync('src/screens/' + f, 'dist/screens/' + f);
if (fs.existsSync('../docs/screens')) for (const f of fs.readdirSync('../docs/screens')) fs.copyFileSync('../docs/screens/' + f, 'dist/screens/full/' + f);
// robots.txt, sitemap.xml, search engines' verification files
for (const f of fs.readdirSync('src/static')) fs.copyFileSync('src/static/' + f, 'dist/' + f);
fs.writeFileSync('dist/touch-icon.png', touchIcon());
console.log('web/dist OK');
