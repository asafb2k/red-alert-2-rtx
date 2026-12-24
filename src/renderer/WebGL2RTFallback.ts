// ============================================================================
// Red Alert 2: RTX — WebGL2 Real-Time Ray Tracing Fallback Backend
// Genuine GPU BVH-accelerated GLSL ES 3.00 Ray Tracer using RGBA32F Data Textures
// for Terrain, BVH Nodes & 3D Entity Primitives. Delivers real Fresnel water
// reflections, ray-traced soft shadows, RTAO, RTGI, metallic specular, volumetric
// Prism/Tesla beams, ACES Filmic tonemapping, and the RTX OFF/ON split slider!
// ============================================================================

import type { RTSettings } from '../shared/types';
import {
  FLOATS_PER_BEAM,
  FLOATS_PER_LIGHT,
  FLOATS_PER_NODE,
  FLOATS_PER_PRIM,
  MAX_BVH_NODES,
  MAX_PRIMITIVES,
  type PackedScene,
} from './bvh';
import type { CameraBasis } from './camera';

const MAX_GL_LIGHTS = 24;
const MAX_GL_BEAMS = 16;

// Data texture widths (power-of-two for fast bit-shift indexing in GLSL)
const DATA_TEX_W = 256;
const BVH_TEX_H = Math.ceil((MAX_BVH_NODES * 2) / DATA_TEX_W); // 2 texels per node
const PRIM_TEX_H = Math.ceil((MAX_PRIMITIVES * 5) / DATA_TEX_W); // 5 texels per primitive

const VERT_SRC = `#version 300 es
precision highp float;
out vec2 vUv;
void main() {
  vec2 pos[3] = vec2[3](
    vec2(-1.0, -1.0),
    vec2( 3.0, -1.0),
    vec2(-1.0,  3.0)
  );
  vec2 p = pos[gl_VertexID];
  vUv = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
  gl_Position = vec4(p, 0.0, 1.0);
}
`;

const FRAG_SRC = `#version 300 es
precision highp float;
precision highp int;
precision highp sampler2D;

in vec2 vUv;
out vec4 fragColor;

uniform vec4 uCamPos;     // xyz, tanHalfFov
uniform vec4 uCamFwd;     // xyz, aspect
uniform vec4 uCamRight;   // xyz, time
uniform vec4 uCamUp;      // xyz, frameIndex
uniform vec4 uResolution; // width, height, invW, invH
uniform vec4 uMapInfo;    // mapW, mapH, tileSize, waterLevel
uniform vec4 uCounts;     // nodeCount, primCount, lightCount, beamCount
uniform vec4 uRtFlags0;   // rtxEnabled, splitEnabled, splitX, rtShadows
uniform vec4 uRtFlags1;   // rtReflections, rtGI, rtAO, volumetricBloom
uniform vec4 uRtFlags2;   // maxBounces, qualityLevel, 0, 0
uniform vec4 uSunDir;     // xyz, sunIntensity
uniform vec4 uSunColor;   // rgb, ambientIntensity

uniform sampler2D uTerrainTex;
uniform sampler2D uBvhTex;
uniform sampler2D uPrimTex;

uniform vec4 uLightPosRad[${MAX_GL_LIGHTS}];
uniform vec4 uLightColInt[${MAX_GL_LIGHTS}];
uniform vec4 uBeamAWidth[${MAX_GL_BEAMS}];
uniform vec4 uBeamBType[${MAX_GL_BEAMS}];
uniform vec4 uBeamColInt[${MAX_GL_BEAMS}];

const float PI = 3.14159265;
const float MAX_DIST = 260.0;

struct HitInfo {
  float t;
  int hit; // 0=miss, 1=terrain, 2=water, 3=prim
  vec3 pos;
  vec3 normal;
  vec3 albedo;
  float roughness;
  float metallic;
  vec3 emissive;
  float reflective;
  float fog;
};

float hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

vec2 hash22(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.xx + p3.yz) * p3.zy);
}

float vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 s = f * f * (3.0 - 2.0 * f);
  return mix(
    mix(hash12(i), hash12(i + vec2(1.0, 0.0)), s.x),
    mix(hash12(i + vec2(0.0, 1.0)), hash12(i + vec2(1.0, 1.0)), s.x),
    s.y
  );
}

float fbm(vec2 p) {
  float v = 0.0;
  float a = 0.5;
  for (int i = 0; i < 3; i++) {
    v += a * vnoise(p);
    p = p * 2.03 + vec2(17.1, 31.7);
    a *= 0.5;
  }
  return v;
}

vec3 safeInv3(vec3 v) {
  return vec3(
    abs(v.x) < 1e-6 ? 1e6 : 1.0 / v.x,
    abs(v.y) < 1e-6 ? 1e6 : 1.0 / v.y,
    abs(v.z) < 1e-6 ? 1e6 : 1.0 / v.z
  );
}

vec4 fetchBvh(int idx) {
  return texelFetch(uBvhTex, ivec2(idx & 255, idx >> 8), 0);
}

vec4 fetchPrim(int idx) {
  return texelFetch(uPrimTex, ivec2(idx & 255, idx >> 8), 0);
}

vec4 readTerrainCell(int ix, int iz) {
  int mw = int(uMapInfo.x);
  int mh = int(uMapInfo.y);
  return texelFetch(uTerrainTex, ivec2(clamp(ix, 0, mw - 1), clamp(iz, 0, mh - 1)), 0);
}

vec4 sampleTerrain(float wx, float wz) {
  float ts = uMapInfo.z;
  float fx = wx / ts - 0.5;
  float fz = wz / ts - 0.5;
  int x0 = int(floor(fx));
  int z0 = int(floor(fz));
  float tx = clamp(fx - float(x0), 0.0, 1.0);
  float tz = clamp(fz - float(z0), 0.0, 1.0);

  vec4 c00 = readTerrainCell(x0, z0);
  vec4 c10 = readTerrainCell(x0 + 1, z0);
  vec4 c01 = readTerrainCell(x0, z0 + 1);
  vec4 c11 = readTerrainCell(x0 + 1, z0 + 1);

  float h = mix(mix(c00.x, c10.x, tx), mix(c01.x, c11.x, tx), tz);
  float fog = mix(mix(c00.w, c10.w, tx), mix(c01.w, c11.w, tx), tz);
  vec4 nearC = readTerrainCell(int(floor(wx / ts)), int(floor(wz / ts)));
  return vec4(h, nearC.y, nearC.z, fog);
}

float sampleTerrainHeight(float wx, float wz) {
  float ts = uMapInfo.z;
  float fx = wx / ts - 0.5;
  float fz = wz / ts - 0.5;
  int x0 = int(floor(fx));
  int z0 = int(floor(fz));
  float tx = clamp(fx - float(x0), 0.0, 1.0);
  float tz = clamp(fz - float(z0), 0.0, 1.0);

  float h00 = readTerrainCell(x0, z0).x;
  float h10 = readTerrainCell(x0 + 1, z0).x;
  float h01 = readTerrainCell(x0, z0 + 1).x;
  float h11 = readTerrainCell(x0 + 1, z0 + 1).x;
  return mix(mix(h00, h10, tx), mix(h01, h11, tx), tz);
}

vec3 sampleTerrainNormal(float wx, float wz) {
  float e = 0.45;
  float hL = sampleTerrainHeight(wx - e, wz);
  float hR = sampleTerrainHeight(wx + e, wz);
  float hD = sampleTerrainHeight(wx, wz - e);
  float hU = sampleTerrainHeight(wx, wz + e);
  return normalize(vec3(hL - hR, 2.0 * e, hD - hU));
}

vec3 sampleWaterNormal(vec2 p, float t) {
  float w1 = sin(p.x * 1.45 + t * 2.1 + p.y * 0.45);
  float w2 = cos(p.y * 1.85 - t * 1.7 + p.x * 0.65);
  float w3 = sin((p.x - p.y) * 2.9 + t * 3.1) * 0.5;
  float w4 = cos((p.x + p.y) * 4.4 - t * 2.6) * 0.28;
  float n = vnoise(p * 2.6 + vec2(t * 0.55, -t * 0.42)) - 0.5;
  return normalize(vec3(-(w1 * 0.055 + w3 * 0.045 + w4 * 0.03 + n * 0.055), 1.0, -(w2 * 0.055 - w3 * 0.045 + w4 * 0.03 - n * 0.055)));
}

vec3 rotY(vec3 v, float a) {
  float c = cos(a), s = sin(a);
  return vec3(v.x * c + v.z * s, v.y, -v.x * s + v.z * c);
}
vec3 rotX(vec3 v, float a) {
  float c = cos(a), s = sin(a);
  return vec3(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
}
vec3 rotZ(vec3 v, float a) {
  float c = cos(a), s = sin(a);
  return vec3(v.x * c - v.y * s, v.x * s + v.y * c, v.z);
}

vec4 intersectBoxLocal(vec3 ro, vec3 rd, vec3 h, float tMax) {
  vec3 invD = safeInv3(rd);
  vec3 t0 = (-h - ro) * invD;
  vec3 t1 = ( h - ro) * invD;
  vec3 tminV = min(t0, t1);
  vec3 tmaxV = max(t0, t1);
  float tNear = max(max(tminV.x, tminV.y), tminV.z);
  float tFar  = min(min(tmaxV.x, tmaxV.y), tmaxV.z);
  if (tFar < max(tNear, 0.001) || tNear > tMax) return vec4(-1.0, 0.0, 1.0, 0.0);
  float t = tNear < 0.001 ? tFar : tNear;
  vec3 p = ro + rd * t;
  vec3 d = abs(p) - h;
  vec3 n = vec3(0.0, 1.0, 0.0);
  if (d.x > d.y && d.x > d.z) n = vec3(sign(p.x), 0.0, 0.0);
  else if (d.y > d.z) n = vec3(0.0, sign(p.y), 0.0);
  else n = vec3(0.0, 0.0, sign(p.z));
  return vec4(t, n);
}

vec4 intersectEllipsoidLocal(vec3 ro, vec3 rd, vec3 h, float tMax) {
  vec3 invH = 1.0 / max(h, vec3(0.02));
  vec3 o = ro * invH;
  vec3 d = rd * invH;
  float a = dot(d, d);
  float b = dot(o, d);
  float c = dot(o, o) - 1.0;
  float disc = b * b - a * c;
  if (disc < 0.0) return vec4(-1.0, 0.0, 1.0, 0.0);
  float sq = sqrt(disc);
  float t = (-b - sq) / a;
  if (t < 0.001) t = (-b + sq) / a;
  if (t < 0.001 || t > tMax) return vec4(-1.0, 0.0, 1.0, 0.0);
  vec3 p = ro + rd * t;
  return vec4(t, normalize(p * invH * invH));
}

vec4 intersectCylinderLocal(vec3 ro, vec3 rd, vec3 h, float tMax) {
  float rx = max(h.x, 0.02), rz = max(h.z, 0.02);
  float ox = ro.x / rx, oz = ro.z / rz;
  float dx = rd.x / rx, dz = rd.z / rz;
  float bestT = tMax;
  vec3 bestN = vec3(0.0, 1.0, 0.0);
  bool hit = false;

  float a = dx * dx + dz * dz;
  if (a > 1e-6) {
    float b = ox * dx + oz * dz;
    float c = ox * ox + oz * oz - 1.0;
    float disc = b * b - a * c;
    if (disc >= 0.0) {
      float sq = sqrt(disc);
      float t = (-b - sq) / a;
      if (t < 0.001) t = (-b + sq) / a;
      if (t > 0.001 && t < bestT) {
        float py = ro.y + rd.y * t;
        if (abs(py) <= h.y) {
          bestT = t;
          bestN = normalize(vec3((ro.x + rd.x * t) / (rx * rx), 0.0, (ro.z + rd.z * t) / (rz * rz)));
          hit = true;
        }
      }
    }
  }
  if (abs(rd.y) > 1e-5) {
    float tTop = (h.y - ro.y) / rd.y;
    if (tTop > 0.001 && tTop < bestT) {
      float px = (ro.x + rd.x * tTop) / rx, pz = (ro.z + rd.z * tTop) / rz;
      if (px * px + pz * pz <= 1.0) { bestT = tTop; bestN = vec3(0.0, 1.0, 0.0); hit = true; }
    }
    float tBot = (-h.y - ro.y) / rd.y;
    if (tBot > 0.001 && tBot < bestT) {
      float px = (ro.x + rd.x * tBot) / rx, pz = (ro.z + rd.z * tBot) / rz;
      if (px * px + pz * pz <= 1.0) { bestT = tBot; bestN = vec3(0.0, -1.0, 0.0); hit = true; }
    }
  }
  return hit ? vec4(bestT, bestN) : vec4(-1.0, 0.0, 1.0, 0.0);
}

vec4 intersectPrismLocal(vec3 ro, vec3 rd, vec3 h, float tMax) {
  vec3 invH = 1.0 / max(h, vec3(0.02));
  vec3 o = ro * invH;
  vec3 d = rd * invH;
  float tNear = 0.001;
  float tFar = tMax;
  vec3 bestN = vec3(0.0, 1.0, 0.0);
  vec3 norms[4] = vec3[4](
    vec3( 1.0,  1.0,  1.0),
    vec3(-1.0,  1.0,  1.0),
    vec3( 1.0,  1.0, -1.0),
    vec3(-1.0,  1.0, -1.0)
  );
  for (int i = 0; i < 4; i++) {
    vec3 n = norms[i];
    float nd = dot(n, d);
    float no = dot(n, o);
    if (abs(nd) < 1e-6) {
      if (abs(no) > 1.0) return vec4(-1.0, 0.0, 1.0, 0.0);
    } else {
      float t1 = (-1.0 - no) / nd;
      float t2 = ( 1.0 - no) / nd;
      float tLo = min(t1, t2);
      float tHi = max(t1, t2);
      if (tLo > tNear) {
        tNear = tLo;
        bestN = t1 < t2 ? -n : n;
      }
      tFar = min(tFar, tHi);
      if (tNear > tFar) return vec4(-1.0, 0.0, 1.0, 0.0);
    }
  }
  if (tNear >= tMax) return vec4(-1.0, 0.0, 1.0, 0.0);
  return vec4(tNear, normalize(bestN * invH));
}

vec4 intersectConeLocal(vec3 ro, vec3 rd, vec3 h, float tMax) {
  float rx = max(h.x, 0.02), rz = max(h.z, 0.02);
  float H = max(2.0 * h.y, 0.04);
  float ox = ro.x / rx, oz = ro.z / rz;
  float dx = rd.x / rx, dz = rd.z / rz;
  float oy = (h.y - ro.y) / H;
  float dy = -rd.y / H;
  float bestT = tMax;
  vec3 bestN = vec3(0.0, 1.0, 0.0);
  bool hit = false;

  float a = dx * dx + dz * dz - dy * dy;
  float b = ox * dx + oz * dz - oy * dy;
  float c = ox * ox + oz * oz - oy * oy;
  float disc = b * b - a * c;
  if (disc >= 0.0 && abs(a) > 1e-6) {
    float sq = sqrt(disc);
    for (int s = 0; s < 2; s++) {
      float t = (s == 0 ? (-b - sq) : (-b + sq)) / a;
      if (t > 0.001 && t < bestT) {
        float py = ro.y + rd.y * t;
        if (py >= -h.y && py <= h.y) {
          float px = ro.x + rd.x * t, pz = ro.z + rd.z * t;
          float rad = max(0.001, length(vec2(px / rx, pz / rz)));
          bestT = t;
          bestN = normalize(vec3(px / (rx * rx), rad / H, pz / (rz * rz)));
          hit = true;
        }
      }
    }
  }
  if (abs(rd.y) > 1e-5) {
    float tBot = (-h.y - ro.y) / rd.y;
    if (tBot > 0.001 && tBot < bestT) {
      float px = (ro.x + rd.x * tBot) / rx, pz = (ro.z + rd.z * tBot) / rz;
      if (px * px + pz * pz <= 1.0) { bestT = tBot; bestN = vec3(0.0, -1.0, 0.0); hit = true; }
    }
  }
  return hit ? vec4(bestT, bestN) : vec4(-1.0, 0.0, 1.0, 0.0);
}

vec4 intersectPrimIdx(vec3 ro, vec3 rd, int pIdx, float tMax) {
  int base = pIdx * 5;
  vec4 p0 = fetchPrim(base);
  vec4 p1 = fetchPrim(base + 1);
  vec4 p4 = fetchPrim(base + 4);

  vec3 center = p0.xyz;
  int shape = int(p0.w + 0.5);
  vec3 h = p1.xyz;
  float yaw = p1.w;
  float rx = p4.x;
  float rz = p4.y;

  vec3 lo = rotY(ro - center, -yaw);
  vec3 ld = rotY(rd, -yaw);
  if (abs(rx) > 0.001) { lo = rotX(lo, -rx); ld = rotX(ld, -rx); }
  if (abs(rz) > 0.001) { lo = rotZ(lo, -rz); ld = rotZ(ld, -rz); }

  vec4 res;
  if (shape == 0) res = intersectBoxLocal(lo, ld, h, tMax);
  else if (shape == 1) res = intersectEllipsoidLocal(lo, ld, h, tMax);
  else if (shape == 2) res = intersectCylinderLocal(lo, ld, h, tMax);
  else if (shape == 3) res = intersectPrismLocal(lo, ld, h, tMax);
  else res = intersectConeLocal(lo, ld, h, tMax);

  if (res.x > 0.0) {
    vec3 wn = res.yzw;
    if (abs(rz) > 0.001) wn = rotZ(wn, rz);
    if (abs(rx) > 0.001) wn = rotX(wn, rx);
    wn = normalize(rotY(wn, yaw));
    return vec4(res.x, wn);
  }
  return res;
}

float rayAABB(vec3 ro, vec3 invD, vec3 bmin, vec3 bmax, float tMax) {
  vec3 t0 = (bmin - ro) * invD;
  vec3 t1 = (bmax - ro) * invD;
  vec3 tminV = min(t0, t1);
  vec3 tmaxV = max(t0, t1);
  float tNear = max(max(tminV.x, tminV.y), tminV.z);
  float tFar  = min(min(tmaxV.x, tmaxV.y), tmaxV.z);
  return (tFar >= max(tNear, 0.0) && tNear < tMax) ? max(tNear, 0.0) : 1e9;
}

HitInfo traceBVH(vec3 ro, vec3 rd, float tMaxInit) {
  HitInfo hit;
  hit.t = tMaxInit;
  hit.hit = 0;
  hit.fog = 2.0;

  int nodeCount = int(uCounts.x);
  if (nodeCount <= 0) return hit;

  vec3 invD = safeInv3(rd);
  vec4 rMin = fetchBvh(0);
  vec4 rMax = fetchBvh(1);
  if (rayAABB(ro, invD, rMin.xyz, rMax.xyz, hit.t) >= hit.t) return hit;

  int stack[24];
  int sp = 0;
  stack[0] = 0;
  int hitPrim = -1;

  for (int iter = 0; iter < 112; iter++) {
    if (sp < 0) break;
    int idx = stack[sp--];
    vec4 nMin = fetchBvh(idx * 2);
    vec4 nMax = fetchBvh(idx * 2 + 1);
    int count = int(nMax.w + 0.5);

    if (count > 0) {
      int first = int(nMin.w + 0.5);
      for (int i = 0; i < 6; i++) {
        if (i >= count) break;
        int pIdx = first + i;
        vec4 res = intersectPrimIdx(ro, rd, pIdx, hit.t);
        if (res.x > 0.0 && res.x < hit.t) {
          hit.t = res.x;
          hit.normal = res.yzw;
          hit.hit = 3;
          hitPrim = pIdx;
        }
      }
    } else {
      int leftIdx = int(nMin.w + 0.5);
      int rightIdx = leftIdx + 1;
      vec4 lMin = fetchBvh(leftIdx * 2);
      vec4 lMax = fetchBvh(leftIdx * 2 + 1);
      vec4 rMinC = fetchBvh(rightIdx * 2);
      vec4 rMaxC = fetchBvh(rightIdx * 2 + 1);
      float dL = rayAABB(ro, invD, lMin.xyz, lMax.xyz, hit.t);
      float dR = rayAABB(ro, invD, rMinC.xyz, rMaxC.xyz, hit.t);

      if (dL < hit.t && dR < hit.t) {
        if (dL < dR) {
          if (sp < 22) stack[++sp] = rightIdx;
          if (sp < 22) stack[++sp] = leftIdx;
        } else {
          if (sp < 22) stack[++sp] = leftIdx;
          if (sp < 22) stack[++sp] = rightIdx;
        }
      } else if (dL < hit.t) {
        if (sp < 22) stack[++sp] = leftIdx;
      } else if (dR < hit.t) {
        if (sp < 22) stack[++sp] = rightIdx;
      }
    }
  }

  if (hit.hit == 3 && hitPrim >= 0) {
    int base = hitPrim * 5;
    vec4 p2 = fetchPrim(base + 2);
    vec4 p3 = fetchPrim(base + 3);
    vec4 p4 = fetchPrim(base + 4);
    hit.pos = ro + rd * hit.t;
    float micro = (vnoise(hit.pos.xz * 6.0 + hit.pos.yy * 4.0) - 0.5) * 0.05;
    hit.albedo = clamp(p2.xyz + vec3(micro), 0.02, 1.0);
    hit.roughness = p2.w;
    hit.emissive = p3.xyz;
    hit.metallic = p3.w;
    hit.reflective = p4.w;
    hit.fog = sampleTerrain(hit.pos.x, hit.pos.z).w;
  }
  return hit;
}

bool traceShadowBVH(vec3 ro, vec3 rd, float maxDist) {
  int nodeCount = int(uCounts.x);
  if (nodeCount <= 0) return false;

  vec3 invD = safeInv3(rd);
  vec4 rMin = fetchBvh(0);
  vec4 rMax = fetchBvh(1);
  if (rayAABB(ro, invD, rMin.xyz, rMax.xyz, maxDist) >= maxDist) return false;

  int stack[20];
  int sp = 0;
  stack[0] = 0;

  for (int iter = 0; iter < 72; iter++) {
    if (sp < 0) break;
    int idx = stack[sp--];
    vec4 nMin = fetchBvh(idx * 2);
    vec4 nMax = fetchBvh(idx * 2 + 1);
    int count = int(nMax.w + 0.5);

    if (count > 0) {
      int first = int(nMin.w + 0.5);
      for (int i = 0; i < 6; i++) {
        if (i >= count) break;
        int pIdx = first + i;
        vec4 p3 = fetchPrim(pIdx * 5 + 3);
        if (p3.x + p3.y + p3.z > 4.5) continue;
        vec4 res = intersectPrimIdx(ro, rd, pIdx, maxDist);
        if (res.x > 0.002 && res.x < maxDist) return true;
      }
    } else {
      int leftIdx = int(nMin.w + 0.5);
      int rightIdx = leftIdx + 1;
      vec4 lMin = fetchBvh(leftIdx * 2);
      vec4 lMax = fetchBvh(leftIdx * 2 + 1);
      vec4 rMinC = fetchBvh(rightIdx * 2);
      vec4 rMaxC = fetchBvh(rightIdx * 2 + 1);
      if (rayAABB(ro, invD, lMin.xyz, lMax.xyz, maxDist) < maxDist && sp < 18) stack[++sp] = leftIdx;
      if (rayAABB(ro, invD, rMinC.xyz, rMaxC.xyz, maxDist) < maxDist && sp < 18) stack[++sp] = rightIdx;
    }
  }
  return false;
}

HitInfo traceTerrainAndWater(vec3 ro, vec3 rd, float tMax, float waterTime, bool rtxOn) {
  HitInfo hit;
  hit.t = tMax;
  hit.hit = 0;
  hit.fog = 2.0;

  float worldW = uMapInfo.x * uMapInfo.z;
  float worldH = uMapInfo.y * uMapInfo.z;
  float waterY = uMapInfo.w;

  vec3 invD = safeInv3(rd);
  vec3 t0 = (vec3(0.0, -4.0, 0.0) - ro) * invD;
  vec3 t1 = (vec3(worldW, 14.0, worldH) - ro) * invD;
  float tStart = max(0.01, max(max(min(t0.x, t1.x), min(t0.y, t1.y)), min(t0.z, t1.z)));
  float tEnd   = min(tMax, min(min(max(t0.x, t1.x), max(t0.y, t1.y)), max(t0.z, t1.z)));
  if (tStart >= tEnd) return hit;

  float waterT = tEnd + 1.0;
  if (rd.y < -1e-4 && ro.y > waterY) {
    float wt = (waterY - ro.y) / rd.y;
    if (wt > tStart && wt < tEnd) {
      vec3 wp = ro + rd * wt;
      if (wp.x >= 0.0 && wp.x <= worldW && wp.z >= 0.0 && wp.z <= worldH) {
        if (sampleTerrainHeight(wp.x, wp.z) < waterY + 0.04) waterT = wt;
      }
    }
  }

  float t = tStart;
  float prevT = t;
  float marchEnd = min(tEnd, waterT);
  for (int i = 0; i < 64; i++) {
    if (t > marchEnd) break;
    vec3 p = ro + rd * t;
    float diff = p.y - sampleTerrainHeight(p.x, p.z);
    if (diff <= 0.0) {
      float lo = prevT, hi = t;
      for (int j = 0; j < 4; j++) {
        float mid = 0.5 * (lo + hi);
        vec3 mp = ro + rd * mid;
        if (mp.y - sampleTerrainHeight(mp.x, mp.z) > 0.0) lo = mid; else hi = mid;
      }
      hit.t = 0.5 * (lo + hi);
      hit.hit = 1;
      hit.pos = ro + rd * hit.t;
      break;
    }
    prevT = t;
    t += clamp(diff * 0.65, 0.38, 2.5);
  }

  if (waterT < hit.t && waterT < tEnd) {
    hit.t = waterT;
    hit.hit = 2;
    hit.pos = ro + rd * waterT;
    vec4 ts = sampleTerrain(hit.pos.x, hit.pos.z);
    float depth = max(0.0, waterY - ts.x);
    hit.normal = rtxOn ? sampleWaterNormal(hit.pos.xz, waterTime) : vec3(0.0, 1.0, 0.0);
    vec3 shallow = vec3(0.08, 0.36, 0.42);
    vec3 deep = vec3(0.02, 0.11, 0.22);
    float foam = smoothstep(0.32, 0.0, depth) * (0.65 + 0.35 * sin(waterTime * 3.0 + hit.pos.x * 2.0 + hit.pos.z * 2.0));
    hit.albedo = mix(mix(shallow, deep, clamp(depth * 0.85, 0.0, 1.0)), vec3(0.78, 0.88, 0.92), foam * 0.55);
    hit.roughness = rtxOn ? 0.06 : 0.35;
    hit.metallic = 0.05;
    hit.reflective = rtxOn ? 1.0 : 0.0;
    hit.emissive = vec3(0.0);
    hit.fog = ts.w;
    return hit;
  }

  if (hit.hit == 1) {
    vec4 ts = sampleTerrain(hit.pos.x, hit.pos.z);
    int biome = int(ts.y + 0.5);
    float oreVal = ts.z;
    hit.fog = ts.w;
    hit.normal = sampleTerrainNormal(hit.pos.x, hit.pos.z);
    float n1 = fbm(hit.pos.xz * 0.32);
    float n2 = vnoise(hit.pos.xz * 2.5);
    hit.emissive = vec3(0.0);
    hit.metallic = 0.04;
    hit.reflective = 0.0;

    if (biome == 0) {
      hit.albedo = mix(vec3(0.15, 0.25, 0.11), vec3(0.23, 0.34, 0.14), n1) * (0.94 + 0.12 * n2);
      hit.roughness = 0.88;
    } else if (biome == 1) {
      float gx = abs(fract(hit.pos.x * 0.5) - 0.5);
      float gz = abs(fract(hit.pos.z * 0.5) - 0.5);
      float seam = smoothstep(0.47, 0.495, max(gx, gz));
      hit.albedo = mix(vec3(0.38, 0.40, 0.42), vec3(0.22, 0.23, 0.25), seam) * (0.95 + 0.10 * n2);
      hit.roughness = 0.54;
      hit.metallic = 0.14;
    } else if (biome == 2) {
      float dash = step(0.42, fract((hit.pos.x + hit.pos.z) * 0.35));
      float centerLine = smoothstep(0.14, 0.05, abs(fract(hit.pos.x * 0.25) - 0.5)) * dash * 0.35;
      hit.albedo = mix(vec3(0.15, 0.16, 0.18) * (0.92 + 0.14 * n2), vec3(0.76, 0.68, 0.28), centerLine);
      hit.roughness = rtxOn ? mix(0.16, 0.48, n1) : 0.72;
      hit.metallic = 0.08;
      hit.reflective = rtxOn ? smoothstep(0.50, 0.28, n1) * 0.62 : 0.0;
    } else if (biome == 3) {
      hit.albedo = mix(vec3(0.54, 0.46, 0.32), vec3(0.63, 0.54, 0.38), n1) * (0.94 + 0.10 * n2);
      hit.roughness = 0.84;
    } else if (biome == 5) {
      float strata = sin(hit.pos.y * 5.2 + n1 * 4.0) * 0.5 + 0.5;
      hit.albedo = mix(vec3(0.26, 0.25, 0.24), vec3(0.42, 0.39, 0.36), strata);
      hit.roughness = 0.86;
    } else if (biome == 6) {
      hit.albedo = mix(vec3(0.07, 0.06, 0.06), vec3(0.17, 0.12, 0.09), n1);
      hit.roughness = 0.92;
      float ember = smoothstep(0.70, 0.90, n2) * (0.7 + 0.3 * sin(waterTime * 5.0 + hit.pos.x));
      hit.emissive = rtxOn ? vec3(1.6, 0.42, 0.06) * ember : vec3(0.0);
    } else {
      hit.albedo = vec3(0.17, 0.28, 0.24);
      hit.roughness = 0.78;
    }

    // Wet Shoreline Sheen
    float shoreDist = hit.pos.y - waterY;
    if (shoreDist > -0.05 && shoreDist < 0.45) {
      float wetMask = smoothstep(0.45, 0.0, shoreDist);
      hit.albedo *= mix(1.0, 0.62, wetMask);
      if (rtxOn) {
        hit.roughness = mix(hit.roughness, 0.12, wetMask * 0.85);
        hit.reflective = max(hit.reflective, wetMask * 0.68);
      }
    }

    if (oreVal > 0.04) {
      bool isGem = oreVal > 1.5;
      float amount = isGem ? oreVal - 2.0 : oreVal;
      float sparkle = smoothstep(0.32, 0.72, vnoise(hit.pos.xz * 4.2));
      float mask = clamp(amount * (0.45 + 0.75 * sparkle), 0.0, 1.0);
      if (isGem) {
        hit.albedo = mix(hit.albedo, vec3(0.45, 0.92, 1.0), mask);
        hit.metallic = mix(hit.metallic, 0.85, mask);
        hit.roughness = mix(hit.roughness, 0.16, mask);
        hit.emissive += vec3(0.18, 0.65, 0.95) * mask * (rtxOn ? 0.85 : 0.2);
      } else {
        hit.albedo = mix(hit.albedo, vec3(0.96, 0.74, 0.16), mask);
        hit.metallic = mix(hit.metallic, 0.82, mask);
        hit.roughness = mix(hit.roughness, 0.22, mask);
        hit.emissive += vec3(0.48, 0.32, 0.04) * mask * (rtxOn ? 0.55 : 0.1);
      }
    }
  }
  return hit;
}

HitInfo traceScene(vec3 ro, vec3 rd, float tMax, bool rtxOn) {
  HitInfo best = traceTerrainAndWater(ro, rd, tMax, uCamRight.w, rtxOn);
  HitInfo bh = traceBVH(ro, rd, best.t);
  if (bh.hit != 0 && bh.t < best.t) best = bh;
  return best;
}

vec3 sampleSky(vec3 rd, bool rtxOn) {
  vec3 sunD = normalize(uSunDir.xyz);
  float up = clamp(rd.y, 0.0, 1.0);
  vec3 horizon = rtxOn ? vec3(0.78, 0.68, 0.58) : vec3(0.46, 0.58, 0.72);
  vec3 zenith  = rtxOn ? vec3(0.11, 0.24, 0.48) : vec3(0.16, 0.30, 0.52);
  vec3 sky = mix(horizon, zenith, pow(up, 0.52));
  float sunDot = max(dot(rd, sunD), 0.0);
  sky += uSunColor.xyz * (pow(sunDot, 12.0) * 0.45 + pow(sunDot, 160.0) * 4.2) * (rtxOn ? 1.0 : 0.4);
  if (rd.y > 0.04) {
    vec2 cuv = rd.xz / (rd.y + 0.18) * 1.4 + vec2(uCamRight.w * 0.012, 0.0);
    float c = smoothstep(0.48, 0.82, fbm(cuv));
    sky = mix(sky, vec3(0.98, 0.94, 0.88), c * 0.36 * smoothstep(0.04, 0.28, rd.y));
  }
  return sky;
}

vec3 evalVolumetricBeams(vec3 ro, vec3 rd, float tMax, bool rtxOn) {
  int count = min(int(uCounts.w), ${MAX_GL_BEAMS});
  vec3 glow = vec3(0.0);
  float time = uCamRight.w;
  for (int i = 0; i < ${MAX_GL_BEAMS}; i++) {
    if (i >= count) break;
    vec3 a = uBeamAWidth[i].xyz;
    float width = uBeamAWidth[i].w;
    vec3 b = uBeamBType[i].xyz;
    float bType = uBeamBType[i].w;
    vec3 col = uBeamColInt[i].xyz;
    float intensity = uBeamColInt[i].w;

    vec3 ba = b - a;
    vec3 oa = ro - a;
    float baDotBa = max(dot(ba, ba), 1e-4);
    float baDotRd = dot(ba, rd);
    float oaDotBa = dot(oa, ba);
    float oaDotRd = dot(oa, rd);
    float denom = max(baDotBa - baDotRd * baDotRd, 1e-4);
    float s = clamp((baDotRd * oaDotRd - oaDotBa) / denom, 0.0, 1.0);
    float t = s * baDotRd - oaDotRd;
    if (t > 0.05 && t < tMax) {
      vec3 pRay = ro + rd * t;
      vec3 pSeg = a + ba * s;
      if (bType > 0.5) {
        float env = sin(s * PI);
        pSeg.y += sin(s * 28.0 + time * 42.0 + float(i) * 3.1) * 0.28 * env;
        pSeg.x += cos(s * 22.0 - time * 36.0) * 0.22 * env;
      }
      float dist = length(pRay - pSeg);
      float core = exp(-dist * dist / max(width * width * 0.28, 0.008));
      float halo = exp(-dist / max(width * 2.4, 0.25)) * (rtxOn ? 0.68 : 0.22);
      glow += (vec3(1.0, 0.98, 0.95) * core * 1.45 + col * halo) * intensity;
    }
  }
  return glow;
}

vec3 fresnelSchlick(float cosTheta, vec3 F0) {
  return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 evalPBRDirect(vec3 N, vec3 V, vec3 L, vec3 rad, vec3 albedo, float rough, float metal) {
  float NdotL = max(dot(N, L), 0.0);
  if (NdotL <= 0.0) return vec3(0.0);
  vec3 H = normalize(V + L);
  float NdotV = max(dot(N, V), 0.001);
  float NdotH = max(dot(N, H), 0.0);
  float HdotV = max(dot(H, V), 0.0);

  float a = max(rough * rough, 0.02);
  float a2 = a * a;
  float denomD = NdotH * NdotH * (a2 - 1.0) + 1.0;
  float D = a2 / (PI * denomD * denomD + 1e-5);
  float k = (rough + 1.0) * (rough + 1.0) * 0.125;
  float G = (NdotV / (NdotV * (1.0 - k) + k)) * (NdotL / (NdotL * (1.0 - k) + k));
  vec3 F0 = mix(vec3(0.04), albedo, metal);
  vec3 F = fresnelSchlick(HdotV, F0);
  vec3 spec = (D * G * F) / (4.0 * NdotV * NdotL + 0.001);
  vec3 kD = (vec3(1.0) - F) * (1.0 - metal);
  return (kD * albedo / PI + spec) * rad * NdotL;
}

vec3 evalDynamicLights(HitInfo hit, vec3 V, bool rtxOn) {
  int lCount = min(int(uCounts.z), ${MAX_GL_LIGHTS});
  vec3 accum = vec3(0.0);
  for (int i = 0; i < ${MAX_GL_LIGHTS}; i++) {
    if (i >= lCount) break;
    vec3 toL = uLightPosRad[i].xyz - hit.pos;
    float dist = length(toL);
    float rad = uLightPosRad[i].w;
    if (dist >= rad || dist < 0.01) continue;
    vec3 L = toL / dist;
    float atten = pow(clamp(1.0 - dist / rad, 0.0, 1.0), 2.0) / (1.0 + dist * dist * 0.08);
    vec3 col = uLightColInt[i].xyz * uLightColInt[i].w * atten;
    if (rtxOn) {
      accum += evalPBRDirect(hit.normal, V, L, col, hit.albedo, hit.roughness, hit.metallic);
    } else {
      accum += hit.albedo * col * max(dot(hit.normal, L), 0.0) * 0.22;
    }
  }
  return accum;
}

vec3 acesFilmic(vec3 x) {
  return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
  bool globalRtx = uRtFlags0.x > 0.5;
  bool splitOn   = uRtFlags0.y > 0.5;
  float splitX   = uRtFlags0.z;
  bool rtxOn     = splitOn ? (vUv.x >= splitX) : globalRtx;

  vec2 ndc = vec2(vUv.x * 2.0 - 1.0, 1.0 - vUv.y * 2.0);
  vec3 rd = normalize(
    uCamFwd.xyz
    + uCamRight.xyz * (ndc.x * uCamFwd.w * uCamPos.w)
    + uCamUp.xyz    * (ndc.y * uCamPos.w)
  );
  vec3 ro = uCamPos.xyz;
  vec3 sunD = normalize(uSunDir.xyz);
  vec3 sunRad = uSunColor.xyz * uSunDir.w;

  HitInfo hit = traceScene(ro, rd, MAX_DIST, rtxOn);
  vec3 col = vec3(0.0);
  float hitDepth = MAX_DIST;

  if (hit.hit == 0) {
    col = sampleSky(rd, rtxOn);
  } else {
    hitDepth = hit.t;
    vec3 V = -rd;

    if (!rtxOn) {
      // Classic 2000 Flat Raster / Blinn-Phong look (unmistakably distinct from RTX ON!)
      float ndl = max(dot(hit.normal, sunD), 0.0);
      vec3 H = normalize(V + sunD);
      float spec = pow(max(dot(hit.normal, H), 0.0), 16.0) * (0.12 + 0.3 * hit.metallic);
      vec3 hemi = mix(vec3(0.20, 0.23, 0.27), vec3(0.38, 0.44, 0.52), hit.normal.y * 0.5 + 0.5);
      col = hit.albedo * (hemi * 0.92 + sunRad * ndl * 0.62) + vec3(spec * 0.3) + hit.emissive * 0.4;
      col += evalDynamicLights(hit, V, false);
      float fogScale = hit.fog > 1.5 ? 1.0 : (hit.fog > 0.5 ? 0.52 : 0.20);
      col *= fogScale;
    } else {
      bool rtShadowsOn = uRtFlags0.w > 0.5;
      bool rtReflOn    = uRtFlags1.x > 0.5;
      bool rtGIOn      = uRtFlags1.y > 0.5;
      bool rtAOOn      = uRtFlags1.z > 0.5;

      // 1. Ray-Traced Sun Shadows (BVH + terrain)
      float sunVis = 1.0;
      if (rtShadowsOn && dot(hit.normal, sunD) > 0.01) {
        vec3 sOrg = hit.pos + hit.normal * 0.08;
        if (traceShadowBVH(sOrg, sunD, 70.0)) {
          sunVis = 0.10;
        } else {
          for (int s = 1; s <= 3; s++) {
            vec3 sp = sOrg + sunD * (float(s) * 2.5);
            if (sp.y < sampleTerrainHeight(sp.x, sp.z) - 0.15) { sunVis = 0.14; break; }
          }
        }
      }

      // 2. Ray-Traced Contact Ambient Occlusion (RTAO)
      float ao = 1.0;
      if (rtAOOn && hit.hit != 2) {
        vec3 up = abs(hit.normal.z) < 0.99 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
        vec3 T = normalize(cross(up, hit.normal));
        vec3 B = cross(hit.normal, T);
        vec3 d1 = normalize(hit.normal * 0.72 + T * 0.52 + B * 0.45);
        vec3 d2 = normalize(hit.normal * 0.72 - T * 0.48 - B * 0.50);
        float occ = 0.0;
        if (traceShadowBVH(hit.pos + hit.normal * 0.06, d1, 2.2)) occ += 0.5;
        if (traceShadowBVH(hit.pos + hit.normal * 0.06, d2, 2.2)) occ += 0.5;
        ao = 1.0 - occ * 0.62;
      }

      col = hit.emissive;
      col += evalPBRDirect(hit.normal, V, sunD, sunRad * sunVis, hit.albedo, hit.roughness, hit.metallic);
      col += evalDynamicLights(hit, V, true);

      vec3 skyAmb = mix(vec3(0.12, 0.14, 0.16), vec3(0.34, 0.46, 0.64), hit.normal.y * 0.5 + 0.5);
      col += hit.albedo * skyAmb * uSunColor.w * ao * (1.0 - hit.metallic * 0.65);

      // 3. True Ray-Traced Specular Reflections (Water Mirror, Chrome Prisms, Tank Hulls, Wet Shores!)
      vec3 F0 = mix(vec3(0.04), hit.albedo, hit.metallic);
      float NdotV = max(dot(hit.normal, V), 0.001);
      vec3 fresnel = fresnelSchlick(NdotV, F0);
      float reflStrength = hit.hit == 2 ? 0.95 : max(hit.metallic * (1.0 - hit.roughness * 0.8), hit.reflective * 0.72);

      if (rtReflOn && reflStrength > 0.18) {
        vec3 reflDir = normalize(reflect(rd, hit.normal));
        vec3 reflOrg = hit.pos + hit.normal * 0.09;
        HitInfo rh = traceScene(reflOrg, reflDir, 115.0, true);
        vec3 reflCol = vec3(0.0);
        if (rh.hit == 0) {
          reflCol = sampleSky(reflDir, true);
        } else {
          float rNdl = max(dot(rh.normal, sunD), 0.0);
          reflCol = rh.emissive + rh.albedo * (vec3(0.18, 0.24, 0.34) + sunRad * rNdl * 0.88) + evalDynamicLights(rh, -reflDir, true);
        }
        reflCol += evalVolumetricBeams(reflOrg, reflDir, rh.hit == 0 ? 115.0 : rh.t, true);

        if (hit.hit == 2) {
          float waterFresnel = 0.05 + 0.93 * pow(1.0 - NdotV, 4.0);
          col = mix(col * 0.54, reflCol, clamp(waterFresnel * 1.15, 0.20, 0.95));
        } else {
          col += reflCol * fresnel * reflStrength * (1.0 - hit.roughness * 0.62);
        }
      }

      // 4. Clamped Ray-Traced Global Illumination (RTGI)
      if (rtGIOn && hit.hit != 2) {
        vec3 giDir = normalize(hit.normal + vec3(0.32, 0.45, -0.28));
        HitInfo gh = traceBVH(hit.pos + hit.normal * 0.10, giDir, 15.0);
        if (gh.hit == 3) {
          vec3 bounce = min(gh.emissive * 1.1 + gh.albedo * sunRad * max(dot(gh.normal, sunD), 0.0) * 0.5, vec3(1.8));
          col += hit.albedo * bounce * (1.0 - hit.metallic) * 0.38;
        } else {
          col += hit.albedo * vec3(0.20, 0.26, 0.34) * 0.16 * ao;
        }
      }

      float fogScale = hit.fog > 1.5 ? 1.0 : (hit.fog > 0.5 ? 0.48 : 0.16);
      col *= fogScale;
    }

    // Atmospheric perspective
    float fogAmt = 1.0 - exp(-hit.t * hit.t * 0.000038);
    float sunScatter = pow(max(dot(rd, sunD), 0.0), 6.0);
    vec3 atmCol = mix(vec3(0.42, 0.54, 0.68), uSunColor.xyz * 0.95, sunScatter * (rtxOn ? 0.55 : 0.1));
    col = mix(col, atmCol, clamp(fogAmt * (rtxOn ? 0.72 : 0.35), 0.0, 0.78));
  }

  // Volumetric Prism Lasers, Tesla Arcs & Sun God-Rays
  col += evalVolumetricBeams(ro, rd, hitDepth, rtxOn);
  if (rtxOn && uRtFlags1.w > 0.5) {
    float sunAmt = pow(max(dot(rd, sunD), 0.0), 10.0);
    col += uSunColor.xyz * sunAmt * 0.14 * clamp(hitDepth / 90.0, 0.2, 1.0);
  }

  // Tonemapping + Volumetric Glow Lift
  if (rtxOn) {
    if (uRtFlags1.w > 0.5) {
      vec3 bright = max(col - vec3(1.1), vec3(0.0));
      col += bright * 0.22;
    }
    col = acesFilmic(col * 1.12);
    float vig = 1.0 - dot(vUv - vec2(0.5), vUv - vec2(0.5)) * 0.26;
    col *= clamp(vig, 0.80, 1.0);
  } else {
    float luma = dot(col, vec3(0.299, 0.587, 0.114));
    col = mix(vec3(luma), col, 0.84);
    col = clamp(col * 0.92, 0.0, 1.0);
  }

  col = pow(clamp(col, 0.0, 1.0), vec3(1.0 / 2.2));

  // Glowing Split-Screen Comparator Divider Line
  if (splitOn) {
    float distPx = abs(vUv.x - splitX) * uResolution.x;
    if (distPx < 2.2) {
      col = mix(vec3(0.25, 0.92, 1.0), vec3(1.0, 0.95, 0.7), smoothstep(2.2, 0.0, distPx));
    } else if (distPx < 10.0) {
      float halo = exp(-distPx * 0.35) * 0.45;
      col = clamp(col + vec3(0.12, 0.65, 0.95) * halo, 0.0, 1.0);
    }
  }

  fragColor = vec4(col, 1.0);
}
`;

export class WebGL2RTFallback {
  private gl: WebGL2RenderingContext | null = null;
  private program: WebGLProgram | null = null;
  private vao: WebGLVertexArrayObject | null = null;

  private terrainTex: WebGLTexture | null = null;
  private bvhTex: WebGLTexture | null = null;
  private primTex: WebGLTexture | null = null;

  private fbo: WebGLFramebuffer | null = null;
  private fboTex: WebGLTexture | null = null;
  private fboW = 0;
  private fboH = 0;

  // Padded upload buffers matching exact RGBA32F texture dimensions
  private bvhUpload = new Float32Array(DATA_TEX_W * BVH_TEX_H * 4);
  private primUpload = new Float32Array(DATA_TEX_W * PRIM_TEX_H * 4);
  private lightPosRad = new Float32Array(MAX_GL_LIGHTS * 4);
  private lightColInt = new Float32Array(MAX_GL_LIGHTS * 4);
  private beamAWidth = new Float32Array(MAX_GL_BEAMS * 4);
  private beamBType = new Float32Array(MAX_GL_BEAMS * 4);
  private beamColInt = new Float32Array(MAX_GL_BEAMS * 4);

  private locs: Record<string, WebGLUniformLocation | null> = {};
  private width = 0;
  private height = 0;
  private terrainW = 0;
  private terrainH = 0;
  private frameIndex = 0;

  public init(canvas: HTMLCanvasElement, width: number, height: number): boolean {
    try {
      const gl = canvas.getContext('webgl2', {
        alpha: false,
        antialias: false,
        depth: false,
        stencil: false,
        powerPreference: 'high-performance',
        preserveDrawingBuffer: true,
      });
      if (!gl) return false;
      this.gl = gl;

      canvas.width = Math.max(1, width);
      canvas.height = Math.max(1, height);
      this.width = canvas.width;
      this.height = canvas.height;

      const vs = compileShader(gl, gl.VERTEX_SHADER, VERT_SRC);
      const fs = compileShader(gl, gl.FRAGMENT_SHADER, FRAG_SRC);
      if (!vs || !fs) {
        this.dispose();
        return false;
      }

      const prog = gl.createProgram()!;
      gl.attachShader(prog, vs);
      gl.attachShader(prog, fs);
      gl.linkProgram(prog);
      gl.deleteShader(vs);
      gl.deleteShader(fs);

      if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) {
        console.warn('[WebGL2RTFallback] Program link error:', gl.getProgramInfoLog(prog));
        this.dispose();
        return false;
      }
      this.program = prog;
      this.vao = gl.createVertexArray();

      // Cache uniform locations
      const names = [
        'uCamPos', 'uCamFwd', 'uCamRight', 'uCamUp',
        'uResolution', 'uMapInfo', 'uCounts',
        'uRtFlags0', 'uRtFlags1', 'uRtFlags2',
        'uSunDir', 'uSunColor',
        'uTerrainTex', 'uBvhTex', 'uPrimTex',
        'uLightPosRad', 'uLightColInt',
        'uBeamAWidth', 'uBeamBType', 'uBeamColInt',
      ];
      for (const n of names) {
        this.locs[n] = gl.getUniformLocation(prog, n);
      }

      this.terrainTex = createDataTexture(gl);
      this.bvhTex = createDataTexture(gl);
      this.primTex = createDataTexture(gl);

      // Initialize BVH & Prim textures once with exact dimensions
      gl.bindTexture(gl.TEXTURE_2D, this.bvhTex);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA32F, DATA_TEX_W, BVH_TEX_H, 0, gl.RGBA, gl.FLOAT, this.bvhUpload);
      gl.bindTexture(gl.TEXTURE_2D, this.primTex);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA32F, DATA_TEX_W, PRIM_TEX_H, 0, gl.RGBA, gl.FLOAT, this.primUpload);

      return true;
    } catch (err) {
      console.warn('[WebGL2RTFallback] Init failed:', err);
      this.dispose();
      return false;
    }
  }

  public resize(canvas: HTMLCanvasElement, width: number, height: number): void {
    const w = Math.max(1, Math.floor(width));
    const h = Math.max(1, Math.floor(height));
    if (w === this.width && h === this.height) return;
    canvas.width = w;
    canvas.height = h;
    this.width = w;
    this.height = h;
  }

  public render(scene: PackedScene, basis: CameraBasis, settings: RTSettings, time: number): void {
    const gl = this.gl;
    if (!gl || !this.program || !this.vao) return;
    this.frameIndex++;

    // Adaptive internal shading scale for WebGL2 at 4K so interactive FPS stays silky-smooth
    // while keeping the canvas backing buffer at exact requested 4K UHD (3840x2160)!
    let internalScale = 1.0;
    if (this.width >= 3000) {
      internalScale =
        settings.qualityPreset === 'ultra' ? 0.75 : settings.qualityPreset === 'high' ? 0.55 : 0.42;
    } else if (this.width >= 2200) {
      internalScale =
        settings.qualityPreset === 'ultra' ? 1.0 : settings.qualityPreset === 'high' ? 0.75 : 0.55;
    } else if (settings.qualityPreset === 'performance') {
      internalScale = 0.72;
    }

    const renderW = Math.max(320, Math.round(this.width * internalScale));
    const renderH = Math.max(180, Math.round(this.height * internalScale));
    const useFbo = renderW !== this.width || renderH !== this.height;

    if (useFbo) {
      this.ensureFbo(renderW, renderH);
      gl.bindFramebuffer(gl.FRAMEBUFFER, this.fbo);
      gl.viewport(0, 0, renderW, renderH);
    } else {
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.viewport(0, 0, this.width, this.height);
    }

    // 1. Upload Terrain RGBA32F texture
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, this.terrainTex);
    if (scene.terrainWidth !== this.terrainW || scene.terrainHeight !== this.terrainH) {
      this.terrainW = scene.terrainWidth;
      this.terrainH = scene.terrainHeight;
      gl.texImage2D(
        gl.TEXTURE_2D,
        0,
        gl.RGBA32F,
        scene.terrainWidth,
        scene.terrainHeight,
        0,
        gl.RGBA,
        gl.FLOAT,
        scene.terrainData
      );
    } else {
      gl.texSubImage2D(
        gl.TEXTURE_2D,
        0,
        0,
        0,
        scene.terrainWidth,
        scene.terrainHeight,
        gl.RGBA,
        gl.FLOAT,
        scene.terrainData
      );
    }

    // 2. Upload BVH nodes RGBA32F rows
    if (scene.nodeCount > 0) {
      const floatCount = scene.nodeCount * FLOATS_PER_NODE;
      this.bvhUpload.set(scene.bvhData.subarray(0, floatCount), 0);
      const rows = Math.min(BVH_TEX_H, Math.ceil((scene.nodeCount * 2) / DATA_TEX_W));
      gl.activeTexture(gl.TEXTURE1);
      gl.bindTexture(gl.TEXTURE_2D, this.bvhTex);
      gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, DATA_TEX_W, rows, gl.RGBA, gl.FLOAT, this.bvhUpload);
    }

    // 3. Upload Primitives RGBA32F rows
    if (scene.primitiveCount > 0) {
      const floatCount = scene.primitiveCount * FLOATS_PER_PRIM;
      this.primUpload.set(scene.primData.subarray(0, floatCount), 0);
      const rows = Math.min(PRIM_TEX_H, Math.ceil((scene.primitiveCount * 5) / DATA_TEX_W));
      gl.activeTexture(gl.TEXTURE2);
      gl.bindTexture(gl.TEXTURE_2D, this.primTex);
      gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, DATA_TEX_W, rows, gl.RGBA, gl.FLOAT, this.primUpload);
    }

    // 4. Pack dynamic lights & volumetric beams uniforms
    const lCount = Math.min(scene.lightCount, MAX_GL_LIGHTS);
    for (let i = 0; i < lCount; i++) {
      const src = i * FLOATS_PER_LIGHT;
      const dst = i * 4;
      this.lightPosRad[dst + 0] = scene.lightData[src + 0];
      this.lightPosRad[dst + 1] = scene.lightData[src + 1];
      this.lightPosRad[dst + 2] = scene.lightData[src + 2];
      this.lightPosRad[dst + 3] = scene.lightData[src + 3];
      this.lightColInt[dst + 0] = scene.lightData[src + 4];
      this.lightColInt[dst + 1] = scene.lightData[src + 5];
      this.lightColInt[dst + 2] = scene.lightData[src + 6];
      this.lightColInt[dst + 3] = scene.lightData[src + 7];
    }

    const bCount = Math.min(scene.beamCount, MAX_GL_BEAMS);
    for (let i = 0; i < bCount; i++) {
      const src = i * FLOATS_PER_BEAM;
      const dst = i * 4;
      this.beamAWidth[dst + 0] = scene.beamData[src + 0];
      this.beamAWidth[dst + 1] = scene.beamData[src + 1];
      this.beamAWidth[dst + 2] = scene.beamData[src + 2];
      this.beamAWidth[dst + 3] = scene.beamData[src + 3];
      this.beamBType[dst + 0] = scene.beamData[src + 4];
      this.beamBType[dst + 1] = scene.beamData[src + 5];
      this.beamBType[dst + 2] = scene.beamData[src + 6];
      this.beamBType[dst + 3] = scene.beamData[src + 7];
      this.beamColInt[dst + 0] = scene.beamData[src + 8];
      this.beamColInt[dst + 1] = scene.beamData[src + 9];
      this.beamColInt[dst + 2] = scene.beamData[src + 10];
      this.beamColInt[dst + 3] = scene.beamData[src + 11];
    }

    // 5. Draw full-screen ray-tracing pass
    gl.useProgram(this.program);
    gl.uniform1i(this.locs.uTerrainTex, 0);
    gl.uniform1i(this.locs.uBvhTex, 1);
    gl.uniform1i(this.locs.uPrimTex, 2);

    gl.uniform4f(this.locs.uCamPos, basis.eye.x, basis.eye.y, basis.eye.z, basis.tanHalfFov);
    gl.uniform4f(this.locs.uCamFwd, basis.forward.x, basis.forward.y, basis.forward.z, basis.aspect);
    gl.uniform4f(this.locs.uCamRight, basis.right.x, basis.right.y, basis.right.z, time);
    gl.uniform4f(this.locs.uCamUp, basis.up.x, basis.up.y, basis.up.z, this.frameIndex);
    gl.uniform4f(this.locs.uResolution, renderW, renderH, 1 / renderW, 1 / renderH);
    gl.uniform4f(this.locs.uMapInfo, scene.terrainWidth, scene.terrainHeight, scene.tileSize, scene.waterLevel);
    gl.uniform4f(this.locs.uCounts, scene.nodeCount, scene.primitiveCount, lCount, bCount);
    gl.uniform4f(
      this.locs.uRtFlags0,
      settings.rtxEnabled ? 1 : 0,
      settings.splitScreenEnabled ? 1 : 0,
      settings.splitScreenX,
      settings.rtShadows ? 1 : 0
    );
    gl.uniform4f(
      this.locs.uRtFlags1,
      settings.rtReflections ? 1 : 0,
      settings.rtGI ? 1 : 0,
      settings.rtAO ? 1 : 0,
      settings.volumetricBloom ? 1 : 0
    );
    const qLevel = settings.qualityPreset === 'ultra' ? 2 : settings.qualityPreset === 'high' ? 1 : 0;
    gl.uniform4f(this.locs.uRtFlags2, settings.maxBounces, qLevel, 0, 0);
    gl.uniform4f(this.locs.uSunDir, 0.56, 0.64, 0.52, 3.25);
    gl.uniform4f(this.locs.uSunColor, 1.0, 0.93, 0.80, 0.42);

    if (lCount > 0) {
      gl.uniform4fv(this.locs.uLightPosRad, this.lightPosRad);
      gl.uniform4fv(this.locs.uLightColInt, this.lightColInt);
    }
    if (bCount > 0) {
      gl.uniform4fv(this.locs.uBeamAWidth, this.beamAWidth);
      gl.uniform4fv(this.locs.uBeamBType, this.beamBType);
      gl.uniform4fv(this.locs.uBeamColInt, this.beamColInt);
    }

    gl.bindVertexArray(this.vao);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    gl.bindVertexArray(null);

    // Upscale cleanly to full 4K backing canvas if FBO scaling was active
    if (useFbo && this.fbo) {
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER, this.fbo);
      gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, null);
      gl.blitFramebuffer(0, 0, renderW, renderH, 0, 0, this.width, this.height, gl.COLOR_BUFFER_BIT, gl.LINEAR);
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    }
  }

  public dispose(): void {
    const gl = this.gl;
    if (gl) {
      if (this.terrainTex) gl.deleteTexture(this.terrainTex);
      if (this.bvhTex) gl.deleteTexture(this.bvhTex);
      if (this.primTex) gl.deleteTexture(this.primTex);
      if (this.fboTex) gl.deleteTexture(this.fboTex);
      if (this.fbo) gl.deleteFramebuffer(this.fbo);
      if (this.vao) gl.deleteVertexArray(this.vao);
      if (this.program) gl.deleteProgram(this.program);
    }
    this.gl = null;
    this.program = null;
    this.vao = null;
    this.terrainTex = null;
    this.bvhTex = null;
    this.primTex = null;
    this.fbo = null;
    this.fboTex = null;
  }

  private ensureFbo(w: number, h: number): void {
    const gl = this.gl!;
    if (this.fbo && this.fboW === w && this.fboH === h) return;
    if (this.fboTex) gl.deleteTexture(this.fboTex);
    if (this.fbo) gl.deleteFramebuffer(this.fbo);

    this.fboW = w;
    this.fboH = h;
    this.fboTex = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, this.fboTex);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, w, h, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);

    this.fbo = gl.createFramebuffer();
    gl.bindFramebuffer(gl.FRAMEBUFFER, this.fbo);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, this.fboTex, 0);
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  }
}

function createDataTexture(gl: WebGL2RenderingContext): WebGLTexture {
  const tex = gl.createTexture()!;
  gl.bindTexture(gl.TEXTURE_2D, tex);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  return tex;
}

function compileShader(gl: WebGL2RenderingContext, type: number, src: string): WebGLShader | null {
  const sh = gl.createShader(type);
  if (!sh) return null;
  gl.shaderSource(sh, src);
  gl.compileShader(sh);
  if (!gl.getShaderParameter(sh, gl.COMPILE_STATUS)) {
    console.warn('[WebGL2RTFallback] Shader compile error:', gl.getShaderInfoLog(sh));
    gl.deleteShader(sh);
    return null;
  }
  return sh;
}
