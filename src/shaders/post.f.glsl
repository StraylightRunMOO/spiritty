// Default identity post-process. The Shadertoy-compat prefix is
// prepended to user-supplied custom shaders before compilation.

in  vec2 v_uv;
out vec4 out_color;

uniform sampler2D iChannel0;


// Scene samples use the configured working space. Encode linear RGB exactly
// once, after all post effects; coverage/alpha is never gamma transformed.
vec4 esc_display_color(vec4 color) {
#ifdef ESC_USE_LINEAR_BLENDING
    vec3 c = max(color.rgb, vec3(0.0));
    color.rgb = mix(12.92 * c, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055,
                    step(vec3(0.0031308), c));
#endif
    return color;
}

void main() {
    out_color = esc_display_color(texture(iChannel0, v_uv));
}
