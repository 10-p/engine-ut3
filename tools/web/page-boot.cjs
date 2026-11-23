// First boot of the ut3 target in headless Chromium: serves the assembled root, opens the launcher, fills the
// map / engine options, clicks Start and records every console message and page error until the engine brings
// a world up, crashes, or the time is over. Run it under bin/capped (see run-boot.sh beside it).
//
//   UT3_BOOT_ROOT   the assembled root            (default <frontend>/serve-web-ut3)
//   UT3_BOOT_PORT   the static server's port      (default 24183)
//   UT3_BOOT_MAP    the launcher's map field      (default empty: the game's front end map)
//   UT3_BOOT_TRAVEL the travel options field      (default empty)
//   UT3_BOOT_OPTS   the engine options field      (default -nullrhi -nosound -unattended -log)
//   UT3_BOOT_SECS   how long to wait after Start  (default 240)
//   UT3_BOOT_AFTER  seconds to keep recording after the world is up (default 15)
//   UT3_BOOT_OUT    output folder                 (default <work>/.cache/web-boot)
//   UT3_BOOT_KEEP_PROFILE=1  keep the browser profile (the OPFS package cache) for the next run
//   UT3_BOOT_STEPS  what to do once the world is up and UT3_BOOT_AFTER has passed, steps divided by ';':
//                     wait <seconds> | size <w>x<h> (the browser's viewport) | key <Name> (Playwright's key names)
//                     | keydown <Name> | keyup <Name> | click <x> <y> (in the canvas) | pageclick <x> <y> (in the page)
//                     | move <dx> <dy> (relative,
//                     in ten small moves) | exec <console command> (its output is logged) | shot <name>
//                     | mousedown [left|right|middle] | mouseup [button] (at the pointer, for a drag with move)
//                     | lock (says whether the pointer is locked to the canvas) | eval <script> (run in the page, its
//                       value logged) | evalfile <path> (a script file run in the page, its value, awaited, logged)
//                     | type <text> (typed at the keyboard's focus)
//                     | tabwait <seconds> (until another tab of the page, the editor's play tab, brings its world up)
//                     | tabshot <name> (that tab's picture) | tabreload (that tab reloaded, as a player refreshes it)
//                     | memdump <name> (the browser's memory accounting per process and allocator, as
//                       boot-<stamp>-<name>.trace.json; the page's own process does not answer, see the step)
//                     | profile <seconds> <name> (the browser's CPU profile of every thread, as
//                       boot-<stamp>-<name>.trace.json; tools/web/profile-summary.py reads it)
//                     | drag <w0>x<h0> <w1>x<h1> <steps> <ms> (the viewport sized from one to the other in steps, as
//                       a window dragged by its corner) | canvas (the canvas's box and what the engine draws at)
//   UT3_BOOT_BROWSER   headed-gl: a window on display :0 (UT3_BOOT_DISPLAY) with ANGLE's OpenGL backend, not the
//                      headless Vulkan one
//   UT3_BOOT_EXECUTABLE   another Chromium's program in place of Playwright's own (the system's newer one)
//   UT3_BOOT_CHROME_ARGS  more browser switches, divided by spaces
//   UT3_BOOT_ENGINE    a folder holding SDLLaunch.js and SDLLaunch.wasm (or the editor's SDLLaunch-editor.*) to run
//                      in place of the root's (another build tree's web folder: for comparing builds)
//   UT3_BOOT_INJECT    a script appended to the glue bundle the page loads, so that it runs on the engine's thread
//   UT3_BOOT_READY     the log line (a regular expression) after which the steps run   (default a world up for play)
//   UT3_BOOT_VIEWPORT  the browser's viewport at the start, <w>x<h>    (default 1024x768)
//   UT3_BOOT_DPR       the device pixel ratio                           (default 1)
//   UT3_BOOT_QUERY     the launcher's query string, e.g. ?editor=1 (the editor build)
//   UT3_BOOT_MBIT      a connection of that many megabits a second: the page is served through a pacing proxy, all
//                      its downloads together at that rate (the files' own server is on the next port)
//   UT3_BOOT_EARLY_SIZE  viewport sizes <w>x<h>,... set one after the other, 1.5 s apart, right after Start
'use strict';
const fs = require('fs');
const path = require('path');
const { spawn } = require('child_process');

const FE = process.env.UT3_FRONTEND || '/home/ion/WorkUT3/frontend';
const ROOT = process.env.UT3_BOOT_ROOT || path.join(FE, 'serve-web-ut3');
const PORT = parseInt(process.env.UT3_BOOT_PORT || '24183', 10);
const MAP = process.env.UT3_BOOT_MAP || '';
const TRAVEL = process.env.UT3_BOOT_TRAVEL || '';
const OPTS = process.env.UT3_BOOT_OPTS !== undefined ? process.env.UT3_BOOT_OPTS : '-nullrhi -nosound -unattended -log';
const SECS = parseInt(process.env.UT3_BOOT_SECS || '240', 10);
const AFTER = parseInt(process.env.UT3_BOOT_AFTER || '15', 10);
const OUT = process.env.UT3_BOOT_OUT || '/home/ion/WorkUT3/.cache/web-boot';
const KEEP = process.env.UT3_BOOT_KEEP_PROFILE === '1';
const [VIEW_W, VIEW_H] = (process.env.UT3_BOOT_VIEWPORT || '1024x768').split('x').map((v) => parseInt(v, 10));
const DPR = parseFloat(process.env.UT3_BOOT_DPR || '1');
const STEPS = (process.env.UT3_BOOT_STEPS || '').split(';').map((x) => x.trim()).filter(Boolean);
const READY = new RegExp(process.env.UT3_BOOT_READY || 'Bringing World .* up for play');

const { chromium } = require(path.join(FE, 'node_modules', '@playwright', 'test'));
const { GPU_LAUNCH_ARGS } = require(path.join(FE, 'packages', 'e2e', 'lib', 'gpu.js')); // also drops DISPLAY
const { EXPAND_SECTIONS_SEAM } = require(path.join(FE, 'packages', 'e2e', 'lib', 'launcher-sections.js'));

fs.mkdirSync(OUT, { recursive: true });
const stamp = new Date().toISOString().replace(/[-:.]/g, '').slice(0, 15);
const LOG = path.join(OUT, `boot-${stamp}.log`);
const SHOT = path.join(OUT, `boot-${stamp}.png`);
const t0 = Date.now();
const lines = [];
const log = (kind, text) => {
    const line = `+${((Date.now() - t0) / 1000).toFixed(2)}s [${kind}] ${text}`;
    lines.push({ kind, text });
    fs.appendFileSync(LOG, line + '\n');
};
const say = (s) => {
    console.log(s);
    log('test', s);
};

function cgroupDir() {
    try {
        const line = fs.readFileSync('/proc/self/cgroup', 'utf8').split('\n').find((l) => l.startsWith('0::'));
        const dir = '/sys/fs/cgroup' + line.slice(3).trim();
        return fs.existsSync(dir + '/memory.current') ? dir : null;
    } catch {
        return null;
    }
}
const readInt = (f) => {
    try {
        return parseInt(fs.readFileSync(f, 'utf8'), 10);
    } catch {
        return null;
    }
};
const MiB = (n) => (n == null ? 'n/a' : `${(n / 1048576).toFixed(0)} MiB`);

async function waitForServer(url, ms) {
    const end = Date.now() + ms;
    while (Date.now() < end) {
        try {
            const r = await fetch(url);
            if (r.ok) return true;
        } catch {
            /* not up yet */
        }
        await new Promise((r) => setTimeout(r, 200));
    }
    return false;
}

(async () => {
    say(`root=${ROOT} port=${PORT} map="${MAP}" travel="${TRAVEL}" opts="${OPTS}" wait=${SECS}s log=${LOG}`);
    // A server left on the port by an interrupted run would answer in place of this run's, with its own root.
    if (await waitForServer(`http://localhost:${PORT}/ufront-target.json`, 400)) {
        say(`port ${PORT} already has a server (a leftover of another run?): stop it, or set UT3_BOOT_PORT`);
        process.exit(3);
    }
    const MBIT = parseFloat(process.env.UT3_BOOT_MBIT || '0');
    const SERVER_PORT = MBIT > 0 ? PORT + 1 : PORT;
    const server = spawn(
        process.execPath,
        [path.join(FE, 'packages', 'build', 'bin', 'ufront-serve.mjs'), '--root', ROOT, '--port', String(SERVER_PORT), '--host', '127.0.0.1'],
        { stdio: ['ignore', 'pipe', 'pipe'] },
    );
    if (MBIT > 0) {
        // The pacing proxy: every response's body goes out in small pieces, each at its turn on one clock, so that
        // all downloads together make the rate.
        const http = require('http');
        const bytesPerMs = (MBIT * 1000000) / 8 / 1000;
        let nextFree = 0;
        const pace = (bytes) => {
            const now = Date.now();
            nextFree = Math.max(nextFree, now) + bytes / bytesPerMs;
            return new Promise((r) => setTimeout(r, Math.max(0, nextFree - now)));
        };
        http.createServer((req, res) => {
            const up = http.request({ host: '127.0.0.1', port: SERVER_PORT, path: req.url, method: req.method, headers: req.headers }, async (ur) => {
                res.writeHead(ur.statusCode, ur.headers);
                try {
                    for await (const chunk of ur) {
                        for (let at = 0; at < chunk.length; at += 16384) {
                            const piece = chunk.subarray(at, at + 16384);
                            await pace(piece.length);
                            if (!res.write(piece)) await new Promise((r) => res.once('drain', r));
                        }
                    }
                    res.end();
                } catch (e) {
                    res.destroy();
                }
            });
            up.on('error', () => res.destroy());
            req.pipe(up);
        }).listen(PORT, '127.0.0.1');
        say(`a connection of ${MBIT} Mbit/s (pacing proxy on ${PORT}, files on ${SERVER_PORT})`);
    }
    server.stdout.on('data', (d) => log('server', String(d).trimEnd()));
    server.stderr.on('data', (d) => log('server-err', String(d).trimEnd()));
    const BASE = `http://localhost:${PORT}/`;
    if (!(await waitForServer(BASE + 'ufront-target.json', 20000))) {
        say('the static server did not come up');
        server.kill();
        process.exit(3);
    }

    const profileDir = KEEP ? path.join(OUT, 'profile-kept') : fs.mkdtempSync(path.join(OUT, 'profile-'));
    fs.mkdirSync(profileDir, { recursive: true });
    // UT3_BOOT_BROWSER=headed-gl: a window on the machine's display (:0) with ANGLE's OpenGL backend, which has
    // what the headless recipe's Vulkan backend lacks (KHR_parallel_shader_compile, ASTC and ETC2 textures).
    let launchArgs = [...GPU_LAUNCH_ARGS];
    if (process.env.UT3_BOOT_BROWSER === 'headed-gl') {
        process.env.DISPLAY = process.env.UT3_BOOT_DISPLAY || ':0';
        launchArgs = launchArgs.filter((a) => a !== '--headless=new' && !a.startsWith('--use-angle')).concat(['--use-angle=gl']);
    }
    // UT3_BOOT_CHROME_ARGS: more switches (--disable-gpu-vsync --disable-frame-rate-limit: frames as fast as they come)
    launchArgs = launchArgs.concat((process.env.UT3_BOOT_CHROME_ARGS || '').split(' ').filter(Boolean));
    const context = await chromium.launchPersistentContext(profileDir, {
        headless: false, // the GPU args carry --headless=new
        ...(process.env.UT3_BOOT_EXECUTABLE ? { executablePath: process.env.UT3_BOOT_EXECUTABLE } : {}),
        args: [...launchArgs, '--mute-audio'], // muting is on the output stream only: the audio graph runs
        viewport: { width: VIEW_W, height: VIEW_H },
        deviceScaleFactor: DPR,
    });
    await context.addInitScript(EXPAND_SECTIONS_SEAM);
    if (process.env.UT3_BOOT_ENGINE) {
        // the engine of another build tree's web folder in place of the assembled root's (the root is not touched)
        const dir = process.env.UT3_BOOT_ENGINE;
        for (const [name, type] of [['SDLLaunch.js', 'text/javascript'], ['SDLLaunch.wasm', 'application/wasm'],
            ['SDLLaunch-editor.js', 'text/javascript'], ['SDLLaunch-editor.wasm', 'application/wasm']]) {
            if (!fs.existsSync(path.join(dir, name))) continue;
            await context.route('**/' + name + '*', async (route) => {
                const response = await route.fetch();
                await route.fulfill({ response, body: fs.readFileSync(path.join(dir, name)), contentType: type });
            });
        }
        say(`engine: ${dir}`);
    }
    if (process.env.UT3_BOOT_INJECT) {
        // a script appended to the glue bundle as this browser gets it: the engine's thread loads that bundle, so
        // the script runs there (the front end's packages/e2e/tools/gl-census-inject.js and gl-time-inject.js)
        const extra = fs.readFileSync(process.env.UT3_BOOT_INJECT, 'utf8');
        await context.route('**/ufront-glue.js*', async (route) => {
            const response = await route.fetch();
            await route.fulfill({ response, body: (await response.text()) + '\n;' + extra });
        });
    }
    const page = context.pages()[0] || (await context.newPage());

    const fetched = new Map(); // asset path -> {status, bytes}
    let state = { world: null, crash: null };
    const CRASH = /^Critical: |RuntimeError|Aborted\(|memory access out of bounds|unreachable|table index is out of bounds|Assertion failed|appError|WasmFS hook fired|\[SHELL\].*crash/i;
    const onLine = (kind, text) => {
        log(kind, text);
        if (!state.world && READY.test(text)) state.world = Date.now();
        if (!state.crash && CRASH.test(text)) state.crash = { at: Date.now(), text };
        if (/frames [\d.]+ fps; frame ms/.test(text)) state.fpsLine = text;
        if (/The viewport follows the canvas/.test(text)) say(text);
    };
    page.on('console', (msg) => {
        const loc = msg.location();
        const where = loc && loc.url && !/SDLLaunch|ufront-glue|assets\/index/.test(loc.url) ? ` (${loc.url}:${loc.lineNumber})` : '';
        onLine(`console.${msg.type()}`, msg.text() + where);
    });
    page.on('pageerror', (err) => onLine('pageerror', `${err.message}\n${err.stack || ''}`));
    page.on('crash', () => onLine('pageerror', 'PAGE CRASHED (renderer process gone)'));
    page.on('worker', (w) => log('worker', `started ${w.url()}`));
    // Another tab the page opens (the editor's Play): its console is logged as tab2, and its world noted.
    const tab2 = { page: null, world: null };
    context.on('page', (p) => {
        if (p === page) return;
        tab2.page = p;
        tab2.world = null;
        say(`another tab opened`);
        p.on('console', (msg) => {
            const text = msg.text();
            log(`tab2.console.${msg.type()}`, text);
            if (!tab2.world && /Bringing World .* up for play/.test(text)) tab2.world = Date.now();
            if (CRASH.test(text)) say(`tab2: ${text}`);
        });
        p.on('framenavigated', (f) => {
            if (f === p.mainFrame()) say(`tab2 at ${f.url()}`);
        });
        p.on('pageerror', (err) => log('tab2.pageerror', err.message));
    });
    page.on('requestfailed', (r) => log('requestfailed', `${r.url()} ${r.failure() ? r.failure().errorText : ''}`));
    page.on('response', (r) => {
        const u = r.url();
        if (!u.startsWith(BASE)) return;
        const p = decodeURIComponent(u.slice(BASE.length).split('?')[0]);
        if (/^(UTGame|Engine)\//.test(p)) {
            const len = parseInt(r.headers()['content-length'] || '0', 10);
            fetched.set(p, { status: r.status(), bytes: len });
            log('fetch', `${r.status()} ${p} ${len}`);
        } else if (r.status() >= 400) log('http', `${r.status()} ${p}`);
    });

    const cg = cgroupDir();
    let peak = 0;
    const memTimer = setInterval(() => {
        const cur = cg ? readInt(cg + '/memory.current') : null;
        if (cur != null && cur > peak) peak = cur;
    }, 1000);
    const memLog = setInterval(() => log('mem', `cgroup=${MiB(cg ? readInt(cg + '/memory.current') : null)} peak=${MiB(peak)}`), 10000);

    let exit = 1;
    try {
        await page.goto(BASE + (process.env.UT3_BOOT_QUERY || ''), { waitUntil: 'domcontentloaded', timeout: 60000 });
        say(`crossOriginIsolated=${await page.evaluate(() => self.crossOriginIsolated === true)}`);
        await page.locator('#start-btn').waitFor({ state: 'visible', timeout: 120000 });
        // Engine options live in the collapsed Advanced fieldset.
        await page.locator('.p-fieldset-legend').filter({ hasText: 'Advanced' }).first().click().catch(() => {});
        if (MAP) await page.fill('#map-input', MAP, { timeout: 30000 });
        if (TRAVEL) await page.fill('#travel-options', TRAVEL, { timeout: 30000 });
        await page.fill('#engine-options', OPTS, { timeout: 30000 });
        // Start is enabled once the launcher is ready (file list loaded, precache done).
        await page.waitForFunction(() => { const b = document.querySelector('#start-btn'); return b && !b.disabled; }, null, { timeout: 120000 });
        await page.screenshot({ path: SHOT.replace('.png', '-launcher.png'), timeout: 20000 }).catch(() => {});
        await page.locator('#start-btn').click();
        say('Start clicked');
        if (process.env.UT3_BOOT_EARLY_SIZE) {
            // a window sized while the game is still starting and loading
            const sizes = process.env.UT3_BOOT_EARLY_SIZE.split(',').map((v) => v.split('x').map((n) => parseInt(n, 10)));
            for (const [w, h] of sizes) {
                await new Promise((r) => setTimeout(r, 1500));
                await page.setViewportSize({ width: w, height: h });
                say(`early size ${w}x${h}`);
            }
        }

        const end = Date.now() + SECS * 1000;
        while (Date.now() < end) {
            if (state.world && Date.now() - state.world > AFTER * 1000) break;
            if (state.crash && Date.now() - state.crash.at > 8000) break;
            await new Promise((r) => setTimeout(r, 250));
        }
        if (state.world && !state.crash) {
            const canvas = page.locator('#canvas');
            let mx = 0, my = 0;
            for (const step of STEPS) {
                const [verb, ...rest] = step.split(/\s+/);
                const arg = rest.join(' ');
                try {
                    if (verb === 'wait') await new Promise((r) => setTimeout(r, parseFloat(arg) * 1000));
                    else if (verb === 'size') {
                        const [w, h] = arg.split('x').map((v) => parseInt(v, 10));
                        await page.setViewportSize({ width: w, height: h });
                    } else if (verb === 'drag') {
                        const [w0, h0] = rest[0].split('x').map((v) => parseInt(v, 10));
                        const [w1, h1] = rest[1].split('x').map((v) => parseInt(v, 10));
                        const n = parseInt(rest[2], 10);
                        const ms = parseInt(rest[3], 10);
                        for (let i = 0; i <= n; i++) {
                            const t = i / n;
                            await page.setViewportSize({ width: Math.round(w0 + (w1 - w0) * t), height: Math.round(h0 + (h1 - h0) * t) });
                            await new Promise((r) => setTimeout(r, ms / n));
                        }
                    } else if (verb === 'canvas') {
                        const box = await page.evaluate(() => {
                            const c = document.querySelector('#canvas');
                            const r = c.getBoundingClientRect();
                            return { css: [r.width, r.height], dpr: window.devicePixelRatio, want: [Math.round(r.width * window.devicePixelRatio), Math.round(r.height * window.devicePixelRatio)] };
                        });
                        const fps = await Promise.race([
                            page.evaluate(async () => {
                                await window.ueExecResult('FPSLOG 1', 3000);
                                return null;
                            }),
                            new Promise((r) => setTimeout(() => r(null), 4000)),
                        ]);
                        state.fpsLine = null;
                        const until = Date.now() + 3500;
                        while (!state.fpsLine && Date.now() < until) await new Promise((r) => setTimeout(r, 100));
                        await page.evaluate(() => window.ueExecResult('FPSLOG 0', 3000)).catch(() => {});
                        const m = state.fpsLine && /([\d.]+) fps;.*; (\d+)x(\d+);/.exec(state.fpsLine);
                        const got = m ? [parseInt(m[2], 10), parseInt(m[3], 10)] : null;
                        say(`canvas: css ${box.css.join('x')} dpr ${box.dpr} -> wants ${box.want.join('x')}; the engine draws ${got ? got.join('x') : '?'} at ${m ? m[1] : '?'} fps ${got && got[0] === box.want[0] && got[1] === box.want[1] ? 'the canvas itself' : 'ANOTHER SIZE (a shape or size the game is not drawn in: fitted, or a fault)'}`);
                        continue;
                    } else if (verb === 'eval') {
                        const result = await page.evaluate((code) => { try { return String(eval(code)); } catch (e) { return 'error: ' + e; } }, rest.join(' '));
                        log('test', `eval: ${result}`);
                    } else if (verb === 'evalfile') {
                        const code = fs.readFileSync(arg, 'utf8');
                        const result = await page.evaluate(async (c) => { try { return String(await eval(c)); } catch (e) { return 'error: ' + e; } }, code);
                        log('test', `evalfile ${path.basename(arg)}: ${result}`);
                    } else if (verb === 'mousedown') await page.mouse.down({ button: arg || 'left' });
                    else if (verb === 'mouseup') await page.mouse.up({ button: arg || 'left' });
                    else if (verb === 'key') await page.keyboard.press(arg);
                    else if (verb === 'keydown') await page.keyboard.down(arg);
                    else if (verb === 'keyup') await page.keyboard.up(arg);
                    else if (verb === 'click' || verb === 'pageclick') {
                        const box = verb === 'click' ? await canvas.boundingBox() : { x: 0, y: 0 };
                        mx = box.x + parseFloat(rest[0]);
                        my = box.y + parseFloat(rest[1]);
                        await page.mouse.move(mx - 1, my);
                        await page.mouse.move(mx, my);
                        // (a hand rests on the place before it presses: the game finds what is under the cursor once a frame)
                        await new Promise((r) => setTimeout(r, 150));
                        await page.mouse.down();
                        await new Promise((r) => setTimeout(r, 80));
                        await page.mouse.up();
                    } else if (verb === 'move') {
                        const dx = parseFloat(rest[0]) / 10, dy = parseFloat(rest[1]) / 10;
                        for (let i = 0; i < 10; i++) {
                            mx += dx;
                            my += dy;
                            await page.mouse.move(mx, my);
                            await new Promise((r) => setTimeout(r, 30));
                        }
                    } else if (verb === 'exec') {
                        const out = await Promise.race([
                            page.evaluate((c) => window.ueExecResult(c, 8000), arg),
                            new Promise((r) => setTimeout(() => r('(no answer)'), 10000)),
                        ]);
                        say(`exec "${arg}": ${typeof out === 'string' ? out.trim() : JSON.stringify(out)}`);
                        continue;
                    } else if (verb === 'profile') {
                        // the browser's sampling profiler on every thread of the page (workers too), as a trace file
                        const secs = parseFloat(rest[0]);
                        const file = path.join(OUT, `boot-${stamp}-${rest[1] || 'profile'}.trace.json`);
                        const cdp = await context.newCDPSession(page);
                        const events = [];
                        cdp.on('Tracing.dataCollected', (e) => events.push(...e.value));
                        const done = new Promise((r) => cdp.once('Tracing.tracingComplete', r));
                        await cdp.send('Tracing.start', {
                            transferMode: 'ReportEvents',
                            traceConfig: { includedCategories: ['disabled-by-default-v8.cpu_profiler', '__metadata'], excludedCategories: ['*'] },
                        });
                        await new Promise((r) => setTimeout(r, secs * 1000));
                        await cdp.send('Tracing.end');
                        await done;
                        await cdp.detach().catch(() => {});
                        fs.writeFileSync(file, JSON.stringify(events));
                        say(`profile: ${secs} s, ${events.length} trace events in ${file}`);
                        continue;
                    } else if (verb === 'memdump') {
                        // the browser's own account of its memory (memory-infra), every process, as a trace file and
                        // one line per process: its allocators' sizes, the largest first. The page's own process does
                        // not answer while its workers wait in Atomics.wait (tools/web/page-memory.sh measures it)
                        const file = path.join(OUT, `boot-${stamp}-${arg || 'memdump'}.trace.json`);
                        const cdp = await context.newCDPSession(page);
                        const events = [];
                        cdp.on('Tracing.dataCollected', (e) => events.push(...e.value));
                        const done = new Promise((r) => cdp.once('Tracing.tracingComplete', r));
                        await cdp.send('Tracing.start', {
                            transferMode: 'ReportEvents',
                            traceConfig: {
                                includedCategories: ['disabled-by-default-memory-infra', '__metadata'],
                                excludedCategories: ['*'],
                                memoryDumpConfig: { triggers: [] },
                            },
                        });
                        const dumped = await cdp.send('Tracing.requestMemoryDump', { deterministic: false, levelOfDetail: 'detailed' }).catch((e) => ({ success: false, error: String(e) }));
                        await cdp.send('Tracing.end');
                        await done;
                        await cdp.detach().catch(() => {});
                        fs.writeFileSync(file, JSON.stringify(events));
                        const names = {};
                        for (const e of events) if (e.ph === 'M' && e.name === 'process_name') names[e.pid] = e.args.name;
                        for (const e of events) {
                            const all = e.ph === 'v' && e.args && e.args.dumps && e.args.dumps.allocators;
                            if (!all) continue;
                            const top = Object.entries(all)
                                .filter(([k]) => !k.includes('/'))
                                .map(([k, v]) => [k, parseInt(((v.attrs || {}).size || {}).value || '0', 16)])
                                .filter(([, n]) => n >= 1048576)
                                .sort((a, b) => b[1] - a[1]);
                            say(`memdump ${names[e.pid] || e.pid}: ${top.map(([k, n]) => `${k} ${MiB(n)}`).join(', ')}`);
                        }
                        say(`memdump: ${dumped.success === false ? 'failed ' + (dumped.error || '') : 'taken'}, ${events.length} trace events in ${file}`);
                        continue;
                    } else if (verb === 'type') {
                        await page.keyboard.type(arg, { delay: 60 });
                    } else if (verb === 'tabwait') {
                        const until = Date.now() + parseFloat(arg) * 1000;
                        while (Date.now() < until && !tab2.world) await new Promise((r) => setTimeout(r, 250));
                        say(`tabwait: ${tab2.page ? (tab2.world ? 'its world is up' : 'no world yet') : 'no other tab'}`);
                        continue;
                    } else if (verb === 'tabshot') {
                        if (tab2.page) await tab2.page.screenshot({ path: SHOT.replace('.png', `-tab-${arg}.png`), timeout: 20000 });
                    } else if (verb === 'tabreload') {
                        if (tab2.page) {
                            tab2.world = null;
                            await tab2.page.reload({ waitUntil: 'domcontentloaded', timeout: 60000 });
                        }
                    } else if (verb === 'shot') {
                        await page.screenshot({ path: SHOT.replace('.png', `-${arg}.png`), timeout: 20000 });
                    } else if (verb === 'lock') {
                        const l = await page.evaluate(() => {
                            const c = document.querySelector('#canvas');
                            const r = c.getBoundingClientRect();
                            return { locked: document.pointerLockElement === c, css: [r.width, r.height], dpr: window.devicePixelRatio, fullscreen: !!document.fullscreenElement };
                        });
                        say(`lock: ${JSON.stringify(l)}`);
                        continue;
                    } else say(`unknown step "${step}"`);
                    say(`step: ${step}`);
                } catch (e) {
                    say(`step "${step}" failed: ${e.message.split('\n')[0]}`);
                }
                if (state.crash) break;
            }
        }
        const fetchedBytes = [...fetched.values()].reduce((a, v) => a + (v.bytes || 0), 0);
        say(
            state.world
                ? `WORLD UP ${((state.world - t0) / 1000).toFixed(1)}s after the script started`
                : state.crash
                  ? `STOPPED ON: ${state.crash.text.split('\n')[0]}`
                  : `NO WORLD after ${SECS}s`,
        );
        say(`asset files fetched: ${fetched.size} (${MiB(fetchedBytes)} by content-length); cgroup memory peak ${MiB(peak)}`);
        const pageMem = await Promise.race([
            page.evaluate(() => {
                const pm = performance.memory || {};
                let wasm = null;
                try {
                    // eslint-disable-next-line no-undef
                    wasm = Module.HEAPU8.length;
                } catch (e) {
                    /* no module */
                }
                return { jsHeap: pm.usedJSHeapSize || null, wasm };
            }),
            new Promise((r) => setTimeout(() => r(null), 10000)),
        ]).catch(() => null);
        say(`page memory: ${pageMem ? `wasm heap ${MiB(pageMem.wasm)}, main JS heap ${MiB(pageMem.jsHeap)}` : 'not readable'}`);
        // Sound: OpenAL Soft's own account of its Web Audio output, and two seconds of the level on its worklet node.
        const sound = await Promise.race([
            page.evaluate(async () => {
                const S = globalThis.__alsoftWeb;
                if (!S || !S.ctx) return null;
                const out = { stats: S.stats ? S.stats() : null, rms: null, peak: null };
                if (S.node) {
                    const an = S.ctx.createAnalyser();
                    an.fftSize = 2048;
                    S.node.connect(an);
                    const buf = new Float32Array(an.fftSize);
                    let sum = 0, n = 0, peak = 0;
                    for (let i = 0; i < 40; i++) {
                        await new Promise((r) => setTimeout(r, 50));
                        an.getFloatTimeDomainData(buf);
                        for (const v of buf) { sum += v * v; n++; if (Math.abs(v) > peak) peak = Math.abs(v); }
                    }
                    S.node.disconnect(an);
                    out.rms = Math.sqrt(sum / n);
                    out.peak = peak;
                }
                return out;
            }),
            new Promise((r) => setTimeout(() => r('timed out'), 10000)),
        ]).catch((e) => 'failed: ' + e.message);
        say(`sound: ${sound ? JSON.stringify(sound) : 'no Web Audio output (the build has no sound, or -nosound)'}`);
        exit = state.world && !state.crash ? 0 : 1;
    } catch (e) {
        say(`script error: ${e.stack || e}`);
    }
    await Promise.race([
        page.screenshot({ path: SHOT, timeout: 20000 }),
        new Promise((r) => setTimeout(r, 25000)),
    ]).catch((e) => say(`screenshot failed: ${e.message}`));
    say(`screenshot: ${SHOT}`);
    // What the engine wrote into the virtual file system (its generated inis, logs), read on the page's main
    // thread; a dead engine thread can leave this hanging, hence the time limit.
    const probe = await Promise.race([
        page.evaluate(() => {
            // eslint-disable-next-line no-undef
            const F = FS;
            const out = {};
            for (const d of ['/', '/Binaries', '/UTGame', '/UTGame/Config', '/UTGame/Logs', '/UTGame/SaveData']) {
                try {
                    out[d] = F.readdir(d).filter((n) => n !== '.' && n !== '..');
                } catch (e) {
                    out[d] = 'ERR ' + (e && e.message ? e.message : e);
                }
            }
            try {
                const b = F.readFile('/UTGame/Config/UTEngine.ini');
                out.utEngineIni = { size: b.length, head: Array.from(b.slice(0, 24)).map((x) => x.toString(16).padStart(2, '0')).join(' ') };
            } catch (e) {
                out.utEngineIni = 'ERR ' + (e && e.message ? e.message : e);
            }
            return out;
        }),
        new Promise((r) => setTimeout(() => r('timed out'), 10000)),
    ]).catch((e) => 'failed: ' + e.message);
    say(`file system probe: ${JSON.stringify(probe)}`);
    clearInterval(memTimer);
    clearInterval(memLog);
    await Promise.race([context.close(), new Promise((r) => setTimeout(r, 15000))]).catch(() => {});
    server.kill();
    if (!KEEP) fs.rmSync(profileDir, { recursive: true, force: true, maxRetries: 3, retryDelay: 500 });
    console.log(`log: ${LOG}`);
    process.exit(exit);
})();
