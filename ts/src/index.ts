/**
 * ESCapade browser demo entrypoint. Boots the WASM module, attaches input
 * wiring, prints a hello banner, and starts the render loop.
 */

import { ESCapade } from "./escapade.js";
import { attachInput } from "./input.js";
import { attachMobileInput, bindViewport } from "./mobile.js";

async function main(): Promise<void> {
    const canvas = document.getElementById("escapade") as HTMLCanvasElement | null;
    if (!canvas) throw new Error("missing #escapade canvas in document");

    const stopViewport = bindViewport();
    const escapade = await ESCapade.create({
        canvas,
        options: { cols: 80, rows: 24, fontSize: 14, colorBg: 0x262334ff, colorFg: 0xe7e0f0ff, colorCursor: 0xad8cffff },
    });

    escapade.onData(bytes => escapade.write(bytes));
    escapade.onDestroy(stopViewport);
    escapade.resizeFramebuffer();
    const metrics = escapade.fontMetrics();
    escapade.resize(Math.max(1,Math.floor(canvas.width/metrics.width)),Math.max(1,Math.floor(canvas.height/metrics.height)));
    escapade.observeResize();
    attachInput(escapade);
    attachMobileInput(escapade);

    escapade.write("\x1b[1;32mESCapade\x1b[0m WASM build ready.\r\n");
    escapade.write(`Version: ${escapade.version()}\r\n`);
    escapade.write(`Grid: ${escapade.handle.cols()}x${escapade.handle.rows()}\r\n`);
    escapade.write("Type to echo; tap Keyboard on touch devices.\r\n");

    escapade.start();

    // Expose for ad-hoc inspection from devtools.
    (globalThis as unknown as { escapade?: ESCapade }).escapade = escapade;
}

main().catch(err => {
    console.error("escapade boot failed:", err);
    document.body.innerHTML =
        `<pre style="color:#f55">escapade boot failed: ${String(err)}</pre>`;
});
