const { chromium } = require('../ts/node_modules/playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs/promises');
const path = require('node:path');

(async () => {
    const browser = await chromium.launch({headless: true, args: ['--no-sandbox', '--enable-unsafe-swiftshader', '--use-gl=angle', '--use-angle=swiftshader']});
    try {
        const page = await browser.newPage({viewport: {width: 1280, height: 900}});
        const errors = [];
        const distroRequests = [];
        page.on('request', r => {
            if (new URL(r.url()).pathname.endsWith('/distros/alpine.erofs'))
                distroRequests.push({url: r.url(), range: r.headers().range ?? null});
        });
        const consoleMessages = [];
        page.on('pageerror', e => errors.push(String(e)));
        page.on('console', m => {
            consoleMessages.push(m.type() + ': ' + m.text());
            if (consoleMessages.length > 100) consoleMessages.shift();
        });
        page.on('requestfailed', r => consoleMessages.push('request failed: ' + r.url() + ': ' + r.failure()?.errorText));
        const base = process.env.ESC_QA_URL || 'http://127.0.0.1:4173/';
        let phase = 'navigation';
        const wait = (predicate, arg, timeout = 30000) =>
            page.waitForFunction(predicate, arg, {timeout, polling: 100});
        const ready = async (name, timeout = 30000) => {
            await wait(n => {
                const s = document.querySelector('#status');
                return s?.textContent?.startsWith('Ready · ' + n + ' ·') ||
                    s?.getAttribute('data-error') === 'true';
            }, name, timeout);
            assert.match(await page.locator('#status').textContent(), new RegExp('^Ready · ' + name + ' ·'));
        };
        const trace = () => page.evaluate(() => globalThis.playgroundTrace?.());
        const screen = () => page.evaluate(() => globalThis.playgroundScreen?.());
        const selectDemo = async name => {
            const button = page.locator('[data-demo="' + name + '"]');
            if (!await button.isVisible()) await page.locator('details summary').click();
            await button.click();
            await ready(name);
        };
        try {
            await page.goto(new URL('playground.html?qa=1&mode=demo', base).href);
            assert.equal(await page.evaluate(() => crossOriginIsolated), false, 'simulate GitHub Pages');
            phase = 'OFFWORLD startup and workspace navigation';
            await ready('offworld', 120000);
            const workspace = async (marker, capture) => {
                await wait(m => (globalThis.playgroundScreen?.() || '').includes(m), marker);
                await page.evaluate(() => new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve))));
                if (process.env.ESC_QA_OUT) await page.screenshot({path: path.join(process.env.ESC_QA_OUT, capture + '.png')});
            };
            await workspace('OPERATIONS / CASE INDEX', 'offworld-operations');
            assert.equal(new URL(page.url()).searchParams.get('mode'), 'demo');
            await page.locator('canvas').focus();
            phase = 'OFFWORLD pagination';
            await page.keyboard.press('ArrowRight');
            await wait(() => (globalThis.playgroundScreen?.() || '').includes('Rachael / Tyrell'));
            await page.keyboard.press('Tab');
            phase = 'OFFWORLD registry search';
            await workspace('REGISTRY / SUBJECT SEARCH', 'offworld-registry');
            await page.keyboard.type('Rachael');
            await wait(() => (globalThis.playgroundScreen?.() || '').includes('Experimental memory profile'));
            await page.keyboard.press('Tab');
            phase = 'OFFWORLD notes editor';
            await workspace('CASE NOTES / LOCAL EDITOR', 'offworld-notes');
            await page.keyboard.type('QA record');
            await wait(() => (globalThis.playgroundScreen?.() || '').includes('QA record'));
            await page.keyboard.press('Tab');
            phase = 'OFFWORLD archive selection';
            await workspace('ARCHIVE / FIXTURE FILES', 'offworld-archive');
            await page.keyboard.press('ArrowDown');
            await page.keyboard.press('Enter');
            await wait(() => (globalThis.playgroundScreen?.() || '').includes('VOIGHT-KAMPFF / INTERVIEW ARCHIVE'));
            await page.keyboard.press('Tab');
            phase = 'OFFWORLD telemetry scroll';
            await workspace('TELEMETRY / OFFLINE EVENT STREAM', 'offworld-telemetry');
            await page.keyboard.press('End');
            await wait(() => (globalThis.playgroundScreen?.() || '').includes('Awaiting operator input'));
            console.log('PASS: OFFWORLD tabs, paging, search, editing, archive selection and scroll');

            phase = 'shell startup';
            await selectDemo('shell');
            assert.equal(new URL(page.url()).searchParams.get('mode'), 'shell');
            // OPENED is exec success, not a login shell prompt. Do not type
            // until startup files have run and the real prompt is visible.
            await wait(() => {
                const q = globalThis.playgroundTrace?.();
                const plain = q?.session?.trace?.replace(/\x1b\[[0-?]*[ -/]*[@-~]/g, '') || '';
                return q?.session?.name === 'shell' &&
                    (/[⇒❯#$]\s*$/.test(plain) || !!q.session.error || !!q.session.ended);
            });
            const startup = await trace();
            assert.equal(startup.shellPath, process.env.ESC_QA_SHELL || '/bin/sh', 'expected shell profile');
            assert.equal(startup.session.error, null, 'shell startup error');
            assert.equal(startup.session.ended, null, 'shell ended before command');
            await page.locator('canvas').focus();
            assert.equal(await page.evaluate(() => document.activeElement?.id), 'escapade', 'keyboard target');
            assert.ok(startup.session.trace.includes('charade'), 'Dream prompt label');
            assert.ok(startup.session.trace.includes('\ue0b0'), 'Powerline separator');
            assert.match(startup.session.trace, /\x1b\[[0-9;]*(?:38|48);2;/, 'truecolor prompt');
            await wait(() => {
                const s = globalThis.playgroundScreen?.() || '';
                return s.includes('charade') && s.includes('\ue0b0');
            });
            if (process.env.ESC_QA_OUT) await page.screenshot({path: path.join(process.env.ESC_QA_OUT, 'dream-shell.png')});
            console.log('PASS: shell prompt, Powerline, truecolor and focus');

            phase = 'DOM keyboard to PTY';
            const before = await trace();
            const command = 'uname -m';
            await page.keyboard.type(command, {delay: 15});
            await page.keyboard.press('Enter');
            await wait(n => {
                const s = globalThis.playgroundTrace?.()?.session;
                return s && (s.sentBytes >= n || !!s.error || !!s.ended);
            }, before.session.sentBytes + command.length + 1);
            const sent = await trace();
            assert.equal(sent.session.error, null, 'PTY write error');
            assert.ok(sent.session.inputBytes >= before.session.inputBytes + command.length + 1, 'DOM input bytes');
            assert.ok(sent.session.sentBytes >= before.session.sentBytes + command.length + 1, 'PTY accepted input bytes');
            console.log('PASS: keyboard bytes accepted by PTY');

            phase = 'guest command output';
            await wait(() => {
                const s = globalThis.playgroundTrace?.()?.session;
                return s && (/(?:^|[\r\n])aarch64(?:[\r\n]|$)/.test(s.trace) || !!s.error || !!s.ended);
            });
            const result = await trace();
            assert.match(result.session.trace, /(?:^|[\r\n])aarch64(?:[\r\n]|$)/, 'guest uname output');
            console.log('PASS: raw AArch64 guest response');

            phase = 'terminal logical screen';
            await wait(() => (globalThis.playgroundScreen?.() || '').includes('aarch64'));
            console.log('PASS: ESCapade rendered guest response');

            if (process.env.ESC_QA_SHELL === '/bin/zsh') {
                phase = 'Zsh and plugin activation';
                await page.keyboard.type('if (( $+functions[_zsh_autosuggest_start] && $+functions[_zsh_highlight] )); then printf "\\nDREAM_ZSH_OK:%s\\n" "$ZSH_VERSION"; fi', {delay: 5});
                await page.keyboard.press('Enter');
                await wait(() => /(?:^|[\r\n])DREAM_ZSH_OK:[0-9.]+(?:[\r\n]|$)/.test(globalThis.playgroundTrace?.()?.session?.trace || ''));
                console.log('PASS: Zsh and both interactive plugins');
                if (process.env.ESC_QA_OUT) await page.screenshot({path: path.join(process.env.ESC_QA_OUT, 'dream-zsh.png')});
            }

            phase = 'direct shell deep link';
            await page.goto(new URL('playground.html?qa=1&mode=shell', base).href);
            await ready('shell', 120000);
            await wait(() => (globalThis.playgroundTrace?.()?.session?.trace || '').includes('\ue0b0'));
            assert.equal((await trace()).session.name, 'shell');
            assert.equal(distroRequests.length, 2, 'one full-image request per boot');
            assert.ok(distroRequests.every(r => r.range === null), 'no partial image requests');
            console.log('PASS: direct shell deep link and two full-image loads');

            phase = 'component switch';
            await selectDemo('components');
            await wait(() => {
                const s = globalThis.playgroundTrace?.()?.session;
                return s?.name === 'components' && s.outputBytes > 0;
            });
            phase = 'legacy component lab';
            await selectDemo('lab');
            await wait(() => (globalThis.playgroundScreen?.() || '').includes('CHARADE LAB'));
            if (process.env.ESC_QA_OUT) await page.screenshot({path: path.join(process.env.ESC_QA_OUT, 'lab.png')});
            assert.deepEqual(errors, []);
            if (process.env.ESC_QA_OUT) await page.screenshot({path: path.join(process.env.ESC_QA_OUT, 'playground.png')});
            console.log('PASS: non-isolated browser boot, interactive PTY input, ARM64 shell and demo switching');
            phase = 'mobile shell and software-keyboard input bridge';
            const mobile = await browser.newContext({
                viewport: {width:390,height:844}, deviceScaleFactor:3, isMobile:true, hasTouch:true
            });
            try {
                const p = await mobile.newPage();
                p.on('pageerror', e => errors.push(String(e)));
                await p.goto(new URL('playground.html?qa=1&mode=shell',base).href);
                await p.waitForFunction(() => {
                    const q=globalThis.playgroundTrace?.();
                    return q?.session?.name==='shell' && q.session.trace.includes('\ue0b0');
                },null,{timeout:120000});
                const initial=await p.evaluate(() => globalThis.playgroundTrace().grid);
                const rect=await p.locator('canvas').boundingBox();
                assert.ok(rect.width<=390 && rect.height>500, 'portrait shell fills stage');
                assert.ok(initial.cols<100 && initial.cols>=20, 'portrait shell reflows');
                await p.locator('#keyboard').tap();
                assert.equal(await p.evaluate(() => document.activeElement.id),'terminal-input');
                await p.keyboard.insertText("printf 'MOBILE_OK\\n'X");
                await p.keyboard.press('Backspace');
                await p.locator('[data-key="Enter"]').tap();
                await p.waitForFunction(() => /(?:^|[\r\n])MOBILE_OK(?:[\r\n]|$)/.test(globalThis.playgroundTrace().session.trace));
                assert.equal(await p.evaluate(() => document.activeElement.id),'terminal-input');
                // Emulate the reduced visual area when a phone keyboard appears.
                await p.setViewportSize({width:390,height:500});
                await p.waitForFunction(r => globalThis.playgroundTrace().grid.rows<r,initial.rows);
                const grid=await p.evaluate(() => globalThis.playgroundTrace().grid);
                await p.keyboard.insertText('stty size');
                await p.locator('[data-key="Enter"]').tap();
                await p.waitForFunction(g => globalThis.playgroundTrace().session.trace.split(/[\r\n]+/).includes(g.rows+' '+g.cols),grid);
                if(process.env.ESC_QA_OUT)await p.screenshot({path:path.join(process.env.ESC_QA_OUT,'dream-mobile-shell.png')});
                await p.locator('#keyboard').tap();
                await p.locator('[data-demo="offworld"]').tap();
                await p.waitForFunction(() => (globalThis.playgroundScreen?.()||'').includes('OPERATIONS / CASE INDEX'));
                assert.deepEqual(await p.evaluate(() => globalThis.playgroundTrace().grid),{cols:100,rows:40});
                await p.locator('[data-key="Tab"]').tap();
                await p.waitForFunction(() => (globalThis.playgroundScreen?.()||'').includes('REGISTRY / SUBJECT SEARCH'));
                if(process.env.ESC_QA_OUT)await p.screenshot({path:path.join(process.env.ESC_QA_OUT,'offworld-mobile.png')});
                console.log('PASS: portrait reflow, editable keyboard bridge, touch Enter, PTY resize, fixed-grid mobile workspace');
            } finally { await mobile.close(); }
            assert.deepEqual(errors,[]);
        } catch (e) {
            const diagnostic = {
                phase,
                trace: await trace().catch(String),
                screen: await screen().catch(String),
                errors,
                distroRequests,
                console: consoleMessages,
            };
            console.error('Playground failure diagnostics:', JSON.stringify(diagnostic, null, 2));
            if (process.env.ESC_QA_OUT) {
                await fs.mkdir(process.env.ESC_QA_OUT, {recursive: true});
                await fs.writeFile(path.join(process.env.ESC_QA_OUT, 'failure.json'), JSON.stringify(diagnostic, null, 2));
                await page.screenshot({path: path.join(process.env.ESC_QA_OUT, 'failure.png')}).catch(() => {});
            }
            throw e;
        }
    } finally { await browser.close(); }
})().catch(e => { console.error(e); process.exit(1); });
