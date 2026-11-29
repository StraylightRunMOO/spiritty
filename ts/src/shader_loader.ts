/**
 * shader_loader.ts — fetches a Shadertoy-style fragment shader and hands it
 * to the WASM core via setCustomShader. The shader source is the user's
 * `mainImage(out vec4 fragColor, in vec2 fragCoord)` body; the C side
 * prepends the shadertoy_prefix.glsl uniform header automatically.
 */

import type { ESCapade } from "./escapade.js";

export async function loadShader(escapade: ESCapade, url: string): Promise<boolean> {
    const res = await fetch(url, { cache: "no-cache" });
    if (!res.ok) {
        throw new Error(`shader_loader: GET ${url} failed (${res.status})`);
    }
    const glsl = await res.text();
    return escapade.setCustomShader(glsl);
}

/** Disable any custom post-process and return to the identity pass. */
export function clearShader(escapade: ESCapade): boolean {
    // The C ABI accepts NULL via passing an empty string — embind copies
    // the empty std::string and esc_terminal_set_custom_shader treats a
    // zero-length payload as "restore default".
    return escapade.setCustomShader("");
}
