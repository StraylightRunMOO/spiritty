import { ESCapade } from "./escapade.js";
import { attachInput } from "./input.js";

// Narrow adapter to the pinned, separately shipped unkernel SDK. The ordinary
// ESCapade build stays independent of the optional Linux demo dependency.
interface PTY {
    output: ReadableStream<Uint8Array>;
    write(bytes: Uint8Array): Promise<void>;
    close(): void | Promise<void>;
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
    createKernel(options: {distro: string; worker: boolean; cpus: number; memoryMiB: number}): Promise<VM>;
}

const cols = 100, rows = 40;
const demos = ["lab", "components", "motion", "dashboard", "layout", "editor", "counter", "shell"] as const;
type Demo = typeof demos[number];
const binaries = demos.filter(d => d !== "shell").map(d => "charade_" + d);
const canvas = document.querySelector<HTMLCanvasElement>("#escapade")!;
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
let active: { pty: PTY; reader: ReadableStreamDefaultReader<Uint8Array>; pump: Promise<void>; writes: Promise<void>; queued: number } | undefined;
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

async function launch(name: Demo): Promise<void> {
    if (busy || disposed || !vm || !terminal) return;
    busy = true;
    enable(false);
    try {
        await closeSession();
        terminal.reset();
        terminal.resize(cols, rows);
        const args = name === "shell" ? ["-l"] :
            ["-c", '/usr/local/bin/charade_"$1"; exec "$2" -l', "charade", name, shellPath];
        const pty = await vm.spawn(name === "shell" ? shellPath : "/bin/sh", args, {
            cols, rows, env: { TERM: "xterm-256color", COLORTERM: "truecolor" },
        });
        if (disposed) { await pty.close(); return; }
        const reader = pty.output.getReader();
        const session = { pty, reader, pump: Promise.resolve(), writes: Promise.resolve(), queued: 0 };
        active = session;
        session.pump = (async () => {
            try {
                while (active === session) {
                    const {value, done} = await reader.read();
                    if (done || active !== session) break;
                    terminal?.write(value);
                }
            } catch (e) {
                if (active === session && !disposed) report(String(e), true);
            } finally {
                reader.releaseLock();
            }
        })();
        for (const b of buttons) b.setAttribute("aria-pressed", String(b.dataset.demo === name));
        report("Ready · " + name + " · " + cols + " × " + rows);
        canvas.focus();
    } catch (e) {
        report("Unable to start demo: " + String(e), true);
    } finally {
        busy = false;
        if (!disposed) enable(true);
    }
}

async function boot(): Promise<void> {
    terminal = await ESCapade.create({
        canvas,
        options: { cols, rows, fontSize: 14, colorBg: 0x262334ff, colorFg: 0xe7e0f0ff, colorCursor: 0xad8cffff },
    });
    const m = terminal.fontMetrics();
    const scale = window.devicePixelRatio || 1;
    canvas.style.width = (cols * m.width / scale) + "px";
    canvas.style.height = (rows * m.height / scale) + "px";
    terminal.resizeFramebuffer();
    terminal.resize(cols, rows);
    attachInput(terminal);
    terminal.onData(bytes => {
        const s = active;
        if (!s || disposed || s.queued + bytes.byteLength > 65536) return;
        const copy = bytes.slice(); // Callback storage is borrowed.
        s.queued += copy.byteLength;
        s.writes = s.writes.then(async () => {
            if (active === s && !disposed) await s.pty.write(copy);
        }).catch(e => {
            if (active === s && !disposed) report("PTY write: " + String(e), true);
        }).finally(() => { s.queued -= copy.byteLength; });
    });
    // Opt-in readback for integration tests only; no kernel or writable host
    // handle is exposed. Selection follows the same path as normal copy.
    if (new URLSearchParams(location.search).get("qa") === "1") {
        (globalThis as unknown as { playgroundScreen: () => string }).playgroundScreen = () => {
            const t = terminal;
            if (!t || disposed) return "";
            t.selectionBegin(0, 0, 1);
            t.selectionExtend(rows - 1, cols - 1);
            const text = t.selectionText();
            t.selectionClear();
            return text;
        };
    }
    terminal.start();

    report("Checking Linux WebAssembly support…");
    const sdk = await import(/* @vite-ignore */ asset("./unkernel/web.mjs")) as SDK;
    const support = await sdk.checkSupport();
    if (!support.ok) throw new Error(support.problems.join("; "));
    report("Booting Alpine (one CPU, no network)…");
    vm = await sdk.createKernel({
        distro: asset("./distros/alpine.erofs"),
        worker: false, cpus: 1, memoryMiB: 128,
    });
    vm.onOutput(() => {}); // Drain the system console; UI uses a separate PTY.
    // A custom Dream image may already contain every demo. Do not fetch
    // or reinstall them unless at least one is missing.
    const probe = await vm.exec("/bin/sh", ["-c",
        binaries.map(name => "test -x /usr/local/bin/" + name).join(" && ")
    ], { user: "root" });
    if (probe.exitCode !== 0) {
        report("Installing Charade demos into the temporary overlay…");
        const files: Record<string, Uint8Array> = {};
        await Promise.all(binaries.map(async name => { files[name] = await getBytes("./guest/" + name); }));
        const mount = await vm.mount("/mnt/charade", files, { readOnly: true });
        try {
            const installed = await vm.exec("/bin/sh", ["-c",
                "set -eu; mkdir -p /usr/local/bin; for p in /mnt/charade/charade_*; do cp \"$p\" /usr/local/bin/; chmod 755 \"/usr/local/bin/${p##*/}\"; done"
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
    await launch("lab");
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
