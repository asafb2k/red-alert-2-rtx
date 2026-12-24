// ============================================================================
// Red Alert 2: RTX — 4K Real-Time WebGPU WGSL Ray Tracing Shaders
// 100% from-scratch WGSL Compute Ray Tracer + Bilateral Denoise / Bloom /
// ACES Filmic Tonemap / Split-Screen RTX Comparator Presentation Shader.
// ============================================================================

export const RAYTRACE_COMPUTE_WGSL = /* wgsl */ `
struct Uniforms {
  camPos     : vec4<f32>, // xyz, tanHalfFov
  camFwd     : vec4<f32>, // xyz, aspect
  camRight   : vec4<f32>, // xyz, time
  camUp      : vec4<f32>, // xyz, frameIndex
  resolution : vec4<f32>, // width, height, invW, invH
  mapInfo    : vec4<f32>, // mapW, mapH, tileSize, waterLevel
  counts     : vec4<f32>, // nodeCount, primCount, lightCount, beamCount
  rtFlags0   : vec4<f32>, // rtxEnabled, splitEnabled, splitX, rtShadows
  rtFlags1   : vec4<f32>, // rtReflections, rtGI, rtAO, volumetricBloom
  rtFlags2   : vec4<f32>, // maxBounces, qualityLevel, temporalBlend, unused
  sunDir     : vec4<f32>, // xyz, sunIntensity
  sunColor   : vec4<f32>, // rgb, ambientIntensity
};

struct BVHNode {
  minAndFirst : vec4<f32>, // min.xyz, leftOrFirst
  maxAndCount : vec4<f32>, // max.xyz, primCount (>0 leaf)
};

struct RTPrimitive {
  p0 : vec4<f32>, // pos.xyz, shape (0=box,1=sphere,2=cyl,3=prism,4=cone)
  p1 : vec4<f32>, // halfExtents.xyz, yaw
  p2 : vec4<f32>, // albedo.rgb, roughness
  p3 : vec4<f32>, // emissive.rgb, metallic
  p4 : vec4<f32>, // rx, rz, ior, reflective
};

struct RTLight {
  posRadius      : vec4<f32>, // pos.xyz, radius
  colorIntensity : vec4<f32>, // color.rgb, intensity
};

struct RTBeam {
  aWidth         : vec4<f32>, // a.xyz, width
  bType          : vec4<f32>, // b.xyz, type (0=prism,1=tesla,2=lightning)
  colorIntensity : vec4<f32>, // color.rgb, intensity
};

struct HitInfo {
  t          : f32,
  hit        : u32, // 0=miss, 1=terrain, 2=water, 3=primitive
  pos        : vec3<f32>,
  normal     : vec3<f32>,
  albedo     : vec3<f32>,
  roughness  : f32,
  metallic   : f32,
  emissive   : vec3<f32>,
  reflective : f32,
  fog        : f32,
};

@group(0) @binding(0) var<uniform> u : Uniforms;
@group(0) @binding(1) var<storage, read> terrain : array<vec4<f32>>;
@group(0) @binding(2) var<storage, read> bvhNodes : array<BVHNode>;
@group(0) @binding(3) var<storage, read> primitives : array<RTPrimitive>;
@group(0) @binding(4) var<storage, read> lights : array<RTLight>;
@group(0) @binding(5) var<storage, read> beams : array<RTBeam>;
@group(0) @binding(6) var<storage, read_write> accumBuffer : array<vec2<u32>>;

const PI : f32 = 3.14159265;
const MAX_DIST : f32 = 260.0;

// ---- Fast Hash & Procedural Noise ----

fn hash12(p : vec2<f32>) -> f32 {
  var p3 = fract(vec3<f32>(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

fn hash22(p : vec2<f32>) -> vec2<f32> {
  var p3 = fract(vec3<f32>(p.xyx) * vec3<f32>(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.xx + p3.yz) * p3.zy);
}

fn vnoise(p : vec2<f32>) -> f32 {
  let i = floor(p);
  let f = fract(p);
  let s = f * f * (3.0 - 2.0 * f);
  let a = hash12(i);
  let b = hash12(i + vec2<f32>(1.0, 0.0));
  let c = hash12(i + vec2<f32>(0.0, 1.0));
  let d = hash12(i + vec2<f32>(1.0, 1.0));
  return mix(mix(a, b, s.x), mix(c, d, s.x), s.y);
}

fn fbm(p : vec2<f32>) -> f32 {
  var v = 0.0;
  var a = 0.5;
  var q = p;
  for (var i = 0; i < 3; i++) {
    v += a * vnoise(q);
    q = q * 2.03 + vec2<f32>(17.1, 31.7);
    a *= 0.5;
  }
  return v;
}

fn safeInv(v : f32) -> f32 {
  return select(1.0 / v, 1e6, abs(v) < 1e-6);
}

// ---- Terrain Heightfield Sampling ----

fn readTerrainCell(ix : i32, iz : i32) -> vec4<f32> {
  let mw = i32(u.mapInfo.x);
  let mh = i32(u.mapInfo.y);
  let cx = clamp(ix, 0, mw - 1);
  let cz = clamp(iz, 0, mh - 1);
  return terrain[cz * mw + cx];
}

fn sampleTerrain(wx : f32, wz : f32) -> vec4<f32> {
  let ts = u.mapInfo.z;
  let fx = wx / ts - 0.5;
  let fz = wz / ts - 0.5;
  let x0 = i32(floor(fx));
  let z0 = i32(floor(fz));
  let tx = clamp(fx - f32(x0), 0.0, 1.0);
  let tz = clamp(fz - f32(z0), 0.0, 1.0);

  let c00 = readTerrainCell(x0, z0);
  let c10 = readTerrainCell(x0 + 1, z0);
  let c01 = readTerrainCell(x0, z0 + 1);
  let c11 = readTerrainCell(x0 + 1, z0 + 1);

  let h = mix(mix(c00.x, c10.x, tx), mix(c01.x, c11.x, tx), tz);
  let fog = mix(mix(c00.w, c10.w, tx), mix(c01.w, c11.w, tx), tz);
  // Nearest biome & ore so edges stay sharp
  let nearest = readTerrainCell(i32(floor(wx / ts)), i32(floor(wz / ts)));
  return vec4<f32>(h, nearest.y, nearest.z, fog);
}

fn sampleTerrainHeight(wx : f32, wz : f32) -> f32 {
  let ts = u.mapInfo.z;
  let fx = wx / ts - 0.5;
  let fz = wz / ts - 0.5;
  let x0 = i32(floor(fx));
  let z0 = i32(floor(fz));
  let tx = clamp(fx - f32(x0), 0.0, 1.0);
  let tz = clamp(fz - f32(z0), 0.0, 1.0);

  let h00 = readTerrainCell(x0, z0).x;
  let h10 = readTerrainCell(x0 + 1, z0).x;
  let h01 = readTerrainCell(x0, z0 + 1).x;
  let h11 = readTerrainCell(x0 + 1, z0 + 1).x;
  return mix(mix(h00, h10, tx), mix(h01, h11, tx), tz);
}

fn sampleTerrainNormal(wx : f32, wz : f32) -> vec3<f32> {
  let e = 0.45;
  let hL = sampleTerrainHeight(wx - e, wz);
  let hR = sampleTerrainHeight(wx + e, wz);
  let hD = sampleTerrainHeight(wx, wz - e);
  let hU = sampleTerrainHeight(wx, wz + e);
  return normalize(vec3<f32>(hL - hR, 2.0 * e, hD - hU));
}

// Animated water normal with multi-directional Gerstner capillary waves
fn sampleWaterNormal(p : vec2<f32>, t : f32) -> vec3<f32> {
  let w1 = sin(p.x * 1.45 + t * 2.1 + p.y * 0.45);
  let w2 = cos(p.y * 1.85 - t * 1.7 + p.x * 0.65);
  let w3 = sin((p.x - p.y) * 2.9 + t * 3.1) * 0.5;
  let w4 = cos((p.x + p.y) * 4.4 - t * 2.6) * 0.28;
  let n = vnoise(p * 2.6 + vec2<f32>(t * 0.55, -t * 0.42)) - 0.5;
  let dx = (w1 * 0.055 + w3 * 0.045 + w4 * 0.03 + n * 0.06);
  let dz = (w2 * 0.055 - w3 * 0.045 + w4 * 0.03 - n * 0.06);
  return normalize(vec3<f32>(-dx, 1.0, -dz));
}

// ---- Analytic Local-Space Primitive Intersections ----

fn rotY(v : vec3<f32>, a : f32) -> vec3<f32> {
  let c = cos(a);
  let s = sin(a);
  return vec3<f32>(v.x * c + v.z * s, v.y, -v.x * s + v.z * c);
}

fn rotX(v : vec3<f32>, a : f32) -> vec3<f32> {
  let c = cos(a);
  let s = sin(a);
  return vec3<f32>(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
}

fn rotZ(v : vec3<f32>, a : f32) -> vec3<f32> {
  let c = cos(a);
  let s = sin(a);
  return vec3<f32>(v.x * c - v.y * s, v.x * s + v.y * c, v.z);
}

fn intersectBoxLocal(ro : vec3<f32>, rd : vec3<f32>, h : vec3<f32>, tMax : f32) -> vec4<f32> {
  let invD = vec3<f32>(safeInv(rd.x), safeInv(rd.y), safeInv(rd.z));
  let t0 = (-h - ro) * invD;
  let t1 = ( h - ro) * invD;
  let tminV = min(t0, t1);
  let tmaxV = max(t0, t1);
  let tNear = max(max(tminV.x, tminV.y), tminV.z);
  let tFar  = min(min(tmaxV.x, tmaxV.y), tmaxV.z);
  if (tFar < max(tNear, 0.001) || tNear > tMax) {
    return vec4<f32>(-1.0, 0.0, 1.0, 0.0);
  }
  let t = select(tNear, tFar, tNear < 0.001);
  let p = ro + rd * t;
  let d = abs(p) - h;
  var n = vec3<f32>(0.0, 1.0, 0.0);
  if (d.x > d.y && d.x > d.z) {
    n = vec3<f32>(sign(p.x), 0.0, 0.0);
  } else if (d.y > d.z) {
    n = vec3<f32>(0.0, sign(p.y), 0.0);
  } else {
    n = vec3<f32>(0.0, 0.0, sign(p.z));
  }
  return vec4<f32>(t, n);
}

fn intersectEllipsoidLocal(ro : vec3<f32>, rd : vec3<f32>, h : vec3<f32>, tMax : f32) -> vec4<f32> {
  let invH = 1.0 / max(h, vec3<f32>(0.02));
  let o = ro * invH;
  let d = rd * invH;
  let a = dot(d, d);
  let b = dot(o, d);
  let c = dot(o, o) - 1.0;
  let disc = b * b - a * c;
  if (disc < 0.0) { return vec4<f32>(-1.0, 0.0, 1.0, 0.0); }
  let sq = sqrt(disc);
  var t = (-b - sq) / a;
  if (t < 0.001) { t = (-b + sq) / a; }
  if (t < 0.001 || t > tMax) { return vec4<f32>(-1.0, 0.0, 1.0, 0.0); }
  let p = ro + rd * t;
  let n = normalize(p * invH * invH);
  return vec4<f32>(t, n);
}

fn intersectCylinderLocal(ro : vec3<f32>, rd : vec3<f32>, h : vec3<f32>, tMax : f32) -> vec4<f32> {
  let rx = max(h.x, 0.02);
  let rz = max(h.z, 0.02);
  let ox = ro.x / rx; let oz = ro.z / rz;
  let dx = rd.x / rx; let dz = rd.z / rz;

  var bestT = tMax;
  var bestN = vec3<f32>(0.0, 1.0, 0.0);
  var hit = false;

  // Curved side wall
  let a = dx * dx + dz * dz;
  if (a > 1e-6) {
    let b = ox * dx + oz * dz;
    let c = ox * ox + oz * oz - 1.0;
    let disc = b * b - a * c;
    if (disc >= 0.0) {
      let sq = sqrt(disc);
      var t = (-b - sq) / a;
      if (t < 0.001) { t = (-b + sq) / a; }
      if (t > 0.001 && t < bestT) {
        let py = ro.y + rd.y * t;
        if (abs(py) <= h.y) {
          bestT = t;
          let px = ro.x + rd.x * t;
          let pz = ro.z + rd.z * t;
          bestN = normalize(vec3<f32>(px / (rx * rx), 0.0, pz / (rz * rz)));
          hit = true;
        }
      }
    }
  }

  // Top & Bottom caps
  if (abs(rd.y) > 1e-5) {
    let tTop = (h.y - ro.y) / rd.y;
    if (tTop > 0.001 && tTop < bestT) {
      let px = (ro.x + rd.x * tTop) / rx;
      let pz = (ro.z + rd.z * tTop) / rz;
      if (px * px + pz * pz <= 1.0) {
        bestT = tTop;
        bestN = vec3<f32>(0.0, 1.0, 0.0);
        hit = true;
      }
    }
    let tBot = (-h.y - ro.y) / rd.y;
    if (tBot > 0.001 && tBot < bestT) {
      let px = (ro.x + rd.x * tBot) / rx;
      let pz = (ro.z + rd.z * tBot) / rz;
      if (px * px + pz * pz <= 1.0) {
        bestT = tBot;
        bestN = vec3<f32>(0.0, -1.0, 0.0);
        hit = true;
      }
    }
  }

  return select(vec4<f32>(-1.0, 0.0, 1.0, 0.0), vec4<f32>(bestT, bestN), hit);
}

// Faceted Crystal Octahedron (Prism Towers, Ore Crystals, Prism Tanks!)
fn intersectPrismLocal(ro : vec3<f32>, rd : vec3<f32>, h : vec3<f32>, tMax : f32) -> vec4<f32> {
  let invH = 1.0 / max(h, vec3<f32>(0.02));
  let o = ro * invH;
  let d = rd * invH;

  var tNear = 0.001;
  var tFar = tMax;
  var bestN = vec3<f32>(0.0, 1.0, 0.0);

  // 4 pairs of opposing octahedral planes (var array for dynamic WGSL indexing)
  var normals = array<vec3<f32>, 4>(
    vec3<f32>( 1.0,  1.0,  1.0),
    vec3<f32>(-1.0,  1.0,  1.0),
    vec3<f32>( 1.0,  1.0, -1.0),
    vec3<f32>(-1.0,  1.0, -1.0)
  );

  for (var i = 0; i < 4; i++) {
    let n = normals[i];
    let nd = dot(n, d);
    let no = dot(n, o);
    if (abs(nd) < 1e-6) {
      if (abs(no) > 1.0) { return vec4<f32>(-1.0, 0.0, 1.0, 0.0); }
    } else {
      let t1 = (-1.0 - no) / nd;
      let t2 = ( 1.0 - no) / nd;
      let tLo = min(t1, t2);
      let tHi = max(t1, t2);
      if (tLo > tNear) {
        tNear = tLo;
        bestN = select(n, -n, t1 < t2);
      }
      tFar = min(tFar, tHi);
      if (tNear > tFar) { return vec4<f32>(-1.0, 0.0, 1.0, 0.0); }
    }
  }
  if (tNear >= tMax) { return vec4<f32>(-1.0, 0.0, 1.0, 0.0); }
  return vec4<f32>(tNear, normalize(bestN * invH));
}

fn intersectConeLocal(ro : vec3<f32>, rd : vec3<f32>, h : vec3<f32>, tMax : f32) -> vec4<f32> {
  // Cone with apex at (0, +h.y, 0) and base radius (h.x, h.z) at y = -h.y
  let rx = max(h.x, 0.02);
  let rz = max(h.z, 0.02);
  let H = max(2.0 * h.y, 0.04);
  let ox = ro.x / rx; let oz = ro.z / rz;
  let dx = rd.x / rx; let dz = rd.z / rz;
  let oy = (h.y - ro.y) / H; // 0 at apex, 1 at base
  let dy = -rd.y / H;

  var bestT = tMax;
  var bestN = vec3<f32>(0.0, 1.0, 0.0);
  var hit = false;

  let a = dx * dx + dz * dz - dy * dy;
  let b = ox * dx + oz * dz - oy * dy;
  let c = ox * ox + oz * oz - oy * oy;
  let disc = b * b - a * c;
  if (disc >= 0.0 && abs(a) > 1e-6) {
    let sq = sqrt(disc);
    for (var s = 0; s < 2; s++) {
      let t = select((-b + sq) / a, (-b - sq) / a, s == 0);
      if (t > 0.001 && t < bestT) {
        let py = ro.y + rd.y * t;
        if (py >= -h.y && py <= h.y) {
          let px = ro.x + rd.x * t;
          let pz = ro.z + rd.z * t;
          let rad = max(0.001, sqrt((px / rx) * (px / rx) + (pz / rz) * (pz / rz)));
          bestT = t;
          bestN = normalize(vec3<f32>(px / (rx * rx), rad / H, pz / (rz * rz)));
          hit = true;
        }
      }
    }
  }

  // Bottom cap
  if (abs(rd.y) > 1e-5) {
    let tBot = (-h.y - ro.y) / rd.y;
    if (tBot > 0.001 && tBot < bestT) {
      let px = (ro.x + rd.x * tBot) / rx;
      let pz = (ro.z + rd.z * tBot) / rz;
      if (px * px + pz * pz <= 1.0) {
        bestT = tBot;
        bestN = vec3<f32>(0.0, -1.0, 0.0);
        hit = true;
      }
    }
  }
  return select(vec4<f32>(-1.0, 0.0, 1.0, 0.0), vec4<f32>(bestT, bestN), hit);
}

fn intersectPrimitive(ro : vec3<f32>, rd : vec3<f32>, prim : RTPrimitive, tMax : f32) -> vec4<f32> {
  let center = prim.p0.xyz;
  let shape = i32(prim.p0.w + 0.5);
  let h = prim.p1.xyz;
  let yaw = prim.p1.w;
  let rx = prim.p4.x;
  let rz = prim.p4.y;

  var lo = rotY(ro - center, -yaw);
  var ld = rotY(rd, -yaw);
  if (abs(rx) > 0.001) {
    lo = rotX(lo, -rx);
    ld = rotX(ld, -rx);
  }
  if (abs(rz) > 0.001) {
    lo = rotZ(lo, -rz);
    ld = rotZ(ld, -rz);
  }

  var res = vec4<f32>(-1.0, 0.0, 1.0, 0.0);
  if (shape == 0) {
    res = intersectBoxLocal(lo, ld, h, tMax);
  } else if (shape == 1) {
    res = intersectEllipsoidLocal(lo, ld, h, tMax);
  } else if (shape == 2) {
    res = intersectCylinderLocal(lo, ld, h, tMax);
  } else if (shape == 3) {
    res = intersectPrismLocal(lo, ld, h, tMax);
  } else {
    res = intersectConeLocal(lo, ld, h, tMax);
  }

  if (res.x > 0.0) {
    var wn = res.yzw;
    if (abs(rz) > 0.001) { wn = rotZ(wn, rz); }
    if (abs(rx) > 0.001) { wn = rotX(wn, rx); }
    wn = normalize(rotY(wn, yaw));
    return vec4<f32>(res.x, wn);
  }
  return res;
}

// ---- Fast Ray-AABB Slab Test for BVH ----

fn rayAABB(ro : vec3<f32>, invD : vec3<f32>, bmin : vec3<f32>, bmax : vec3<f32>, tMax : f32) -> f32 {
  let t0 = (bmin - ro) * invD;
  let t1 = (bmax - ro) * invD;
  let tminV = min(t0, t1);
  let tmaxV = max(t0, t1);
  let tNear = max(max(tminV.x, tminV.y), tminV.z);
  let tFar  = min(min(tmaxV.x, tmaxV.y), tmaxV.z);
  return select(1e9, max(tNear, 0.0), tFar >= max(tNear, 0.0) && tNear < tMax);
}

// ---- BVH Traversal (Closest Hit) ----

fn traceBVH(ro : vec3<f32>, rd : vec3<f32>, tMaxInit : f32) -> HitInfo {
  var hit : HitInfo;
  hit.t = tMaxInit;
  hit.hit = 0u;
  hit.fog = 2.0;

  let nodeCount = u32(u.counts.x);
  if (nodeCount == 0u) { return hit; }

  let invD = vec3<f32>(safeInv(rd.x), safeInv(rd.y), safeInv(rd.z));
  let root = bvhNodes[0];
  if (rayAABB(ro, invD, root.minAndFirst.xyz, root.maxAndCount.xyz, hit.t) >= hit.t) {
    return hit;
  }

  var stack : array<u32, 32>;
  var sp : i32 = 0;
  stack[0] = 0u;
  var hitPrimIdx : u32 = 0u;

  while (sp >= 0) {
    let idx = stack[sp];
    sp -= 1;
    let node = bvhNodes[idx];
    let count = u32(node.maxAndCount.w);

    if (count > 0u) {
      let first = u32(node.minAndFirst.w);
      for (var i = 0u; i < count; i++) {
        let pIdx = first + i;
        let prim = primitives[pIdx];
        let res = intersectPrimitive(ro, rd, prim, hit.t);
        if (res.x > 0.0 && res.x < hit.t) {
          hit.t = res.x;
          hit.normal = res.yzw;
          hit.hit = 3u;
          hitPrimIdx = pIdx;
        }
      }
    } else {
      let leftIdx = u32(node.minAndFirst.w);
      let rightIdx = leftIdx + 1u;
      let nL = bvhNodes[leftIdx];
      let nR = bvhNodes[rightIdx];
      let dL = rayAABB(ro, invD, nL.minAndFirst.xyz, nL.maxAndCount.xyz, hit.t);
      let dR = rayAABB(ro, invD, nR.minAndFirst.xyz, nR.maxAndCount.xyz, hit.t);

      // Push farther child first so nearer child is traversed first
      if (dL < hit.t && dR < hit.t) {
        if (dL < dR) {
          if (sp < 30) { sp += 1; stack[sp] = rightIdx; }
          if (sp < 30) { sp += 1; stack[sp] = leftIdx; }
        } else {
          if (sp < 30) { sp += 1; stack[sp] = leftIdx; }
          if (sp < 30) { sp += 1; stack[sp] = rightIdx; }
        }
      } else if (dL < hit.t) {
        if (sp < 30) { sp += 1; stack[sp] = leftIdx; }
      } else if (dR < hit.t) {
        if (sp < 30) { sp += 1; stack[sp] = rightIdx; }
      }
    }
  }

  if (hit.hit == 3u) {
    let prim = primitives[hitPrimIdx];
    hit.pos = ro + rd * hit.t;
    // Subtle procedural panel / metal grain micro-detail on 3D hulls & buildings
    let micro = (vnoise(hit.pos.xz * 6.5 + hit.pos.yy * 4.5) - 0.5) * 0.06;
    hit.albedo = clamp(prim.p2.xyz + vec3<f32>(micro), vec3<f32>(0.02), vec3<f32>(1.0));
    hit.roughness = prim.p2.w;
    hit.emissive = prim.p3.xyz;
    hit.metallic = prim.p3.w;
    hit.reflective = prim.p4.w;
    hit.fog = sampleTerrain(hit.pos.x, hit.pos.z).w;
  }
  return hit;
}

// ---- Any-Hit Shadow Traversal (Early Out!) ----

fn traceShadowBVH(ro : vec3<f32>, rd : vec3<f32>, maxDist : f32) -> bool {
  let nodeCount = u32(u.counts.x);
  if (nodeCount == 0u) { return false; }

  let invD = vec3<f32>(safeInv(rd.x), safeInv(rd.y), safeInv(rd.z));
  let root = bvhNodes[0];
  if (rayAABB(ro, invD, root.minAndFirst.xyz, root.maxAndCount.xyz, maxDist) >= maxDist) {
    return false;
  }

  var stack : array<u32, 32>;
  var sp : i32 = 0;
  stack[0] = 0u;

  while (sp >= 0) {
    let idx = stack[sp];
    sp -= 1;
    let node = bvhNodes[idx];
    let count = u32(node.maxAndCount.w);

    if (count > 0u) {
      let first = u32(node.minAndFirst.w);
      for (var i = 0u; i < count; i++) {
        let prim = primitives[first + i];
        // Ignore pure glow/explosion fireballs for shadow casting
        if (prim.p3.x + prim.p3.y + prim.p3.z > 4.5) { continue; }
        let res = intersectPrimitive(ro, rd, prim, maxDist);
        if (res.x > 0.002 && res.x < maxDist) {
          return true;
        }
      }
    } else {
      let leftIdx = u32(node.minAndFirst.w);
      let rightIdx = leftIdx + 1u;
      let nL = bvhNodes[leftIdx];
      let nR = bvhNodes[rightIdx];
      if (rayAABB(ro, invD, nL.minAndFirst.xyz, nL.maxAndCount.xyz, maxDist) < maxDist && sp < 30) {
        sp += 1; stack[sp] = leftIdx;
      }
      if (rayAABB(ro, invD, nR.minAndFirst.xyz, nR.maxAndCount.xyz, maxDist) < maxDist && sp < 30) {
        sp += 1; stack[sp] = rightIdx;
      }
    }
  }
  return false;
}

// ---- Terrain Heightfield + Water Intersection ----

fn traceTerrainAndWater(ro : vec3<f32>, rd : vec3<f32>, tMax : f32, waterTime : f32, rtxOn : bool) -> HitInfo {
  var hit : HitInfo;
  hit.t = tMax;
  hit.hit = 0u;
  hit.fog = 2.0;

  let worldW = u.mapInfo.x * u.mapInfo.z;
  let worldH = u.mapInfo.y * u.mapInfo.z;
  let waterY = u.mapInfo.w;

  // Clip ray to map bounding volume [0..worldW, -4..14, 0..worldH]
  let invD = vec3<f32>(safeInv(rd.x), safeInv(rd.y), safeInv(rd.z));
  let bmin = vec3<f32>(0.0, -4.0, 0.0);
  let bmax = vec3<f32>(worldW, 14.0, worldH);
  let t0 = (bmin - ro) * invD;
  let t1 = (bmax - ro) * invD;
  let tStart = max(0.01, max(max(min(t0.x, t1.x), min(t0.y, t1.y)), min(t0.z, t1.z)));
  let tEnd   = min(tMax, min(min(max(t0.x, t1.x), max(t0.y, t1.y)), max(t0.z, t1.z)));
  if (tStart >= tEnd) { return hit; }

  // Water plane analytic intersection
  var waterT = tEnd + 1.0;
  if (rd.y < -1e-4 && ro.y > waterY) {
    let wt = (waterY - ro.y) / rd.y;
    if (wt > tStart && wt < tEnd) {
      let wp = ro + rd * wt;
      if (wp.x >= 0.0 && wp.x <= worldW && wp.z >= 0.0 && wp.z <= worldH) {
        let th = sampleTerrainHeight(wp.x, wp.z);
        if (th < waterY + 0.04) {
          waterT = wt;
        }
      }
    }
  }

  // Adaptive step heightfield ray march
  var t = tStart;
  var prevT = t;
  var prevDiff = 1.0;
  let marchEnd = min(tEnd, waterT);
  let maxSteps = select(48, 76, u.rtFlags2.y > 0.5);

  for (var i = 0; i < maxSteps; i++) {
    if (t > marchEnd) { break; }
    let p = ro + rd * t;
    let h = sampleTerrainHeight(p.x, p.z);
    let diff = p.y - h;
    if (diff <= 0.0) {
      // 5 iterations binary refinement for razor-sharp 4K terrain silhouettes
      var lo = prevT;
      var hi = t;
      for (var j = 0; j < 5; j++) {
        let mid = 0.5 * (lo + hi);
        let mp = ro + rd * mid;
        if (mp.y - sampleTerrainHeight(mp.x, mp.z) > 0.0) { lo = mid; } else { hi = mid; }
      }
      hit.t = 0.5 * (lo + hi);
      hit.hit = 1u;
      hit.pos = ro + rd * hit.t;
      break;
    }
    prevT = t;
    prevDiff = diff;
    t += clamp(diff * 0.62, 0.35, 2.4);
  }

  // Check if water was hit before terrain
  if (waterT < hit.t && waterT < tEnd) {
    hit.t = waterT;
    hit.hit = 2u;
    hit.pos = ro + rd * waterT;
    let tSample = sampleTerrain(hit.pos.x, hit.pos.z);
    let depth = max(0.0, waterY - tSample.x);
    hit.normal = select(vec3<f32>(0.0, 1.0, 0.0), sampleWaterNormal(hit.pos.xz, waterTime), rtxOn);
    let shallow = vec3<f32>(0.08, 0.36, 0.42);
    let deep = vec3<f32>(0.02, 0.11, 0.22);
    let foam = smoothstep(0.32, 0.0, depth) * (0.65 + 0.35 * sin(waterTime * 3.0 + hit.pos.x * 2.0 + hit.pos.z * 2.0));
    hit.albedo = mix(mix(shallow, deep, clamp(depth * 0.85, 0.0, 1.0)), vec3<f32>(0.78, 0.88, 0.92), foam * 0.55);
    hit.roughness = select(0.35, 0.06, rtxOn);
    hit.metallic = 0.05;
    hit.reflective = select(0.0, 1.0, rtxOn);
    hit.emissive = vec3<f32>(0.0);
    hit.fog = tSample.w;
    return hit;
  }

  // Shade terrain material procedurally per biome
  if (hit.hit == 1u) {
    let tSample = sampleTerrain(hit.pos.x, hit.pos.z);
    let biome = i32(tSample.y + 0.5);
    let oreVal = tSample.z;
    hit.fog = tSample.w;
    hit.normal = sampleTerrainNormal(hit.pos.x, hit.pos.z);

    let n1 = fbm(hit.pos.xz * 0.32);
    let n2 = vnoise(hit.pos.xz * 2.6);
    hit.emissive = vec3<f32>(0.0);
    hit.metallic = 0.04;
    hit.reflective = 0.0;

    if (biome == 0) {
      // Quiet battlefield grass (calm natural ground so metallic units & VFX pop)
      hit.albedo = mix(vec3<f32>(0.15, 0.25, 0.11), vec3<f32>(0.23, 0.34, 0.14), n1) * (0.94 + 0.12 * n2);
      hit.roughness = 0.88;
    } else if (biome == 1) {
      // Industrial Concrete Base Pad with crisp expansion seams
      let gx = abs(fract(hit.pos.x * 0.5) - 0.5);
      let gz = abs(fract(hit.pos.z * 0.5) - 0.5);
      let seam = smoothstep(0.47, 0.495, max(gx, gz));
      hit.albedo = mix(vec3<f32>(0.38, 0.40, 0.42), vec3<f32>(0.22, 0.23, 0.25), seam) * (0.95 + 0.10 * n2);
      hit.roughness = 0.54;
      hit.metallic = 0.14;
    } else if (biome == 2) {
      // Wet Asphalt Road with rain-sheen specular reflections
      let dash = step(0.42, fract((hit.pos.x + hit.pos.z) * 0.35));
      let centerLine = smoothstep(0.14, 0.05, abs(fract(hit.pos.x * 0.25) - 0.5)) * dash * 0.35;
      hit.albedo = mix(vec3<f32>(0.15, 0.16, 0.18) * (0.92 + 0.14 * n2), vec3<f32>(0.76, 0.68, 0.28), centerLine);
      hit.roughness = select(0.72, mix(0.16, 0.48, n1), rtxOn);
      hit.metallic = 0.08;
      hit.reflective = select(0.0, smoothstep(0.50, 0.28, n1) * 0.62, rtxOn);
    } else if (biome == 3) {
      // Calm Golden Sand / Riverbank
      hit.albedo = mix(vec3<f32>(0.54, 0.46, 0.32), vec3<f32>(0.63, 0.54, 0.38), n1) * (0.94 + 0.10 * n2);
      hit.roughness = 0.84;
    } else if (biome == 5) {
      // Stratified Cliff Rock
      let strata = sin(hit.pos.y * 5.2 + n1 * 4.0) * 0.5 + 0.5;
      hit.albedo = mix(vec3<f32>(0.26, 0.25, 0.24), vec3<f32>(0.42, 0.39, 0.36), strata);
      hit.roughness = 0.86;
    } else if (biome == 6) {
      // Scorched blast crater with hot glowing embers!
      hit.albedo = mix(vec3<f32>(0.07, 0.06, 0.06), vec3<f32>(0.17, 0.12, 0.09), n1);
      hit.roughness = 0.92;
      let ember = smoothstep(0.70, 0.90, n2) * (0.7 + 0.3 * sin(waterTime * 5.0 + hit.pos.x));
      hit.emissive = vec3<f32>(1.6, 0.42, 0.06) * ember * select(0.0, 1.0, rtxOn);
    } else {
      hit.albedo = vec3<f32>(0.17, 0.28, 0.24);
      hit.roughness = 0.78;
    }

    // Wet Shoreline Sheen (photorealistic moisture darkening & specular reflections near water!)
    let shoreDist = hit.pos.y - waterY;
    if (shoreDist > -0.05 && shoreDist < 0.45) {
      let wetMask = smoothstep(0.45, 0.0, shoreDist);
      hit.albedo *= mix(1.0, 0.62, wetMask);
      if (rtxOn) {
        hit.roughness = mix(hit.roughness, 0.12, wetMask * 0.85);
        hit.reflective = max(hit.reflective, wetMask * 0.68);
      }
    }

    // Ore & Gem Ground Deposits (shimmering gold & crystalline gems!)
    if (oreVal > 0.04) {
      let isGem = oreVal > 1.5;
      let amount = select(oreVal, oreVal - 2.0, isGem);
      let sparkle = smoothstep(0.32, 0.72, vnoise(hit.pos.xz * 4.2));
      let mask = clamp(amount * (0.45 + 0.75 * sparkle), 0.0, 1.0);
      if (isGem) {
        hit.albedo = mix(hit.albedo, vec3<f32>(0.45, 0.92, 1.0), mask);
        hit.metallic = mix(hit.metallic, 0.85, mask);
        hit.roughness = mix(hit.roughness, 0.16, mask);
        hit.emissive += vec3<f32>(0.18, 0.65, 0.95) * mask * select(0.2, 0.85, rtxOn);
      } else {
        hit.albedo = mix(hit.albedo, vec3<f32>(0.96, 0.74, 0.16), mask);
        hit.metallic = mix(hit.metallic, 0.82, mask);
        hit.roughness = mix(hit.roughness, 0.22, mask);
        hit.emissive += vec3<f32>(0.48, 0.32, 0.04) * mask * select(0.1, 0.55, rtxOn);
      }
    }
  }

  return hit;
}

fn traceScene(ro : vec3<f32>, rd : vec3<f32>, tMax : f32, rtxOn : bool) -> HitInfo {
  var best = traceTerrainAndWater(ro, rd, tMax, u.camRight.w, rtxOn);
  let bvhHit = traceBVH(ro, rd, best.t);
  if (bvhHit.hit != 0u && bvhHit.t < best.t) {
    best = bvhHit;
  }
  return best;
}

// ---- Sky Dome with Sun Disc & Volumetric Atmosphere ----

fn sampleSky(rd : vec3<f32>, rtxOn : bool) -> vec3<f32> {
  let sunD = normalize(u.sunDir.xyz);
  let up = clamp(rd.y, 0.0, 1.0);
  let horizon = select(vec3<f32>(0.46, 0.58, 0.72), vec3<f32>(0.78, 0.68, 0.58), rtxOn);
  let zenith  = select(vec3<f32>(0.16, 0.30, 0.52), vec3<f32>(0.11, 0.24, 0.48), rtxOn);
  var sky = mix(horizon, zenith, pow(up, 0.52));

  let sunDot = max(dot(rd, sunD), 0.0);
  let sunHalo = pow(sunDot, 12.0) * 0.45 + pow(sunDot, 180.0) * 4.5;
  sky += u.sunColor.xyz * sunHalo * select(0.4, 1.0, rtxOn);

  // Subtle high-altitude clouds
  if (rd.y > 0.04) {
    let cloudUV = rd.xz / (rd.y + 0.18) * 1.4 + vec2<f32>(u.camRight.w * 0.012, 0.0);
    let c = smoothstep(0.48, 0.82, fbm(cloudUV));
    sky = mix(sky, vec3<f32>(0.98, 0.94, 0.88), c * 0.36 * smoothstep(0.04, 0.28, rd.y));
  }
  return sky;
}

// ---- Volumetric Prism & Tesla Beams along Ray ----

fn evalVolumetricBeams(ro : vec3<f32>, rd : vec3<f32>, tMax : f32, rtxOn : bool) -> vec3<f32> {
  let count = u32(u.counts.w);
  if (count == 0u) { return vec3<f32>(0.0); }
  var glow = vec3<f32>(0.0);
  let time = u.camRight.w;

  for (var i = 0u; i < count; i++) {
    let bm = beams[i];
    let a = bm.aWidth.xyz;
    let b = bm.bType.xyz;
    let width = bm.aWidth.w;
    let bType = bm.bType.w;
    let col = bm.colorIntensity.xyz;
    let intensity = bm.colorIntensity.w;

    // Closest distance between ray (ro, rd) and segment [a, b]
    let ba = b - a;
    let oa = ro - a;
    let baDotBa = max(dot(ba, ba), 1e-4);
    let baDotRd = dot(ba, rd);
    let oaDotBa = dot(oa, ba);
    let oaDotRd = dot(oa, rd);

    let denom = max(baDotBa - baDotRd * baDotRd, 1e-4);
    let s = clamp((baDotRd * oaDotRd - oaDotBa) / denom, 0.0, 1.0);
    let t = (s * baDotRd - oaDotRd);
    if (t > 0.05 && t < tMax) {
      let pRay = ro + rd * t;
      var pSeg = a + ba * s;
      // Electric Tesla / Lightning jagged plasma jitter
      if (bType > 0.5) {
        let jag = sin(s * 28.0 + time * 42.0 + f32(i) * 3.1) * 0.28 * sin(s * PI);
        pSeg.y += jag;
        pSeg.x += cos(s * 22.0 - time * 36.0) * 0.22 * sin(s * PI);
      }
      let dist = length(pRay - pSeg);
      let core = exp(-dist * dist / max(width * width * 0.28, 0.008));
      let halo = exp(-dist / max(width * 2.4, 0.25)) * select(0.2, 0.65, rtxOn);
      glow += (vec3<f32>(1.0, 0.98, 0.95) * core * 1.45 + col * halo) * intensity;
    }
  }
  return glow;
}

// ---- PBR Cook-Torrance Direct Lighting + Dynamic RT Lights ----

fn fresnelSchlick(cosTheta : f32, F0 : vec3<f32>) -> vec3<f32> {
  return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

fn evalPBRDirect(
  pos : vec3<f32>,
  N : vec3<f32>,
  V : vec3<f32>,
  L : vec3<f32>,
  radiance : vec3<f32>,
  albedo : vec3<f32>,
  roughness : f32,
  metallic : f32
) -> vec3<f32> {
  let NdotL = max(dot(N, L), 0.0);
  if (NdotL <= 0.0) { return vec3<f32>(0.0); }
  let H = normalize(V + L);
  let NdotV = max(dot(N, V), 0.001);
  let NdotH = max(dot(N, H), 0.0);
  let HdotV = max(dot(H, V), 0.0);

  let a = max(roughness * roughness, 0.02);
  let a2 = a * a;
  let denomD = NdotH * NdotH * (a2 - 1.0) + 1.0;
  let D = a2 / (PI * denomD * denomD + 1e-5);

  let k = (roughness + 1.0) * (roughness + 1.0) * 0.125;
  let G = (NdotV / (NdotV * (1.0 - k) + k)) * (NdotL / (NdotL * (1.0 - k) + k));

  let F0 = mix(vec3<f32>(0.04), albedo, metallic);
  let F = fresnelSchlick(HdotV, F0);
  let spec = (D * G * F) / (4.0 * NdotV * NdotL + 0.001);
  let kD = (vec3<f32>(1.0) - F) * (1.0 - metallic);

  return (kD * albedo / PI + spec) * radiance * NdotL;
}

fn evalDynamicLights(hit : HitInfo, V : vec3<f32>, rtxOn : bool, doLightShadow : bool) -> vec3<f32> {
  let lCount = u32(u.counts.z);
  var accum = vec3<f32>(0.0);
  for (var i = 0u; i < lCount; i++) {
    let l = lights[i];
    let toL = l.posRadius.xyz - hit.pos;
    let dist = length(toL);
    let rad = l.posRadius.w;
    if (dist >= rad || dist < 0.01) { continue; }
    let L = toL / dist;
    let atten = pow(clamp(1.0 - dist / rad, 0.0, 1.0), 2.0) / (1.0 + dist * dist * 0.08);
    let col = l.colorIntensity.xyz * l.colorIntensity.w * atten;
    if (rtxOn) {
      var vis = 1.0;
      if (doLightShadow && i < 6u && l.colorIntensity.w > 2.2) {
        if (traceShadowBVH(hit.pos + hit.normal * 0.08, L, dist - 0.35)) {
          vis = 0.22;
        }
      }
      accum += evalPBRDirect(hit.pos, hit.normal, V, L, col * vis, hit.albedo, hit.roughness, hit.metallic);
    } else {
      // Classic flat lighting only gets faint unshadowed diffuse
      accum += hit.albedo * col * max(dot(hit.normal, L), 0.0) * 0.22;
    }
  }
  return accum;
}

// ---- Cosine Hemisphere Sample for RTAO & RTGI ----

fn tangentBasis(N : vec3<f32>) -> mat3x3<f32> {
  let up = select(vec3<f32>(1.0, 0.0, 0.0), vec3<f32>(0.0, 0.0, 1.0), abs(N.z) < 0.99);
  let T = normalize(cross(up, N));
  let B = cross(N, T);
  return mat3x3<f32>(T, B, N);
}

fn cosineHemisphere(xi : vec2<f32>, N : vec3<f32>) -> vec3<f32> {
  let r = sqrt(xi.x);
  let phi = 2.0 * PI * xi.y;
  let local = vec3<f32>(r * cos(phi), r * sin(phi), sqrt(max(0.0, 1.0 - xi.x)));
  return normalize(tangentBasis(N) * local);
}

// ---- Full Shading Evaluation for Primary Hit ----

fn shadeHit(hit : HitInfo, rd : vec3<f32>, pix : vec2<f32>, rtxOn : bool) -> vec3<f32> {
  let V = -rd;
  let sunD = normalize(u.sunDir.xyz);
  let sunRad = u.sunColor.xyz * u.sunDir.w;
  let frameSeed = u.camUp.w * 0.75487766;
  let rnd = hash22(pix + vec2<f32>(frameSeed * 97.3, frameSeed * 53.1));

  // ---- CLASSIC RASTER / RTX OFF PATH ----
  if (!rtxOn) {
    let ndl = max(dot(hit.normal, sunD), 0.0);
    let H = normalize(V + sunD);
    let spec = pow(max(dot(hit.normal, H), 0.0), 18.0) * (0.15 + 0.35 * hit.metallic);
    let hemi = mix(vec3<f32>(0.18, 0.21, 0.25), vec3<f32>(0.36, 0.42, 0.50), hit.normal.y * 0.5 + 0.5);
    var col = hit.albedo * (hemi * 0.95 + sunRad * ndl * 0.65) + vec3<f32>(spec) * 0.35 + hit.emissive * 0.45;
    col += evalDynamicLights(hit, V, false, false);
    // Fog of war tint
    let fogScale = select(select(0.20, 0.52, hit.fog > 0.5), 1.0, hit.fog > 1.5);
    return col * fogScale;
  }

  // ---- FULL 4K RAY TRACING / RTX ON PATH ----
  let rtShadowsOn = u.rtFlags0.w > 0.5;
  let rtReflOn    = u.rtFlags1.x > 0.5;
  let rtGIOn      = u.rtFlags1.y > 0.5;
  let rtAOOn      = u.rtFlags1.z > 0.5;
  let quality     = u.rtFlags2.y; // 0=perf, 1=high, 2=ultra

  // 1. Ray-Traced Soft Sun Shadow (jittered sun cone + BVH + terrain self-shadow!)
  var sunVis = 1.0;
  if (rtShadowsOn && dot(hit.normal, sunD) > 0.01) {
    let jitter = (rnd - vec2<f32>(0.5)) * 0.028;
    let sunBasis = tangentBasis(sunD);
    let softSunDir = normalize(sunD + sunBasis[0] * jitter.x + sunBasis[1] * jitter.y);
    let shadowOrigin = hit.pos + hit.normal * 0.08;
    if (traceShadowBVH(shadowOrigin, softSunDir, 75.0)) {
      sunVis = 0.08;
    } else {
      // Quick terrain cliff shadow check (4 steps)
      for (var s = 1; s <= 4; s++) {
        let sp = shadowOrigin + softSunDir * (f32(s) * 2.2);
        if (sp.y < sampleTerrainHeight(sp.x, sp.z) - 0.12) {
          sunVis = 0.12;
          break;
        }
      }
    }
  }

  // 2. Ray-Traced Ambient Occlusion (RTAO) contact shadows
  var ao = 1.0;
  if (rtAOOn && hit.hit != 2u) {
    let aoSamples = select(1, 2, quality > 0.5);
    var occ = 0.0;
    for (var s = 0; s < aoSamples; s++) {
      let r2 = hash22(pix + vec2<f32>(f32(s) * 19.7 + frameSeed * 31.1, f32(s) * 41.3));
      let aoDir = cosineHemisphere(r2, hit.normal);
      if (traceShadowBVH(hit.pos + hit.normal * 0.06, aoDir, 2.35)) {
        occ += 1.0;
      }
    }
    ao = 1.0 - (occ / f32(aoSamples)) * 0.68;
  }

  // Direct Sun PBR + Dynamic RT Lights (Prism, Tesla, Explosions, Lamps)
  var color = hit.emissive;
  color += evalPBRDirect(hit.pos, hit.normal, V, sunD, sunRad * sunVis, hit.albedo, hit.roughness, hit.metallic);
  color += evalDynamicLights(hit, V, true, rtShadowsOn && quality > 0.5);

  // Sky hemisphere ambient modulated by RTAO
  let skyAmb = mix(vec3<f32>(0.12, 0.14, 0.16), vec3<f32>(0.34, 0.46, 0.64), hit.normal.y * 0.5 + 0.5);
  color += hit.albedo * skyAmb * u.sunColor.w * ao * (1.0 - hit.metallic * 0.65);

  // 3. Ray-Traced Specular Reflections (Water Fresnel, Chrome Mirrors, Metallic Hulls, Wet Roads!)
  let F0 = mix(vec3<f32>(0.04), hit.albedo, hit.metallic);
  let NdotV = max(dot(hit.normal, V), 0.001);
  let fresnel = fresnelSchlick(NdotV, F0);
  let reflStrength = select(
    max(hit.metallic * (1.0 - hit.roughness * 0.8), hit.reflective * 0.72),
    0.95,
    hit.hit == 2u
  );

  if (rtReflOn && reflStrength > 0.16) {
    let roughJitter = (cosineHemisphere(rnd, hit.normal) - hit.normal) * hit.roughness * 0.22;
    let reflDir = normalize(reflect(rd, hit.normal) + roughJitter);
    let reflOrigin = hit.pos + hit.normal * 0.09;
    let reflHit = traceScene(reflOrigin, reflDir, 130.0, true);
    var reflCol = vec3<f32>(0.0);

    if (reflHit.hit == 0u) {
      reflCol = sampleSky(reflDir, true);
    } else {
      // Shade reflection bounce (including dynamic lights & emissive hulls/crystals!)
      let rNdl = max(dot(reflHit.normal, sunD), 0.0);
      var rVis = 1.0;
      if (rtShadowsOn && u.rtFlags2.x > 1.5 && rNdl > 0.05) {
        if (traceShadowBVH(reflHit.pos + reflHit.normal * 0.08, sunD, 45.0)) { rVis = 0.2; }
      }
      reflCol = reflHit.emissive
        + reflHit.albedo * (vec3<f32>(0.18, 0.24, 0.34) + sunRad * rNdl * rVis * 0.9)
        + evalDynamicLights(reflHit, -reflDir, true, false);
      // 2nd bounce sky glint for ultra-glossy mirrors on water
      if (u.rtFlags2.x > 1.5 && reflHit.reflective > 0.5) {
        reflCol += sampleSky(reflect(reflDir, reflHit.normal), true) * 0.35;
      }
    }
    // Add volumetric Prism beams & Tesla arcs visible inside water & chrome reflections!
    let reflMaxT = select(130.0, reflHit.t, reflHit.hit != 0u);
    reflCol += evalVolumetricBeams(reflOrigin, reflDir, reflMaxT, true);

    if (hit.hit == 2u) {
      // Water physically blends refracted depth color and Fresnel ray-traced reflection
      let waterFresnel = 0.04 + 0.94 * pow(1.0 - NdotV, 4.2);
      color = mix(color * 0.55, reflCol, clamp(waterFresnel * 1.15, 0.18, 0.96));
    } else {
      color += reflCol * fresnel * reflStrength * (1.0 - hit.roughness * 0.65);
    }
  }

  // 4. Ray-Traced Global Illumination (RTGI) — Indirect Color & Emissive Bounce!
  if (rtGIOn && hit.hit != 2u) {
    let giRnd = hash22(pix * 1.37 + vec2<f32>(frameSeed * 71.9, frameSeed * 19.3));
    let giDir = cosineHemisphere(giRnd, hit.normal);
    let giHit = traceBVH(hit.pos + hit.normal * 0.10, giDir, 18.0);
    if (giHit.hit == 3u) {
      let giSun = max(dot(giHit.normal, sunD), 0.0);
      let bounceRad = min(giHit.emissive * 1.25 + giHit.albedo * sunRad * giSun * 0.55, vec3<f32>(1.85));
      color += hit.albedo * bounceRad * (1.0 - hit.metallic) * 0.42;
    } else {
      // Warm ground/sky indirect bounce
      let skyGI = mix(vec3<f32>(0.24, 0.21, 0.16), vec3<f32>(0.20, 0.30, 0.46), clamp(giDir.y * 0.5 + 0.5, 0.0, 1.0));
      color += hit.albedo * skyGI * 0.18 * ao;
    }
  }

  // Fog of War visibility
  let fogScale = select(select(0.16, 0.48, hit.fog > 0.5), 1.0, hit.fog > 1.5);
  return color * fogScale;
}

@compute @workgroup_size(8, 8)
fn raytrace_main(@builtin(global_invocation_id) gid : vec3<u32>) {
  let w = u32(u.resolution.x);
  let h = u32(u.resolution.y);
  if (gid.x >= w || gid.y >= h) { return; }

  let px = vec2<f32>(f32(gid.x), f32(gid.y));
  let uv = (px + vec2<f32>(0.5)) * u.resolution.zw;

  // Determine RTX ON vs OFF for this pixel (supports Live Split-Screen Comparator!)
  let globalRtx = u.rtFlags0.x > 0.5;
  let splitOn   = u.rtFlags0.y > 0.5;
  let splitX    = u.rtFlags0.z;
  let rtxOn     = select(globalRtx, uv.x >= splitX, splitOn);

  // Subtle sub-pixel Halton/R2 jitter when temporally accumulating
  let blend = u.rtFlags2.z;
  var jitter = vec2<f32>(0.0);
  if (rtxOn && blend < 0.85) {
    let j = hash22(px + vec2<f32>(u.camUp.w * 13.7, u.camUp.w * 29.3)) - vec2<f32>(0.5);
    jitter = j * 0.55 * u.resolution.zw;
  }

  let ndc = vec2<f32>((uv.x + jitter.x) * 2.0 - 1.0, 1.0 - (uv.y + jitter.y) * 2.0);
  let rd = normalize(
    u.camFwd.xyz
    + u.camRight.xyz * (ndc.x * u.camFwd.w * u.camPos.w)
    + u.camUp.xyz    * (ndc.y * u.camPos.w)
  );
  let ro = u.camPos.xyz;

  // Primary Ray
  let hit = traceScene(ro, rd, MAX_DIST, rtxOn);

  var col = vec3<f32>(0.0);
  var hitDepth = MAX_DIST;
  if (hit.hit == 0u) {
    col = sampleSky(rd, rtxOn);
  } else {
    hitDepth = hit.t;
    col = shadeHit(hit, rd, px, rtxOn);
    // Atmospheric aerial perspective + subtle volumetric sun god-ray scatter
    let fogAmt = 1.0 - exp(-hit.t * hit.t * 0.000038);
    let sunScatter = pow(max(dot(rd, normalize(u.sunDir.xyz)), 0.0), 6.0);
    let atmCol = mix(vec3<f32>(0.42, 0.54, 0.68), u.sunColor.xyz * 0.95, sunScatter * select(0.1, 0.55, rtxOn));
    col = mix(col, atmCol, clamp(fogAmt * select(0.35, 0.72, rtxOn), 0.0, 0.78));
  }

  // Volumetric Prism Lasers, Tesla Arcs & Sun God-Rays
  col += evalVolumetricBeams(ro, rd, hitDepth, rtxOn);
  if (rtxOn && u.rtFlags1.w > 0.5) {
    let sunAmt = pow(max(dot(rd, normalize(u.sunDir.xyz)), 0.0), 10.0);
    col += u.sunColor.xyz * sunAmt * 0.14 * clamp(hitDepth / 90.0, 0.2, 1.0);
  }

  col = clamp(col, vec3<f32>(0.0), vec3<f32>(24.0));

  // Temporal Accumulation (clamp-rejected exponential moving average for crisp noise-free 4K!)
  let idx = gid.y * w + gid.x;
  let prevPacked = accumBuffer[idx];
  let prevRG = unpack2x16float(prevPacked.x);
  let prevBA = unpack2x16float(prevPacked.y);
  let prevCol = vec3<f32>(prevRG.x, prevRG.y, prevBA.x);
  let prevDepth = prevBA.y;

  var finalCol = col;
  if (rtxOn && blend < 0.98) {
    let depthDiff = abs(prevDepth - hitDepth) / max(hitDepth, 1.0);
    let colDiff = length(col - prevCol) / (length(col) + 0.25);
    let alpha = clamp(blend + smoothstep(0.06, 0.25, depthDiff) * 0.85 + smoothstep(0.35, 1.1, colDiff) * 0.65, blend, 1.0);
    finalCol = mix(prevCol, col, alpha);
  }

  accumBuffer[idx] = vec2<u32>(
    pack2x16float(vec2<f32>(finalCol.r, finalCol.g)),
    pack2x16float(vec2<f32>(finalCol.b, hitDepth))
  );
}
`;

export const PRESENT_POST_WGSL = /* wgsl */ `
struct Uniforms {
  camPos     : vec4<f32>,
  camFwd     : vec4<f32>,
  camRight   : vec4<f32>,
  camUp      : vec4<f32>,
  resolution : vec4<f32>,
  mapInfo    : vec4<f32>,
  counts     : vec4<f32>,
  rtFlags0   : vec4<f32>, // rtxEnabled, splitEnabled, splitX, rtShadows
  rtFlags1   : vec4<f32>, // rtReflections, rtGI, rtAO, volumetricBloom
  rtFlags2   : vec4<f32>,
  sunDir     : vec4<f32>,
  sunColor   : vec4<f32>,
};

@group(0) @binding(0) var<uniform> u : Uniforms;
@group(0) @binding(1) var<storage, read> accumBuffer : array<vec2<u32>>;

struct VSOut {
  @builtin(position) pos : vec4<f32>,
  @location(0) uv : vec2<f32>,
};

@vertex
fn present_vs(@builtin(vertex_index) vid : u32) -> VSOut {
  var positions = array<vec2<f32>, 3>(
    vec2<f32>(-1.0, -1.0),
    vec2<f32>( 3.0, -1.0),
    vec2<f32>(-1.0,  3.0)
  );
  let p = positions[vid];
  var out : VSOut;
  out.pos = vec4<f32>(p, 0.0, 1.0);
  out.uv = vec2<f32>(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
  return out;
}

fn loadHDR(x : i32, y : i32, w : i32, h : i32) -> vec4<f32> {
  let cx = clamp(x, 0, w - 1);
  let cy = clamp(y, 0, h - 1);
  let packed = accumBuffer[cy * w + cx];
  let rg = unpack2x16float(packed.x);
  let ba = unpack2x16float(packed.y);
  return vec4<f32>(rg.x, rg.y, ba.x, ba.y);
}

fn acesFilmic(x : vec3<f32>) -> vec3<f32> {
  let a = 2.51;
  let b = 0.03;
  let c = 2.43;
  let d = 0.59;
  let e = 0.14;
  return clamp((x * (a * x + b)) / (x * (c * x + d) + e), vec3<f32>(0.0), vec3<f32>(1.0));
}

@fragment
fn present_fs(in : VSOut) -> @location(0) vec4<f32> {
  let w = i32(u.resolution.x);
  let h = i32(u.resolution.y);
  let ix = i32(in.uv.x * u.resolution.x);
  let iy = i32(in.uv.y * u.resolution.y);

  let center = loadHDR(ix, iy, w, h);
  let globalRtx = u.rtFlags0.x > 0.5;
  let splitOn   = u.rtFlags0.y > 0.5;
  let splitX    = u.rtFlags0.z;
  let rtxOn     = select(globalRtx, in.uv.x >= splitX, splitOn);

  var col = center.rgb;

  if (rtxOn) {
    // Edge-Aware 3x3 Cross-Bilateral Denoise (preserves crisp 4K tank & UI edges)
    var sumCol = center.rgb * 2.0;
    var sumW = 2.0;
    let cDepth = max(center.w, 1.0);
    let cLum = dot(center.rgb, vec3<f32>(0.299, 0.587, 0.114));

    var offsets = array<vec2<i32>, 4>(
      vec2<i32>(-1, 0), vec2<i32>(1, 0), vec2<i32>(0, -1), vec2<i32>(0, 1)
    );
    for (var i = 0; i < 4; i++) {
      let s = loadHDR(ix + offsets[i].x, iy + offsets[i].y, w, h);
      let dDiff = abs(s.w - cDepth) / cDepth;
      let lDiff = abs(dot(s.rgb, vec3<f32>(0.299, 0.587, 0.114)) - cLum);
      let wt = exp(-dDiff * 24.0 - lDiff * 4.5);
      sumCol += s.rgb * wt;
      sumW += wt;
    }
    col = sumCol / sumW;

    // HDR Volumetric Bloom around glowing Prism beams, Tesla arcs & explosions
    if (u.rtFlags1.w > 0.5) {
      var bloom = vec3<f32>(0.0);
      var bOff = array<vec2<i32>, 8>(
        vec2<i32>(-3, 0), vec2<i32>(3, 0), vec2<i32>(0, -3), vec2<i32>(0, 3),
        vec2<i32>(-5, -5), vec2<i32>(5, -5), vec2<i32>(-5, 5), vec2<i32>(5, 5)
      );
      for (var i = 0; i < 8; i++) {
        let s = loadHDR(ix + bOff[i].x, iy + bOff[i].y, w, h).rgb;
        bloom += max(s - vec3<f32>(1.05), vec3<f32>(0.0));
      }
      col += bloom * 0.065;
    }

    // ACES Filmic Tonemapping + Crisp Contrast + Subtle Cinema Vignette
    col = acesFilmic(col * 1.12);
    let vig = 1.0 - dot(in.uv - vec2<f32>(0.5), in.uv - vec2<f32>(0.5)) * 0.28;
    col *= clamp(vig, 0.78, 1.0);
  } else {
    // Classic RTX OFF: simple clamp + slightly flatter vintage saturation
    let luma = dot(col, vec3<f32>(0.299, 0.587, 0.114));
    col = mix(vec3<f32>(luma), col, 0.85);
    col = clamp(col * 0.92, vec3<f32>(0.0), vec3<f32>(1.0));
  }

  // Gamma encode to sRGB
  col = pow(clamp(col, vec3<f32>(0.0), vec3<f32>(1.0)), vec3<f32>(1.0 / 2.2));

  // Glowing Split-Screen RTX Comparator Divider Line
  if (splitOn) {
    let distPx = abs(in.uv.x - splitX) * u.resolution.x;
    if (distPx < 2.2) {
      col = mix(vec3<f32>(0.25, 0.92, 1.0), vec3<f32>(1.0, 0.95, 0.7), smoothstep(2.2, 0.0, distPx));
    } else if (distPx < 10.0) {
      let halo = exp(-distPx * 0.35) * 0.45;
      col = clamp(col + vec3<f32>(0.12, 0.65, 0.95) * halo, vec3<f32>(0.0), vec3<f32>(1.0));
    }
  }

  return vec4<f32>(col, 1.0);
}
`;
