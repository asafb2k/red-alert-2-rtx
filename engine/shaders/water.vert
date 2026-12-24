#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

#include "common.glsl"

layout(location = 0) in vec4 inPosU;

layout(set = 0, binding = 2, std430) readonly buffer InstanceBuffer {
    GpuInstance instances[];
};

layout(push_constant) uniform DrawPC {
    uint instanceIndex;
} pc;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out float outViewDist;

void main() {
    GpuInstance inst = instances[pc.instanceIndex];
    vec3 pos = (inst.model * vec4(inPosU.xyz, 1.0)).xyz;
    float t = ubo.cameraPosTime.w;
    // Gentle physical swell displacement
    float swell = sin(pos.x * 0.35 + t * 1.4) * cos(pos.z * 0.28 + t * 1.1) * 0.045 * ubo.waterParams.y;
    pos.y += swell;

    outWorldPos = pos;
    outViewDist = length(pos - ubo.cameraPosTime.xyz);
    gl_Position = ubo.viewProj * vec4(pos, 1.0);
}
