import { defineConfig } from "vite";

/**
 * ESCapade browser demo — Vite config.
 *
 * The WASM module (escapade.mjs + escapade.wasm) is dropped into
 * ./src/wasm by the CMake build (see bindings/CMakeLists.txt
 * RUNTIME_OUTPUT_DIRECTORY). escapade.ts imports the .mjs as a normal
 * module; the Embind glue resolves the .wasm via
 * `new URL("./escapade.wasm", import.meta.url)`.
 *
 * `assetsInclude` keeps Vite from trying to transform/inline the .wasm —
 * it's a passthrough asset that the .mjs fetches at module-init time.
 */
export default defineConfig({
    root: ".",
    base: "./",
    publicDir: "public",
    server: {
        port: 5173,
        strictPort: true,
        // SharedArrayBuffer (and a few other emscripten features) require
        // cross-origin isolation. Cheap to set; harmless if unused.
        headers: {
            "Cross-Origin-Opener-Policy":   "same-origin",
            "Cross-Origin-Embedder-Policy": "require-corp",
        },
    },
    // Vite preview inherits server.headers by default. Deliberately omit
    // COOP/COEP for the static-host acceptance test (GitHub Pages).
    // Keep dev-server isolation available for shared-memory experiments.
    preview: {
        headers: {},
    },
    build: {
        target: "es2022",
        outDir: "dist",
        emptyOutDir: true,
        sourcemap: true,
        rollupOptions: { input: { main: "index.html", playground: "playground.html" } },
    },
    assetsInclude: ["**/*.wasm"],
});
