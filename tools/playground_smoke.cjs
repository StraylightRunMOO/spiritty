const { chromium } = require('../ts/node_modules/playwright');
const assert = require('node:assert/strict');
(async () => {
    const browser = await chromium.launch({headless: true, args: ['--no-sandbox', '--enable-unsafe-swiftshader', '--use-gl=angle', '--use-angle=swiftshader']});
    try {
        const page = await browser.newPage({viewport: {width: 1280, height: 900}});
        const errors = [];
        page.on('pageerror', e => errors.push(String(e)));
        const base = process.env.ESC_QA_URL || 'http://127.0.0.1:4173/';
        await page.goto(new URL('playground.html?qa=1', base).href);
        assert.equal(await page.evaluate(() => crossOriginIsolated), false, 'simulate GitHub Pages');
        await page.waitForFunction(() => document.querySelector('#status')?.textContent?.startsWith('Ready · lab') ||
            document.querySelector('#status')?.getAttribute('data-error') === 'true', undefined, {timeout: 120000}).catch(async e => {
                throw new Error(await page.locator('#status').textContent() + ': ' + e);
            });
        assert.match(await page.locator('#status').textContent(), /^Ready · lab/);
        await page.waitForFunction(() => /CHARADE|Charade|charade/.test(globalThis.playgroundScreen?.() || ''));
        await page.keyboard.press('Tab');
        await page.locator('[data-demo="shell"]').click();
        await page.waitForFunction(() => document.querySelector('#status')?.textContent?.startsWith('Ready · shell'));
        await page.keyboard.type('uname -m');
        await page.keyboard.press('Enter');
        await page.waitForFunction(() => (globalThis.playgroundScreen?.() || '').includes('aarch64'));
        await page.locator('[data-demo="components"]').click();
        await page.waitForFunction(() => document.querySelector('#status')?.textContent?.startsWith('Ready · components'));
        assert.deepEqual(errors, []);
        if (process.env.ESC_QA_OUT) await page.screenshot({path: process.env.ESC_QA_OUT + '/playground.png'});
        console.log('PASS: non-isolated browser boot, interactive PTY input, ARM64 shell and demo switching');
    } finally { await browser.close(); }
})().catch(e => { console.error(e); process.exit(1); });
