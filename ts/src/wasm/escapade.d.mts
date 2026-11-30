// TypeScript bindings for emscripten-generated code.  Automatically generated at compile time.
declare namespace RuntimeExports {
    let HEAPU8: Uint8Array;
    let HEAPU32: Uint32Array;
    let HEAPF32: Float32Array;
    let wasmMemory: any;
}
interface WasmModule {
}

type EmbindString = ArrayBuffer|Uint8Array|Uint8ClampedArray|Int8Array|string;
export interface ClassHandle {
  isAliasOf(other: ClassHandle): boolean;
  delete(): void;
  deleteLater(): this;
  isDeleted(): boolean;
  // @ts-ignore - If targeting lower than ESNext, this symbol might not exist.
  [Symbol.dispose](): void;
  clone(): this;
}
export interface EscTerminal extends ClassHandle {
  clear(): void;
  reset(): void;
  render(): void;
  selectionClear(): void;
  valid(): boolean;
  resizeFramebuffer(_0: number, _1: number): void;
  resize(_0: number, _1: number): void;
  cols(): number;
  rows(): number;
  moveCursor(_0: number, _1: number): void;
  selectionBegin(_0: number, _1: number, _2: number): void;
  selectionExtend(_0: number, _1: number): void;
  sendMouse(_0: number, _1: number, _2: number, _3: boolean): void;
  writeHeap(_0: number, _1: number): void;
  setFontSize(_0: number, _1: number): void;
  setTime(_0: number): void;
  selectionText(): string;
  sendKey(_0: EmbindString): void;
  setCustomShader(_0: EmbindString): boolean;
  setDataHandler(_0: any): void;
  addFont(_0: any, _1: number): boolean;
  fontMetrics(): any;
  write(_0: any): void;
  getCursor(): any;
}

export type EscOptions = {
  cols: number,
  rows: number,
  scrollbackLines: number,
  fontSize: number,
  colorFg: number,
  colorBg: number,
  colorCursor: number,
  colorSelection: number,
  gpuAcceleration: boolean,
  cursorBlink: boolean,
  cursorStyle: number
};

interface EmbindModule {
  EscTerminal: {};
  destroyTerminal(_0: EscTerminal | null): void;
  createTerminal(_0: EscOptions): EscTerminal | null;
  version(): string;
}

export type MainModule = WasmModule & typeof RuntimeExports & EmbindModule;
export default function MainModuleFactory (options?: unknown): Promise<MainModule>;
