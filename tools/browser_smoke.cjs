/* Local browser acceptance checks; uses the generated WASM via Vite. */
const { chromium } = require('../ts/node_modules/playwright');
const fs = require('node:fs');
const assert = require('node:assert/strict');
(async () => {
    const browser = await chromium.launch({ headless: true, args: ['--no-sandbox', '--enable-unsafe-swiftshader', '--use-gl=angle', '--use-angle=swiftshader'] });
    try {
        const errors = [];
        const context = await browser.newContext({ viewport: { width: 1000, height: 700 }, permissions: ['clipboard-read', 'clipboard-write'] });
        const page = await context.newPage();
        page.on('pageerror', e => errors.push(String(e)));
        page.on('console', m => { if (m.type() === 'error') errors.push(m.text()); });
        await page.goto(process.env.ESC_QA_URL || 'http://127.0.0.1:5173');
        await page.waitForFunction(() => globalThis.escapade?.handle?.valid());
        assert.match(await page.title(), /ESCapade/);
        assert.equal(await page.evaluate(() => escapade.version()), '1.0.0-rc.1');
        await page.locator('canvas').click();
        await page.keyboard.type('hello');
        assert.equal(await page.evaluate(() => { escapade.selectionBegin(4, 0, 1); escapade.selectionExtend(4, 4); return escapade.selectionText(); }), 'hello');
        assert.equal(await page.evaluate(() => { escapade.clear(); escapade.write('e\u0301界'); escapade.selectionBegin(0, 0, 1); escapade.selectionExtend(0, 2); return escapade.selectionText(); }), 'e\u0301界');
        for (const file of ['ArabicFixture.ttf', 'CJKFixture.otf']) {
            const bytes = [...fs.readFileSync(`${__dirname}/../test/fonts/${file}`)];
            assert.equal(await page.evaluate(bytes => escapade.addFont(Uint8Array.from(bytes)), bytes), true);
        }
        await page.evaluate(() => { escapade.clear(); escapade.write('ESCapade 1.0.0-rc.1\r\n\x1b[1mBold\x1b[0m \x1b[3mItalic\x1b[0m \x1b[1;3mBoldItalic\x1b[0m\r\nCombining e\u0301 and wide 界\r\nShaping سلام\r\n\x1b[31mred \x1b[32mgreen \x1b[34mblue\x1b[0m'); escapade.stop(); escapade.handle.render(); });
        if (process.env.ESC_QA_OUT) await page.screenshot({ path: `${process.env.ESC_QA_OUT}/browser.png` });
        assert.equal(await page.evaluate(() => escapade.setCustomShader('void mainImage(out vec4 c,in vec2 p){c=texture(iChannel0,p/iResolution.xy);}')), true);
        await page.evaluate(() => { escapade.setCustomShader(''); escapade.setFontSize(16, 2); escapade.resize(35, 12); escapade.handle.render(); });
        if (process.env.ESC_QA_OUT) await page.screenshot({ path: `${process.env.ESC_QA_OUT}/browser-dpi.png` });
        await page.evaluate(() => { escapade.clear(); escapade.write('copy'); escapade.setFontSize(14, 1); escapade.handle.render(); });
        const bounds = await page.locator('canvas').boundingBox();
        const metrics = await page.evaluate(() => escapade.fontMetrics());
        await page.mouse.move(bounds.x + 2, bounds.y + 2);
        await page.mouse.down(); await page.mouse.move(bounds.x + metrics.width * 3 + 2, bounds.y + 2, { steps: 4 }); await page.mouse.up();
        assert.equal(await page.evaluate(() => escapade.selectionText()), 'copy');
        assert.equal(await page.evaluate(() => navigator.clipboard.readText()), 'copy');
        await page.evaluate(() => { escapade.destroy(); escapade.destroy(); });
        await page.locator('canvas').focus();
        await page.keyboard.type('after destruction');
        await page.waitForTimeout(50);
        assert.deepEqual(errors, []);
        await context.close();
        const mobile = await browser.newContext({ viewport: { width: 390, height: 844 }, deviceScaleFactor: 2 });
        const small = await mobile.newPage();
        await small.goto(process.env.ESC_QA_URL || 'http://127.0.0.1:5173');
        await small.waitForFunction(() => globalThis.escapade?.handle?.valid());
        assert.ok((await small.locator('canvas').boundingBox()).width <= 390);
        await small.evaluate(() => { escapade.stop(); escapade.handle.render(); });
        if (process.env.ESC_QA_OUT) await small.screenshot({ path: `${process.env.ESC_QA_OUT}/browser-mobile.png` });
        await mobile.close();
        console.log('PASS: WebGL boot, keyboard echo, Unicode selection, copied fallback fonts, styles, shader replacement, DPI, clipboard, mobile viewport, destruction; no app errors');
    } finally { await browser.close(); }
})().catch(e => { console.error(e); process.exit(1); });
