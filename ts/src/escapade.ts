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
    fontFamily:       "monospace",
    colorFg:          0xE0E0E0FF,
    colorBg:          0x101010FF,
    colorCursor:      0xE0E0E0FF,
    colorSelection:   0x3060A0AA,
    gpuAcceleration:  true,
    cursorBlink:      true,
    cursorStyle:      0,
    customShaderPath: "",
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

    private constructor(module: ESCapadeModule, term: EscTerminal, canvas: HTMLCanvasElement) {
        this.module    = module;
        this.term      = term;
        this.canvas    = canvas;
        this.startTime = performance.now();
    }

    static async create(args: ESCapadeArgs): Promise<ESCapade> {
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
        return new ESCapade(module, term, args.canvas);
    }

    /** Underlying module — useful for direct heap access in hot paths. */
    get raw(): ESCapadeModule { return this.module; }

    /** Underlying terminal handle. */
    get handle(): EscTerminal { return this.term; }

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
        this.stop();
        this.term.delete();
    }

    /** Implementation version baked into the WASM. */
    version(): string { return this.module.version(); }

    /** Reference to the canvas the terminal is rendering into. */
    get element(): HTMLCanvasElement { return this.canvas; }
}
