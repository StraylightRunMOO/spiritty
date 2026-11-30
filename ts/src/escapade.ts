/**
 * ESCapade — TypeScript wrapper around the WASM core.
 *
 * Thin layer:
 *   - Loads the Embind module.
 *   - Owns the Module + an EscTerminal handle.
 *   - Pumps the render loop on requestAnimationFrame.
 *   - Provides ergonomic write() that accepts strings or Uint8Arrays.
 *
 * DOM concerns (keyboard, mouse, clipboard, ResizeObserver) live in
 * input.ts so this module stays portable to e.g. a worker thread.
 */

import type { MainModule as ESCapadeModule, EscOptions, EscTerminal } from "./wasm/escapade.mjs";
export interface EscCursor { row: number; col: number; }
export type EscSelMode = 0 | 1 | 2 | 3;
export interface ESCapadeInitArgs {
    canvas?: HTMLCanvasElement;
    locateFile?: (path: string, prefix: string) => string;
}

export type { EscOptions };
export type EscEvent = { kind: "data"; bytes: Uint8Array } |
    { kind: "clipboard"; text: string; targets: string } |
    { kind: "title"; text: string } | { kind: "resize"; cols: number; rows: number } |
    { kind: "cursor"; row: number; col: number; visible: boolean } |
    { kind: "scroll"; top: number } | { kind: "bell" | "selection" | "unknown" };

/** Runtime constants for selection modes (mirror of esc_sel_mode in escapade.h). */
export const ESC_SEL_NONE:   EscSelMode = 0;
export const ESC_SEL_NORMAL: EscSelMode = 1;
export const ESC_SEL_WORD:   EscSelMode = 2;
export const ESC_SEL_LINE:   EscSelMode = 3;

type ESCapadeFactory = (args?: ESCapadeInitArgs) => Promise<ESCapadeModule>;

/**
 * Statically import the Embind ES module. The CMake build drops it (and
 * the companion .wasm) into ./wasm/ so it lives inside the TS source
 * tree. Vite resolves it normally (transforms + sourcemap + bundling),
 * unlike files in /public which the dev middleware refuses to import.
 *
 * The Embind glue already does `new URL("./escapade.wasm", import.meta.url)`
 * to find the binary, so co-locating the two files is all we need.
 */
async function loadFactory(): Promise<ESCapadeFactory> {
    const mod = await import("./wasm/escapade.mjs");
    return mod.default as ESCapadeFactory;
}

const DEFAULT_OPTIONS: EscOptions = {
    cols:             80,
    rows:             24,
    scrollbackLines:  1000,
    fontSize:         14,
    colorFg:          0xE0E0E0FF,
    colorBg:          0x101010FF,
    colorCursor:      0xE0E0E0FF,
    colorSelection:   0x3060A0AA,
    gpuAcceleration:  true,
    cursorBlink:      true,
    cursorStyle:      0,
};

export interface ESCapadeArgs {
    canvas: HTMLCanvasElement;
    options?: Partial<EscOptions>;
    /** Forwarded to the Embind module loader. */
    locateFile?: ESCapadeInitArgs["locateFile"];
}

export class ESCapade {
    private readonly module: ESCapadeModule;
    private readonly term:   EscTerminal;
    private readonly canvas: HTMLCanvasElement;
    private readonly textEncoder = new TextEncoder();
    private rafHandle: number | null = null;
    private startTime: number;
    private destroyed = false;
    private observer: ResizeObserver | null = null;
    private readonly cleanups = new Set<() => void>();

    private constructor(module: ESCapadeModule, term: EscTerminal, canvas: HTMLCanvasElement) {
        this.module    = module;
        this.term      = term;
        this.canvas    = canvas;
        this.startTime = performance.now();
    }

    static async create(args: ESCapadeArgs): Promise<ESCapade> {
        if (!args.canvas.id) args.canvas.id = `escapade-${crypto.randomUUID()}`;
        const opts: EscOptions = { ...DEFAULT_OPTIONS, ...args.options };

        // Tell Emscripten to use this canvas for its WebGL2 context.
        // The flag name is set in stone by emscripten — `Module.canvas`.
        const initArgs: ESCapadeInitArgs = {
            canvas: args.canvas,
            ...(args.locateFile ? { locateFile: args.locateFile } : {}),
        };

        const factory = await loadFactory();
        const module  = await factory(initArgs);
        const term    = module.createTerminal(opts);
        if (!term || !term.valid()) {
            term?.delete();
            throw new Error("escapade: createTerminal returned an invalid handle");
        }
        const instance = new ESCapade(module, term, args.canvas);
        instance.setFontSize(opts.fontSize, window.devicePixelRatio || 1);
        return instance;
    }

    /** Underlying module — useful for direct heap access in hot paths. */
    get raw(): ESCapadeModule { return this.module; }

    /** Underlying terminal handle. */
    get handle(): EscTerminal { return this.term; }

    setFontSize(size: number, deviceScale = window.devicePixelRatio || 1): void {
        this.term.setFontSize(size, deviceScale);
        this.resizeFramebuffer();
    }
    addFont(bytes: Uint8Array, style: 0 | 1 | 2 | 3 = 0): boolean { return this.term.addFont(bytes, style); }
    fontMetrics(): { width: number; height: number; baseline: number } { return this.term.fontMetrics(); }
    onEvent(callback: (event: EscEvent) => void): void { this.term.setEventCb(callback); }
    mouseMode(): number { return this.term.mouseMode(); }
    sendPaste(text: string): void { this.term.sendPaste(text); }
    uriAt(row: number, col: number): string { return this.term.uriAt(row, col); }
    scrollOffset(): number { return this.term.scrollOffset(); }
    scrollMax(): number { return this.term.scrollMax(); }
    scrollTo(offset: number): void { this.term.scrollTo(offset); }
    scrollLines(delta: number): void { this.term.scrollLines(delta); }
    scrollHome(): void { this.term.scrollHome(); }
    scrollEnd(): void { this.term.scrollEnd(); }
    setPaletteEntry(index: number, rgba: number): void { this.term.setPaletteEntry(index, rgba); }
    getPaletteEntry(index: number): number { return this.term.getPaletteEntry(index); }
    setPalette(palette: number[]): void { this.term.setPalette(palette); }
    getPalette(): number[] { return this.term.getPalette(); }
    setColor(role: number, rgba: number): void { this.term.setColor(role, rgba); }
    getColor(role: number): number { return this.term.getColor(role); }
    cellWidth(): number { return this.term.cellWidth(); }
    cellHeight(): number { return this.term.cellHeight(); }
    loadFont(data?: Uint8Array | null, pixelHeight = 0): boolean {
        const result = this.term.loadFont(data, pixelHeight);
        if (result) this.resizeFramebuffer();
        return result;
    }
    onData(callback: (bytes: Uint8Array) => void): void { this.term.setDataHandler(callback); }
    /** Register host resources to release before the WASM handle is deleted. */
    onDestroy(cleanup: () => void): () => void {
        if (this.destroyed) cleanup();
        else this.cleanups.add(cleanup);
        return () => { this.cleanups.delete(cleanup); };
    }
    resizeFramebuffer(): void {
        const rect = this.canvas.getBoundingClientRect();
        const scale = window.devicePixelRatio || 1;
        this.canvas.width = Math.max(1, Math.round(rect.width * scale));
        this.canvas.height = Math.max(1, Math.round(rect.height * scale));
        this.term.resizeFramebuffer(this.canvas.width, this.canvas.height);
    }
    observeResize(): void {
        this.observer?.disconnect();
        this.observer = new ResizeObserver(() => {
            if (this.destroyed) return;
            this.resizeFramebuffer();
            const metrics = this.fontMetrics();
            this.resize(Math.max(1, Math.floor(this.canvas.width / metrics.width)), Math.max(1, Math.floor(this.canvas.height / metrics.height)));
        });
        this.observer.observe(this.canvas);
    }
    /** Encode + write. For perf-critical paths use writeBytes / writeHeap. */
    write(data: string | Uint8Array): void {
        if (typeof data === "string") {
            this.term.write(this.textEncoder.encode(data));
        } else {
            this.term.write(data);
        }
    }

    /**
     * Zero-copy write for callers that already hold WASM heap memory
     * (e.g. a fetch reader streaming into a heap-resident buffer).
     */
    writeHeap(offset: number, len: number): void {
        this.term.writeHeap(offset, len);
    }

    resize(cols: number, rows: number): void {
        this.term.resize(cols, rows);
    }

    clear(): void { this.term.clear(); }
    reset(): void { this.term.reset(); }

    cursor(): EscCursor { return this.term.getCursor(); }

    sendKey(utf8: string): void { this.term.sendKey(utf8); }
    sendMouse(row: number, col: number, button: number, pressed: boolean): void {
        this.term.sendMouse(row, col, button, pressed);
    }

    selectionBegin(row: number, col: number, mode: EscSelMode): void {
        this.term.selectionBegin(row, col, mode);
    }
    selectionExtend(row: number, col: number): void {
        this.term.selectionExtend(row, col);
    }
    selectionClear(): void { this.term.selectionClear(); }
    selectionText(): string { return this.term.selectionText(); }

    setCustomShader(glsl: string): boolean {
        return this.term.setCustomShader(glsl);
    }

    /** Begin pumping render frames. Idempotent. */
    start(): void {
        if (this.destroyed) throw new Error("ESCapade is destroyed");
        if (this.rafHandle !== null) return;
        const tick = () => {
            this.rafHandle = requestAnimationFrame(tick);
            this.term.setTime((performance.now() - this.startTime) * 1e-3);
            this.term.render();
        };
        this.rafHandle = requestAnimationFrame(tick);
    }

    stop(): void {
        if (this.rafHandle !== null) {
            cancelAnimationFrame(this.rafHandle);
            this.rafHandle = null;
        }
    }

    /** Tear down the terminal and renderer. The instance is unusable after. */
    destroy(): void {
        if (this.destroyed) return;
        this.destroyed = true;
        this.stop();
        this.observer?.disconnect();
        for (const cleanup of this.cleanups) cleanup();
        this.cleanups.clear();
        this.term.delete();
    }

    /** Implementation version baked into the WASM. */
    version(): string { return this.module.version(); }

    /** Reference to the canvas the terminal is rendering into. */
    get element(): HTMLCanvasElement { return this.canvas; }
}
