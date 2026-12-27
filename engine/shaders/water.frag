#version 460
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

#include "common.glsl"

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in float inViewDist;

// xyz = animated world wave normal, w = linear distance from camera to water surface (0 means no water)
layout(location = 0) out vec4 outWaterNormalDepth;

void main() {
    vec3 wN = evalWaterNormalLOD(inWorldPos.xz, ubo.cameraPosTime.w, 0.44 * ubo.waterParams.y, inViewDist);
    outWaterNormalDepth = vec4(wN, inViewDist);
}
