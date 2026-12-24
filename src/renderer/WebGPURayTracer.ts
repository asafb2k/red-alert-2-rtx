// ============================================================================
// Red Alert 2: RTX — WebGPU 4K Real-Time Ray Tracing Backend
// Manages GPUDevice, Compute Ray Tracing Pipeline, Present/Denoise Pipeline,
// packed f16 HDR temporal accumulation buffer, and per-frame BVH/Scene uploads.
// ============================================================================

import type { RTSettings } from '../shared/types';
import {
  FLOATS_PER_BEAM,
  FLOATS_PER_LIGHT,
  FLOATS_PER_NODE,
  FLOATS_PER_PRIM,
  MAX_BEAMS,
  MAX_BVH_NODES,
  MAX_LIGHTS,
  MAX_PRIMITIVES,
  type PackedScene,
} from './bvh';
import type { CameraBasis } from './camera';
import { PRESENT_POST_WGSL, RAYTRACE_COMPUTE_WGSL } from './wgsl/sceneTrace';

const UNIFORM_FLOATS = 48; // 12 * vec4<f32> = 192 bytes

export class WebGPURayTracer {
  private device: GPUDevice | null = null;
  private context: GPUCanvasContext | null = null;
  private format: GPUTextureFormat = 'bgra8unorm';

  private computePipeline: GPUComputePipeline | null = null;
  private presentPipeline: GPURenderPipeline | null = null;

  private uniformBuffer: GPUBuffer | null = null;
  private terrainBuffer: GPUBuffer | null = null;
  private bvhBuffer: GPUBuffer | null = null;
  private primBuffer: GPUBuffer | null = null;
  private lightBuffer: GPUBuffer | null = null;
  private beamBuffer: GPUBuffer | null = null;
  private accumBuffer: GPUBuffer | null = null;

  private computeBindGroup: GPUBindGroup | null = null;
  private presentBindGroup: GPUBindGroup | null = null;

  private uniformScratch = new Float32Array(UNIFORM_FLOATS);
  private width = 0;
  private height = 0;
  private terrainByteSize = 0;
  private frameIndex = 0;
  private deviceLost = false;

  public async init(canvas: HTMLCanvasElement, width: number, height: number): Promise<boolean> {
    try {
      if (typeof navigator === 'undefined' || !navigator.gpu) {
        return false;
      }

      const adapter = await navigator.gpu.requestAdapter({
        powerPreference: 'high-performance',
      });
      if (!adapter) return false;

      const device = await adapter.requestDevice();
      this.device = device;
      this.deviceLost = false;
      device.lost.then(() => {
        this.deviceLost = true;
      });

      const ctx = canvas.getContext('webgpu');
      if (!ctx) return false;
      this.context = ctx;
      this.format = navigator.gpu.getPreferredCanvasFormat();

      canvas.width = Math.max(1, width);
      canvas.height = Math.max(1, height);
      this.width = canvas.width;
      this.height = canvas.height;

      ctx.configure({
        device,
        format: this.format,
        alphaMode: 'opaque',
      });

      // Compile & validate WGSL modules before building pipelines
      const computeModule = device.createShaderModule({
        label: 'RA2-RTX Compute RayTracer',
        code: RAYTRACE_COMPUTE_WGSL,
      });
      const computeInfo = await computeModule.getCompilationInfo();
      if (computeInfo.messages.some((m) => m.type === 'error')) {
        console.warn('[WebGPURayTracer] Compute WGSL error:', computeInfo.messages);
        this.dispose();
        return false;
      }

      const presentModule = device.createShaderModule({
        label: 'RA2-RTX Present Post-Process',
        code: PRESENT_POST_WGSL,
      });
      const presentInfo = await presentModule.getCompilationInfo();
      if (presentInfo.messages.some((m) => m.type === 'error')) {
        console.warn('[WebGPURayTracer] Present WGSL error:', presentInfo.messages);
        this.dispose();
        return false;
      }

      this.computePipeline = await device.createComputePipelineAsync({
        label: 'RA2-RTX Compute Pipeline',
        layout: 'auto',
        compute: {
          module: computeModule,
          entryPoint: 'raytrace_main',
        },
      });

      this.presentPipeline = await device.createRenderPipelineAsync({
        label: 'RA2-RTX Present Pipeline',
        layout: 'auto',
        vertex: {
          module: presentModule,
          entryPoint: 'present_vs',
        },
        fragment: {
          module: presentModule,
          entryPoint: 'present_fs',
          targets: [{ format: this.format }],
        },
        primitive: {
          topology: 'triangle-list',
        },
      });

      this.allocateStaticBuffers();
      this.allocateTerrainBuffer(64 * 64 * 4 * 4);
      this.allocateAccumBuffer(this.width, this.height);
      this.rebuildBindGroups();

      return true;
    } catch (err) {
      console.warn('[WebGPURayTracer] Initialization failed, falling back to WebGL2 RT:', err);
      this.dispose();
      return false;
    }
  }

  public isHealthy(): boolean {
    return !this.deviceLost && this.device !== null && this.context !== null;
  }

  public resize(canvas: HTMLCanvasElement, width: number, height: number): void {
    const w = Math.max(1, Math.floor(width));
    const h = Math.max(1, Math.floor(height));
    if (w === this.width && h === this.height) return;

    canvas.width = w;
    canvas.height = h;
    this.width = w;
    this.height = h;
    this.frameIndex = 0;

    if (!this.device || !this.context) return;
    this.context.configure({
      device: this.device,
      format: this.format,
      alphaMode: 'opaque',
    });
    this.allocateAccumBuffer(w, h);
    this.rebuildBindGroups();
  }

  public render(
    scene: PackedScene,
    basis: CameraBasis,
    settings: RTSettings,
    time: number,
    cameraMoved: boolean
  ): boolean {
    if (!this.device || !this.context || !this.computePipeline || !this.presentPipeline || this.deviceLost) {
      return false;
    }

    // Reallocate terrain buffer if map dimensions grew
    const neededTerrainBytes = Math.max(256, scene.terrainData.byteLength);
    if (neededTerrainBytes !== this.terrainByteSize) {
      this.allocateTerrainBuffer(neededTerrainBytes);
      this.rebuildBindGroups();
    }

    this.frameIndex++;
    const temporalBlend = cameraMoved
      ? 0.86
      : settings.qualityPreset === 'ultra'
        ? 0.28
        : settings.qualityPreset === 'high'
          ? 0.36
          : 0.55;

    const qualityLevel =
      settings.qualityPreset === 'ultra' ? 2.0 : settings.qualityPreset === 'high' ? 1.0 : 0.0;

    // Fill uniform buffer (12 * vec4<f32>)
    const u = this.uniformScratch;
    u[0] = basis.eye.x; u[1] = basis.eye.y; u[2] = basis.eye.z; u[3] = basis.tanHalfFov;
    u[4] = basis.forward.x; u[5] = basis.forward.y; u[6] = basis.forward.z; u[7] = basis.aspect;
    u[8] = basis.right.x; u[9] = basis.right.y; u[10] = basis.right.z; u[11] = time;
    u[12] = basis.up.x; u[13] = basis.up.y; u[14] = basis.up.z; u[15] = this.frameIndex;
    u[16] = this.width; u[17] = this.height; u[18] = 1 / this.width; u[19] = 1 / this.height;
    u[20] = scene.terrainWidth; u[21] = scene.terrainHeight; u[22] = scene.tileSize; u[23] = scene.waterLevel;
    u[24] = scene.nodeCount; u[25] = scene.primitiveCount; u[26] = scene.lightCount; u[27] = scene.beamCount;
    u[28] = settings.rtxEnabled ? 1 : 0;
    u[29] = settings.splitScreenEnabled ? 1 : 0;
    u[30] = settings.splitScreenX;
    u[31] = settings.rtShadows ? 1 : 0;
    u[32] = settings.rtReflections ? 1 : 0;
    u[33] = settings.rtGI ? 1 : 0;
    u[34] = settings.rtAO ? 1 : 0;
    u[35] = settings.volumetricBloom ? 1 : 0;
    u[36] = settings.maxBounces;
    u[37] = qualityLevel;
    u[38] = temporalBlend;
    u[39] = 0;
    // Dramatic golden-hour sunlit angle for crisp long shadows & water reflections
    u[40] = 0.56; u[41] = 0.64; u[42] = 0.52; u[43] = 3.25;
    u[44] = 1.0; u[45] = 0.93; u[46] = 0.80; u[47] = 0.42;

    const q = this.device.queue;
    q.writeBuffer(this.uniformBuffer!, 0, u);
    q.writeBuffer(this.terrainBuffer!, 0, scene.terrainData.buffer, scene.terrainData.byteOffset, scene.terrainData.byteLength);

    if (scene.nodeCount > 0) {
      q.writeBuffer(
        this.bvhBuffer!,
        0,
        scene.bvhData.buffer,
        scene.bvhData.byteOffset,
        scene.nodeCount * FLOATS_PER_NODE * 4
      );
    }
    if (scene.primitiveCount > 0) {
      q.writeBuffer(
        this.primBuffer!,
        0,
        scene.primData.buffer,
        scene.primData.byteOffset,
        scene.primitiveCount * FLOATS_PER_PRIM * 4
      );
    }
    if (scene.lightCount > 0) {
      q.writeBuffer(
        this.lightBuffer!,
        0,
        scene.lightData.buffer,
        scene.lightData.byteOffset,
        scene.lightCount * FLOATS_PER_LIGHT * 4
      );
    }
    if (scene.beamCount > 0) {
      q.writeBuffer(
        this.beamBuffer!,
        0,
        scene.beamData.buffer,
        scene.beamData.byteOffset,
        scene.beamCount * FLOATS_PER_BEAM * 4
      );
    }

    const encoder = this.device.createCommandEncoder({ label: 'RA2-RTX Frame' });

    // Pass 1: 4K Compute Ray Tracing
    const computePass = encoder.beginComputePass({ label: 'RayTrace Compute' });
    computePass.setPipeline(this.computePipeline);
    computePass.setBindGroup(0, this.computeBindGroup!);
    computePass.dispatchWorkgroups(Math.ceil(this.width / 8), Math.ceil(this.height / 8), 1);
    computePass.end();

    // Pass 2: Bilateral Denoise + Bloom + ACES Tonemap + Split-Screen Present
    const targetView = this.context.getCurrentTexture().createView();
    const renderPass = encoder.beginRenderPass({
      label: 'Present Pass',
      colorAttachments: [
        {
          view: targetView,
          loadOp: 'clear',
          storeOp: 'store',
          clearValue: { r: 0.04, g: 0.07, b: 0.12, a: 1 },
        },
      ],
    });
    renderPass.setPipeline(this.presentPipeline);
    renderPass.setBindGroup(0, this.presentBindGroup!);
    renderPass.draw(3, 1, 0, 0);
    renderPass.end();

    q.submit([encoder.finish()]);
    return true;
  }

  public dispose(): void {
    this.uniformBuffer?.destroy();
    this.terrainBuffer?.destroy();
    this.bvhBuffer?.destroy();
    this.primBuffer?.destroy();
    this.lightBuffer?.destroy();
    this.beamBuffer?.destroy();
    this.accumBuffer?.destroy();
    this.uniformBuffer = null;
    this.terrainBuffer = null;
    this.bvhBuffer = null;
    this.primBuffer = null;
    this.lightBuffer = null;
    this.beamBuffer = null;
    this.accumBuffer = null;
    this.computeBindGroup = null;
    this.presentBindGroup = null;
    this.computePipeline = null;
    this.presentPipeline = null;
    this.context = null;
    this.device?.destroy();
    this.device = null;
  }

  private allocateStaticBuffers(): void {
    const dev = this.device!;
    this.uniformBuffer = dev.createBuffer({
      label: 'Uniforms',
      size: UNIFORM_FLOATS * 4,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    });
    this.bvhBuffer = dev.createBuffer({
      label: 'BVH Nodes',
      size: MAX_BVH_NODES * FLOATS_PER_NODE * 4,
      usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST,
    });
    this.primBuffer = dev.createBuffer({
      label: 'Primitives',
      size: MAX_PRIMITIVES * FLOATS_PER_PRIM * 4,
      usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST,
    });
    this.lightBuffer = dev.createBuffer({
      label: 'Dynamic Lights',
      size: MAX_LIGHTS * FLOATS_PER_LIGHT * 4,
      usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST,
    });
    this.beamBuffer = dev.createBuffer({
      label: 'Volumetric Beams',
      size: MAX_BEAMS * FLOATS_PER_BEAM * 4,
      usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST,
    });
  }

  private allocateTerrainBuffer(byteSize: number): void {
    this.terrainBuffer?.destroy();
    this.terrainByteSize = byteSize;
    this.terrainBuffer = this.device!.createBuffer({
      label: 'Terrain Data',
      size: byteSize,
      usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST,
    });
  }

  private allocateAccumBuffer(width: number, height: number): void {
    this.accumBuffer?.destroy();
    // 8 bytes per pixel (vec2<u32> holding packed f16 RGBA) -> 66.35 MB at 3840x2160!
    const byteSize = Math.max(64, width * height * 8);
    this.accumBuffer = this.device!.createBuffer({
      label: 'HDR Accumulation Buffer',
      size: byteSize,
      usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST,
    });
  }

  private rebuildBindGroups(): void {
    if (!this.device || !this.computePipeline || !this.presentPipeline) return;
    this.computeBindGroup = this.device.createBindGroup({
      label: 'Compute BindGroup',
      layout: this.computePipeline.getBindGroupLayout(0),
      entries: [
        { binding: 0, resource: { buffer: this.uniformBuffer! } },
        { binding: 1, resource: { buffer: this.terrainBuffer! } },
        { binding: 2, resource: { buffer: this.bvhBuffer! } },
        { binding: 3, resource: { buffer: this.primBuffer! } },
        { binding: 4, resource: { buffer: this.lightBuffer! } },
        { binding: 5, resource: { buffer: this.beamBuffer! } },
        { binding: 6, resource: { buffer: this.accumBuffer! } },
      ],
    });

    this.presentBindGroup = this.device.createBindGroup({
      label: 'Present BindGroup',
      layout: this.presentPipeline.getBindGroupLayout(0),
      entries: [
        { binding: 0, resource: { buffer: this.uniformBuffer! } },
        { binding: 1, resource: { buffer: this.accumBuffer! } },
      ],
    });
  }
}
