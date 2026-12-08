import type { ESCapade } from "./escapade.js";

/** Keep the terminal above the keyboard and browser chrome, without polling. */
export function bindViewport(): () => void {
    const v = window.visualViewport;
    const update = () => {
        // Ignore pinch zoom: the browser owns magnification.
        if (v && Math.abs(v.scale - 1) > 0.01) return;
        document.documentElement.style.setProperty("--viewport-height", Math.floor(v?.height ?? innerHeight) + "px");
    };
    update();
    window.addEventListener("resize", update);
    v?.addEventListener("resize", update);
    return () => {
        window.removeEventListener("resize", update);
        v?.removeEventListener("resize", update);
    };
}

const special: Record<string,string> = {
    Escape:"\x1b", Tab:"\t", Enter:"\r", Backspace:"\x7f",
    ArrowUp:"\x1b[A", ArrowDown:"\x1b[B", ArrowRight:"\x1b[C", ArrowLeft:"\x1b[D",
    Home:"\x1b[H", End:"\x1b[F", PageUp:"\x1b[5~", PageDown:"\x1b[6~",
    Delete:"\x1b[3~"
};

/** A real editable element, not canvas focus, invokes the software keyboard.
 * Input events own committed text; keydown owns control/navigation keys.
 * The one-character sentinel allows backspace even with an empty command.
 */
export function attachMobileInput(term: ESCapade, tapToType: () => boolean = () => true): void {
    const canvas = term.element;
    const field = document.querySelector<HTMLTextAreaElement>("#terminal-input")!;
    const toolbar = document.querySelector<HTMLElement>("#terminal-keys")!;
    const keyboard = document.querySelector<HTMLButtonElement>("#keyboard")!;
    const sentinel = "\u200b";
    let composing = false;
    let timer: ReturnType<typeof setTimeout> | undefined;
    let ctrl = false;
    const reset = () => {
        field.value = sentinel;
        field.setSelectionRange(1,1);
    };
    const send = (s: string) => {
        if (!s) return;
        if (ctrl) {
            ctrl = false;
            toolbar.querySelector("[data-control]")?.setAttribute("aria-pressed","false");
            if (/^[a-z]$/i.test(s)) s = String.fromCharCode(s.toLowerCase().charCodeAt(0)-96);
        }
        term.scrollEnd();
        term.sendKey(s);
    };
    const flush = () => {
        const value = field.value;
        const text = value.startsWith(sentinel) ? value.slice(1) : value;
        if (text) send(text.replace(/\r?\n/g,"\r"));
        reset();
    };
    const focus = () => {
        if (document.activeElement !== field) {
            reset();
            field.focus({preventScroll:true});
        }
    };
    const toggle = () => {
        if (document.activeElement === field) field.blur();
        else focus();
    };
    const onCanvasClick = () => {
        if (matchMedia("(pointer: coarse)").matches && tapToType()) focus();
    };
    const onKey = (e: KeyboardEvent) => {
        if (composing || e.isComposing || e.key === "Process") return;
        const seq = special[e.key];
        if (seq) { e.preventDefault(); send(seq); reset(); }
        else if (e.ctrlKey && !e.altKey && !e.metaKey && /^[a-z]$/i.test(e.key)) {
            e.preventDefault(); send(String.fromCharCode(e.key.toLowerCase().charCodeAt(0)-96)); reset();
        }
    };
    const before = (e: InputEvent) => {
        if (composing || e.isComposing) return;
        const seq = e.inputType === "deleteContentBackward" ? "\x7f" :
            e.inputType === "deleteContentForward" ? "\x1b[3~" :
            e.inputType === "insertLineBreak" || e.inputType === "insertParagraph" ? "\r" : "";
        if (seq && e.cancelable) { e.preventDefault(); send(seq); reset(); }
    };
    const onInput = (e: Event) => {
        const input = e as InputEvent;
        if (composing || input.isComposing) return;
        if (input.inputType === "deleteContentBackward" && !field.value) {
            send("\x7f"); reset(); return;
        }
        flush();
    };
    const begin = () => { composing = true; if (timer !== undefined) clearTimeout(timer); };
    const end = () => {
        // WebKit and Chromium differ on the order of the final input event.
        // Commit once after the composition event sequence, not on each edit.
        timer = setTimeout(() => { composing = false; flush(); }, 0);
    };
    const paste = (e: ClipboardEvent) => {
        if (composing) return;
        const text = e.clipboardData?.getData("text/plain");
        if (!text) return;
        e.preventDefault();
        term.sendPaste(text.replace(/[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]/g,""));
        reset();
    };
    const toolDown = (e: PointerEvent) => {
        if (document.activeElement === field && (e.target as Element).closest("button")) e.preventDefault();
    };
    const toolClick = (e: MouseEvent) => {
        const button = (e.target as Element).closest<HTMLButtonElement>("button");
        if (!button) return;
        if (button.hasAttribute("data-control")) {
            ctrl = !ctrl; button.setAttribute("aria-pressed",String(ctrl));
        } else if (button.dataset.key) send(special[button.dataset.key] ?? button.dataset.key);
    };
    reset();
    keyboard.addEventListener("click",toggle);
    canvas.addEventListener("click",onCanvasClick);
    field.addEventListener("keydown",onKey);
    field.addEventListener("beforeinput",before);
    field.addEventListener("input",onInput);
    field.addEventListener("compositionstart",begin);
    field.addEventListener("compositionend",end);
    field.addEventListener("paste",paste);
    toolbar.addEventListener("pointerdown",toolDown);
    toolbar.addEventListener("click",toolClick);
    term.onDestroy(() => {
        if (timer !== undefined) clearTimeout(timer);
        keyboard.removeEventListener("click",toggle);
        canvas.removeEventListener("click",onCanvasClick);
        field.removeEventListener("keydown",onKey);
        field.removeEventListener("beforeinput",before);
        field.removeEventListener("input",onInput);
        field.removeEventListener("compositionstart",begin);
        field.removeEventListener("compositionend",end);
        field.removeEventListener("paste",paste);
        toolbar.removeEventListener("pointerdown",toolDown);
        toolbar.removeEventListener("click",toolClick);
    });
}
