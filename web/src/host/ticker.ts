// A clock for a page in the background: a browser runs the timers of a hidden page once a second (after five minutes once a minute), those
// of a worker as asked; its messages arrive at once. src/gpu/renderer.ts.
let t: ReturnType<typeof setInterval> | undefined;
onmessage = e => { clearInterval(t); if (e.data) t = setInterval(() => postMessage(0), e.data as number); };
