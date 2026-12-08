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
  scrollHome(): void;
  scrollEnd(): void;
  clear(): void;
  reset(): void;
  render(): void;
  selectionClear(): void;
  valid(): boolean;
  mouseMode(): number;
  scrollLines(_0: number): void;
  resizeFramebuffer(_0: number, _1: number): void;
  resize(_0: number, _1: number): void;
  cols(): number;
  rows(): number;
  moveCursor(_0: number, _1: number): void;
  selectionBegin(_0: number, _1: number, _2: number): void;
  selectionExtend(_0: number, _1: number): void;
  sendMouse(_0: number, _1: number, _2: number, _3: boolean): void;
  scrollOffset(): number;
  scrollMax(): number;
  scrollTo(_0: number): void;
  setPaletteEntry(_0: number, _1: number): void;
  getPaletteEntry(_0: number): number;
  setColor(_0: number, _1: number): void;
  getColor(_0: number): number;
  writeHeap(_0: number, _1: number): void;
  cellWidth(): number;
  cellHeight(): number;
  setFontSize(_0: number, _1: number): void;
  setTime(_0: number): void;
  sendPaste(_0: EmbindString): void;
  uriAt(_0: number, _1: number): string;
  selectionText(): string;
  sendKey(_0: EmbindString): void;
  setCustomShader(_0: EmbindString): boolean;
  setEventCb(_0: any): void;
  scrollInfo(): any;
  setPalette(_0: any): void;
  getPalette(): any;
  loadFont(_0: any, _1: number): boolean;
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
