/**
 * input.ts — DOM event wiring.
 *
 * Translates keyboard / mouse / clipboard events on a host element into
 * calls on a ESCapade instance. The mapping intentionally mirrors xterm
 * conventions (CSI sequences for special keys, modifier-encoded SS3 for
 * function keys, etc.) so existing curses apps Just Work.
 */

import type { ESCapade, EscSelMode } from "./escapade.js";
import { ESC_SEL_NORMAL, ESC_SEL_WORD, ESC_SEL_LINE } from "./escapade.js";

/** Standard xterm CSI sequences for cursor + nav keys. */
const CSI_KEY_TABLE: Record<string, string> = {
    ArrowUp:    "\x1b[A",
    ArrowDown:  "\x1b[B",
    ArrowRight: "\x1b[C",
    ArrowLeft:  "\x1b[D",
    Home:       "\x1b[H",
    End:        "\x1b[F",
    PageUp:     "\x1b[5~",
    PageDown:   "\x1b[6~",
    Insert:     "\x1b[2~",
    Delete:     "\x1b[3~",
    F1:         "\x1bOP",
    F2:         "\x1bOQ",
    F3:         "\x1bOR",
    F4:         "\x1bOS",
    F5:         "\x1b[15~",
    F6:         "\x1b[17~",
    F7:         "\x1b[18~",
    F8:         "\x1b[19~",
    F9:         "\x1b[20~",
    F10:        "\x1b[21~",
    F11:        "\x1b[23~",
    F12:        "\x1b[24~",
};

function translateKey(ev: KeyboardEvent): string | null {
    // Modifier-only events have an empty key string we shouldn't echo.
    if (ev.key.length === 0) return null;

    // Ctrl + letter → standard 0x01..0x1A control codes.
    if (ev.ctrlKey && !ev.altKey && !ev.metaKey && ev.key.length === 1) {
        const ch = ev.key.toLowerCase().charCodeAt(0);
        if (ch >= 0x61 && ch <= 0x7A) {
            return String.fromCharCode(ch - 0x60);
        }
    }

    // Lookup table for navigation/function keys.
    const csi = CSI_KEY_TABLE[ev.key];
    if (csi) return csi;

    // Enter / Tab / Backspace / Escape — the C99 spellings xterm uses.
    if (ev.key === "Enter")     return "\r";
    if (ev.key === "Tab")       return "\t";
    if (ev.key === "Backspace") return "\x7f";
    if (ev.key === "Escape")    return "\x1b";

    // Printable: forward as-is (already a UTF-8-encodable string).
    if (ev.key.length === 1) return ev.key;

    return null;
}

export function attachInput(escapade: ESCapade): () => void {
    const canvas = escapade.element;

    // Make the canvas focusable so keydown lands here.
    if (!canvas.hasAttribute("tabindex")) canvas.tabIndex = 0;

    const onKeyDown = (ev: KeyboardEvent) => {
        if (ev.shiftKey && (ev.key === "PageUp" || ev.key === "PageDown")) {
            ev.preventDefault(); escapade.scrollLines((ev.key === "PageUp" ? 1 : -1) * escapade.handle.rows()); return;
        }
        const seq = translateKey(ev);
        if (seq === null) return;
        ev.preventDefault();
        escapade.scrollEnd();
        escapade.sendKey(seq);
    };

    /** Convert a (clientX, clientY) into terminal (row, col), clamped. */
    const hitTest = (ev: MouseEvent): { row: number; col: number } => {
        const rect = canvas.getBoundingClientRect();
        const x = ev.clientX - rect.left;
        const y = ev.clientY - rect.top;
        const col = Math.max(0, Math.min(escapade.handle.cols() - 1,
                                          Math.floor(x * (window.devicePixelRatio || 1) / escapade.fontMetrics().width)));
        const row = Math.max(0, Math.min(escapade.handle.rows() - 1,
                                          Math.floor(y * (window.devicePixelRatio || 1) / escapade.fontMetrics().height)));
        return { row, col };
    };

    let dragging = false;
    let reportingDrag = false;

    const onMouseDown = (ev: MouseEvent) => {
        canvas.focus();
        const { row, col } = hitTest(ev);
        if (escapade.mouseMode() & 15) {
            escapade.sendMouse(row, col, ev.button, true); reportingDrag = true; return;
        }
        if (ev.button === 0) {
            const mode: EscSelMode = ev.detail >= 3 ? ESC_SEL_LINE :
                                    ev.detail === 2 ? ESC_SEL_WORD :
                                                      ESC_SEL_NORMAL;
            escapade.selectionBegin(row, col, mode);
            dragging = true;
        }
    };

    const onMouseMove = (ev: MouseEvent) => {
        if ((escapade.mouseMode() & 12) && (reportingDrag || ev.target === canvas)) {
            const { row, col } = hitTest(ev); escapade.sendMouse(row, col, 3, false); return;
        }
        if (!dragging) return;
        const { row, col } = hitTest(ev);
        escapade.selectionExtend(row, col);
    };

    const onMouseUp = (ev: MouseEvent) => {
        const { row, col } = hitTest(ev);
        if (reportingDrag) { escapade.sendMouse(row, col, ev.button, false); reportingDrag = false; return; }
        if (ev.button === 0 && dragging) {
            dragging = false;
            const text = escapade.selectionText();
            if (text.length > 0 && navigator.clipboard) {
                void navigator.clipboard.writeText(text).catch(() => { /* permission denied */ });
            }
        }
    };

    const onPaste = async (ev: ClipboardEvent) => {
        const text = ev.clipboardData?.getData("text/plain") ?? "";
        if (text.length > 0) {
            ev.preventDefault();
            escapade.sendPaste(text.replace(/[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]/g, ""));
        }
    };

    const onContextMenu = (ev: MouseEvent) => {
        // Right-click pastes (xterm convention). Suppress the browser menu.
        ev.preventDefault();
        if (navigator.clipboard) {
            navigator.clipboard.readText().then(text => {
                if (text.length > 0) escapade.sendPaste(text.replace(/[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]/g, ""));
            }).catch(() => { /* clipboard read denied; ignore. */ });
        }
    };

    const onWheel = (ev: WheelEvent) => {
        ev.preventDefault();
        if (escapade.mouseMode() & 15) {
            const { row, col } = hitTest(ev); escapade.sendMouse(row, col, ev.deltaY < 0 ? 64 : 65, true);
        } else escapade.scrollLines(ev.deltaY < 0 ? 3 : -3);
    };
    canvas.addEventListener("wheel", onWheel, { passive: false });
    canvas.addEventListener("keydown",     onKeyDown);
    canvas.addEventListener("mousedown",   onMouseDown);
    window.addEventListener("mousemove",   onMouseMove);
    window.addEventListener("mouseup",     onMouseUp);
    canvas.addEventListener("paste",       onPaste);
    canvas.addEventListener("contextmenu", onContextMenu);

    const detach = () => {
        canvas.removeEventListener("wheel", onWheel);
        canvas.removeEventListener("keydown",     onKeyDown);
        canvas.removeEventListener("mousedown",   onMouseDown);
        window.removeEventListener("mousemove",   onMouseMove);
        window.removeEventListener("mouseup",     onMouseUp);
        canvas.removeEventListener("paste",       onPaste);
        canvas.removeEventListener("contextmenu", onContextMenu);
    };
    const unregister = escapade.onDestroy(detach);
    return () => { unregister(); detach(); };
}
