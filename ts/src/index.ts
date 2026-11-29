/**
 * ESCapade browser demo entrypoint. Boots the WASM module, attaches input
 * wiring, prints a hello banner, and starts the render loop.
 */

import { ESCapade } from "./escapade.js";
import { attachInput } from "./input.js";

async function main(): Promise<void> {
    const canvas = document.getElementById("escapade") as HTMLCanvasElement | null;
    if (!canvas) throw new Error("missing #escapade canvas in document");

    // Size the backing store to a multiple of the cell metric so the
    // grid lands on integer pixels. Cell metric here is the GL backend
    // default (8x16); a follow-up commit will probe glyph metrics from
    // the chosen font and feed them in via EscOptions.
    const cellW = 8;
    const cellH = 16;
    const cols  = 80;
    const rows  = 24;
    const dpr   = window.devicePixelRatio || 1;

    canvas.width  = cols * cellW * dpr;
    canvas.height = rows * cellH * dpr;
    canvas.style.width  = `${cols * cellW}px`;
    canvas.style.height = `${rows * cellH}px`;

    const escapade = await ESCapade.create({
        canvas,
        options: { cols, rows, fontSize: 14 },
    });

    attachInput(escapade, { cellWidthCss: cellW, cellHeightCss: cellH });

    escapade.write("\x1b[1;32mESCapade\x1b[0m WASM build ready.\r\n");
    escapade.write(`Version: ${escapade.version()}\r\n`);
    escapade.write(`Grid: ${escapade.handle.cols()}x${escapade.handle.rows()}\r\n`);
    escapade.write("Type to see keystrokes echo, right-click pastes.\r\n");

    escapade.start();

    // Expose for ad-hoc inspection from devtools.
    (globalThis as unknown as { escapade?: ESCapade }).escapade = escapade;
}

main().catch(err => {
    console.error("escapade boot failed:", err);
    document.body.innerHTML =
        `<pre style="color:#f55">escapade boot failed: ${String(err)}</pre>`;
});
