#version 460
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

#include "common.glsl"

layout(location = 0) in vec2 inUV;
layout(location = 1) in vec4 inColor;

layout(location = 0) out vec4 outVfx;

void main() {
    // inUV.x = 0..1 across beam width (0.5 = bright core), inUV.y = 0..1 along length or radial
    // For radial smoke/fire puffs, inColor.a < 0 signals radial soft puff; > 0 signals beam/arc core!
    if (inColor.a < 0.0) {
        vec2 d = inUV * 2.0 - 1.0;
        float r2 = dot(d, d);
        if (r2 > 1.0) discard;
        float falloff = pow(1.0 - r2, 2.2);
        float wisp = 0.72 + 0.28 * noise2D(inUV * 4.5 + vec2(ubo.cameraPosTime.w * 0.6));
        float alpha = clamp(-inColor.a * falloff * wisp, 0.0, 1.0);
        outVfx = vec4(inColor.rgb * alpha, alpha);
    } else {
        // Intense Tesla lightning bolt / Prism beam core + Fresnel glow halo
        float distFromCenter = abs(inUV.x - 0.5) * 2.0;
        float core = exp(-distFromCenter * distFromCenter * 18.0);
        float halo = exp(-distFromCenter * distFromCenter * 3.0) * 0.55;
        float endFade = smoothstep(0.0, 0.06, inUV.y) * smoothstep(1.0, 0.94, inUV.y);
        vec3 col = mix(inColor.rgb, vec3(1.0, 0.98, 1.0) * max(max(inColor.r, inColor.g), inColor.b), core * 0.85);
        float intensity = (core * 2.4 + halo) * endFade * inColor.a;
        outVfx = vec4(col * intensity, clamp(intensity, 0.0, 1.0));
    }
}
