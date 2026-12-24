#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_nonuniform_qualifier : require

#include "common.glsl"

layout(location = 0) in vec4 inPosU;
layout(location = 1) in vec4 inNormV;
layout(location = 2) in vec4 inTangent;

layout(set = 0, binding = 2, std430) readonly buffer InstanceBuffer {
    GpuInstance instances[];
};

layout(push_constant) uniform DrawPC {
    uint instanceIndex;
} pc;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outWorldNormal;
layout(location = 2) out vec4 outWorldTangent;
layout(location = 3) out vec2 outUV;
layout(location = 4) out vec4 outCurClip;
layout(location = 5) out vec4 outPrevClip;
layout(location = 6) flat out uint outInstanceIndex;

void main() {
    GpuInstance inst = instances[pc.instanceIndex];
    vec4 worldPos = inst.model * vec4(inPosU.xyz, 1.0);
    vec4 prevWorldPos = inst.prevModel * vec4(inPosU.xyz, 1.0);

    mat3 normMat = transpose(inverse(mat3(inst.model)));
    outWorldPos     = worldPos.xyz;
    outWorldNormal  = normalize(normMat * inNormV.xyz);
    outWorldTangent = vec4(normalize(mat3(inst.model) * inTangent.xyz), inTangent.w);
    outUV           = vec2(inPosU.w, inNormV.w);
    outCurClip      = ubo.viewProj * worldPos;
    outPrevClip     = ubo.prevViewProj * prevWorldPos;
    outInstanceIndex = pc.instanceIndex;

    gl_Position = outCurClip;
}
