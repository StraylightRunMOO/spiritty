import { ESCapade } from "./escapade.js";
import { attachInput } from "./input.js";
import { attachMobileInput, bindViewport } from "./mobile.js";
import { loadPlaygroundDisk, type PlaygroundDisk } from "./distro.js";

// Narrow adapter to the pinned, separately shipped unkernel SDK. The ordinary
// ESCapade build stays independent of the optional Linux demo dependency.
interface PTY {
    output: ReadableStream<Uint8Array>;
    write(bytes: Uint8Array): Promise<void>;
    close(): void | Promise<void>;
    resize(cols: number, rows: number): void;
    readonly ended: Promise<unknown>;
}
interface VM {
    onOutput(callback: (bytes: Uint8Array) => void): unknown;
    mount(path: string, files: Record<string, Uint8Array>, options: {readOnly: boolean}): Promise<{unmount(): Promise<void>}>;
    exec(file: string, args: string[], options: {user: string}): Promise<{exitCode: number | null; stderr: string}>;
    spawn(file: string, args: string[], options: {cols: number; rows: number; env: Record<string, string>}): Promise<PTY>;
    stop(): void;
}
interface SDK {
    checkSupport(): Promise<{ok: boolean; problems: string[]}>;
    createKernel(options: {distro: PlaygroundDisk; worker: boolean; cpus: number; memoryMiB: number}): Promise<VM>;
}

const cols = 100, rows = 40; // fixed-size Charade applications
const demos = ["offworld", "lab", "components", "motion", "dashboard", "layout", "editor", "counter", "shell"] as const;
type Demo = typeof demos[number];
function initialDemo(): Demo {
    const mode = new URLSearchParams(location.search).get("mode");
    if (mode === "shell") return "shell";
    if (mode === "demo" || mode === null) return "offworld";
    return demos.find(d => d === mode) ?? "offworld";
}
function rememberDemo(name: Demo): void {
    const url = new URL(location.href);
    url.searchParams.set("mode", name === "offworld" ? "demo" : name);
    history.replaceState(null, "", url);
}
const binaries = demos.filter(d => d !== "shell").map(d => "charade_" + d);
const canvas = document.querySelector<HTMLCanvasElement>("#escapade")!;
const stage = document.querySelector<HTMLElement>("#stage")!;
const stopViewport = bindViewport();
const status = document.querySelector<HTMLElement>("#status")!;
const buttons = Array.from(document.querySelectorAll<HTMLButtonElement>("button[data-demo]"));
const asset = (path: string) => new URL(path, location.href).href;
const report = (message: string, error = false) => {
    status.textContent = message;
    status.dataset.error = String(error);
};
const enable = (yes: boolean) => { for (const b of buttons) b.disabled = !yes; };
let terminal: ESCapade | undefined;
let vm: VM | undefined;
interface Session {
    name: Demo;
    pty: PTY;
    reader: ReadableStreamDefaultReader<Uint8Array>;
    pump: Promise<void>;
    writes: Promise<void>;
    queued: number;
    decoder: TextDecoder;
    trace: string;
    inputBytes: number;
    sentBytes: number;
    outputBytes: number;
    ended: string | null;
    error: string | null;
}
let active: Session | undefined;
const qa = new URLSearchParams(location.search).get("qa") === "1";
let busy = false;
let disposed = false;
let shellPath = "/bin/sh";

async function getBytes(path: string): Promise<Uint8Array> {
    const res = await fetch(asset(path));
    if (!res.ok) throw new Error(path + ": HTTP " + res.status);
    return new Uint8Array(await res.arrayBuffer());
}

async function closeSession(): Promise<void> {
    const old = active;
    active = undefined; // Input and output from the previous generation are ignored.
    if (!old) return;
    try { await old.pty.close(); } finally {
        await old.reader.cancel().catch(() => {});
        await old.pump.catch(() => {});
    }
}

// Resize the renderer and guest together. Fixed-layout examples keep their
// logical size and can be panned; shells reflow to the available viewport.
function layout(name: Demo): {cols: number; rows: number} {
    if (!terminal) return {cols, rows};
    const m = terminal.fontMetrics(), dpr = window.devicePixelRatio || 1;
    const shell = name === "shell";
    canvas.classList.toggle("fill", shell);
    canvas.style.width = shell ? "100%" : (cols*m.width/dpr)+"px";
    canvas.style.height = shell ? "100%" : (rows*m.height/dpr)+"px";
    const w = Math.max(1, Math.round(canvas.clientWidth*dpr));
    const h = Math.max(1, Math.round(canvas.clientHeight*dpr));
    if (canvas.width !== w || canvas.height !== h) terminal.resizeFramebuffer();
    const c = shell ? Math.max(2,Math.min(300,Math.floor(w/m.width))) : cols;
    const rr = shell ? Math.max(2,Math.min(200,Math.floor(h/m.height))) : rows;
    if (terminal.handle.cols() !== c || terminal.handle.rows() !== rr) {
        terminal.resize(c,rr);
    }
    return {cols:c,rows:rr};
}
let lastGrid = {cols,rows};
function resizeSession(): void {
    if (!active || busy || disposed) return;
    const next = layout(active.name);
    if (next.cols !== lastGrid.cols || next.rows !== lastGrid.rows) {
        active.pty.resize(next.cols,next.rows);
        lastGrid = next;
        if (!active.error && !active.ended) report("Ready · " + active.name + " · " + next.cols + " × " + next.rows);
    }
}

async function launch(name: Demo): Promise<void> {
    if (busy || disposed || !vm || !terminal) return;
    busy = true;
    enable(false);
    try {
        await closeSession();
        terminal.reset();
        const grid = layout(name);
        lastGrid = grid;
        stage.scrollTo(0,0);
        const args = name === "shell" ? (shellPath === "/bin/zsh" ? ["-i", "-l"] : ["-i"]) :
            ["-c", '/usr/local/bin/charade_"$1"; if [ "$2" = /bin/zsh ]; then exec "$2" -i -l; else exec "$2" -i; fi', "charade", name, shellPath];
        const pty = await vm.spawn(name === "shell" ? shellPath : "/bin/sh", args, {
            ...grid, env: { TERM: "xterm-256color", COLORTERM: "truecolor", LANG: "C.UTF-8",
                ESC_DREAM_POWERLINE: "1", ENV: "/usr/local/share/escapade/dream-shrc" },
        });
        if (disposed) { await pty.close(); return; }
        const reader = pty.output.getReader();
        const session: Session = {
            name, pty, reader, pump: Promise.resolve(), writes: Promise.resolve(), queued: 0,
            decoder: new TextDecoder(), trace: "", inputBytes: 0, sentBytes: 0,
            outputBytes: 0, ended: null, error: null,
        };
        active = session;
        void pty.ended.then(result => {
            session.ended = JSON.stringify(result) ?? "ended";
            if (active === session && !disposed) report("Session ended · " + name);
        }, e => {
            session.error = String(e);
            if (active === session && !disposed) report("PTY ended: " + String(e), true);
        });
        session.pump = (async () => {
            try {
                while (active === session) {
                    const {value, done} = await reader.read();
                    if (done || active !== session) break;
                    session.outputBytes += value.byteLength;
                    if (qa) session.trace = (session.trace + session.decoder.decode(value, {stream: true})).slice(-32768);
                    terminal?.write(value);
                }
            } catch (e) {
                session.error = String(e);
                if (active === session && !disposed) report(String(e), true);
            } finally {
                reader.releaseLock();
            }
        })();
        for (const b of buttons) b.setAttribute("aria-pressed", String(b.dataset.demo === name));
        rememberDemo(name);
        report("Ready · " + name + " · " + grid.cols + " × " + grid.rows);
    } catch (e) {
        report("Unable to start demo: " + String(e), true);
    } finally {
        busy = false;
        if (!disposed) {
            enable(true);
            if (active) {
                resizeSession();
                if (!matchMedia("(pointer: coarse)").matches) canvas.focus({preventScroll: true});
            }
        }
    }
}

async function boot(): Promise<void> {
    terminal = await ESCapade.create({
        canvas,
        options: { cols, rows, fontSize: 14, colorBg: 0x262334ff, colorFg: 0xe7e0f0ff, colorCursor: 0xad8cffff },
    });
    layout(initialDemo());
    attachInput(terminal);
    attachMobileInput(terminal, () => active?.name === "shell");
    const observer = new ResizeObserver(resizeSession);
    observer.observe(stage);
    terminal.onDestroy(() => { observer.disconnect(); stopViewport(); });
    terminal.onData(bytes => {
        const s = active;
        if (!s || disposed || s.ended || s.error) return;
        if (s.queued + bytes.byteLength > 65536) {
            report("PTY input queue full; input rejected", true);
            return;
        }
        const copy = bytes.slice(); // Callback storage is borrowed.
        s.queued += copy.byteLength;
        s.inputBytes += copy.byteLength;
        s.writes = s.writes.then(async () => {
            if (active === s && !disposed && !s.ended) {
                await s.pty.write(copy);
                s.sentBytes += copy.byteLength;
            }
        }).catch(e => {
            s.error = String(e);
            if (active === s && !disposed) report("PTY write: " + String(e), true);
        }).finally(() => { s.queued -= copy.byteLength; });
    });
    // Opt-in readback for integration tests only; no kernel or writable host
    // handle is exposed. Selection follows the same path as normal copy.
    if (qa) {
        (globalThis as unknown as { playgroundScreen: () => string }).playgroundScreen = () => {
            const t = terminal;
            if (!t || disposed) return "";
            t.selectionBegin(0, 0, 1);
            t.selectionExtend(t.handle.rows() - 1, t.handle.cols() - 1);
            const text = t.selectionText();
            t.selectionClear();
            return text;
        };
        (globalThis as unknown as { playgroundTrace: () => unknown }).playgroundTrace = () => {
            const s = active;
            return {
                focus: document.activeElement === canvas,
                status: status.textContent,
                shellPath,
                grid: lastGrid,
                session: s ? {
                    name: s.name, trace: s.trace, inputBytes: s.inputBytes,
                    sentBytes: s.sentBytes, outputBytes: s.outputBytes,
                    queued: s.queued, ended: s.ended, error: s.error,
                } : null,
            };
        };
    }
    terminal.start();

    report("Checking Linux WebAssembly support…");
    const sdk = await import(/* @vite-ignore */ asset("./unkernel/web.mjs")) as SDK;
    const support = await sdk.checkSupport();
    if (!support.ok) {
        report("Linux unavailable: " + support.problems.join("; ") +
            ". Safari 27+ or another JSPI-capable browser required. The standalone WASM demo still works.", true);
        return;
    }
    report("Loading Alpine filesystem…");
    const distro = await loadPlaygroundDisk(asset("./distros/alpine.erofs"));
    if (disposed) return;
    report("Booting Alpine (one CPU, no network)…");
    vm = await sdk.createKernel({
        distro,
        worker: false, cpus: 1, memoryMiB: 128,
    });
    vm.onOutput(() => {}); // Drain the system console; UI uses a separate PTY.
    // A custom Dream image may already contain every demo. Do not fetch
    // or reinstall them unless at least one is missing.
    const probe = await vm.exec("/bin/sh", ["-c",
        [...binaries.map(name => "test -x /usr/local/bin/" + name),
            "test -r /usr/local/share/escapade/dream-shrc"].join(" && ")
    ], { user: "root" });
    if (probe.exitCode !== 0) {
        report("Installing Charade demos into the temporary overlay…");
        const files: Record<string, Uint8Array> = {};
        await Promise.all(binaries.map(async name => { files[name] = await getBytes("./guest/" + name); }));
        files["dream-shrc"] = await getBytes("./guest/dream-shrc");
        const mount = await vm.mount("/mnt/charade", files, { readOnly: true });
        try {
            const installed = await vm.exec("/bin/sh", ["-c",
                "set -eu; mkdir -p /usr/local/bin; for p in /mnt/charade/charade_*; do cp \"$p\" /usr/local/bin/; chmod 755 \"/usr/local/bin/${p##*/}\"; done; mkdir -p /usr/local/share/escapade; cp /mnt/charade/dream-shrc /usr/local/share/escapade/dream-shrc; chmod 644 /usr/local/share/escapade/dream-shrc"
            ], { user: "root" });
            if (installed.exitCode !== 0) throw new Error("Guest install failed: " + installed.stderr);
        } finally {
            await mount.unmount();
        }
    }
    const zsh = await vm.exec("/bin/sh", ["-c",
        "test -x /bin/zsh && grep -q '^user:.*:/bin/zsh$' /etc/passwd"
    ], { user: "root" });
    if (zsh.exitCode === 0) shellPath = "/bin/zsh";
    if (disposed) { vm.stop(); return; }
    await launch(initialDemo());
}

for (const b of buttons) b.addEventListener("click", () => {
    const name = b.dataset.demo as Demo;
    if (demos.includes(name)) void launch(name);
});
document.querySelector("#restart")!.addEventListener("click", () => location.reload());
window.addEventListener("pagehide", e => {
    if (e.persisted) return;
    disposed = true;
    void closeSession().catch(() => {});
    vm?.stop();
    terminal?.destroy();
});
boot().catch(e => {
    enable(false);
    report("Playground unavailable: " + String(e), true);
    console.error(e);
    vm?.stop();
});
