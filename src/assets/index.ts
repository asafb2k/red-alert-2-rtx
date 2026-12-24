// ============================================================================
// Red Alert 2: RTX — Procedural 3D Art, Material, Texture, Map & Icon Barrel
// 100% From-Scratch Asset Forge — ZERO external images, meshes, or textures!
// ============================================================================

export {
  PBR_MATERIALS,
  getMaterialDef,
  getAllMaterials,
  getProceduralTextures,
  generateTerrainPBRTextures,
  generateBiomePBRTexture,
  generateWaterRippleNormalMap,
  generateBrushedMetalTexture,
  generateNoiseLUT,
  buildNormalMapFromHeight,
  createSeededRandom,
  valueNoise2D,
  tileableValueNoise,
  fbm2D,
  tileableFbm2D,
  ridgedNoise2D,
  type ProceduralTextureSet,
  type ProceduralTextureBundle,
} from './ProceduralTextures';

export {
  UNIT_BLUEPRINTS,
  GI_DEPLOYED_BLUEPRINT,
  getUnitBlueprint,
} from './UnitBlueprints';

export {
  BUILDING_BLUEPRINTS,
  PROP_BLUEPRINTS,
  getBuildingBlueprint,
  getPropBlueprint,
} from './BuildingBlueprints';

export {
  DEFAULT_MAP_WIDTH,
  DEFAULT_MAP_HEIGHT,
  DEFAULT_TILE_SIZE,
  DEFAULT_WATER_LEVEL,
  generateSkirmishMap,
  generateShowcaseMap,
  getTerrainCell,
  sampleTerrainHeight,
} from './MapGenerator';

export {
  renderEntityIcon,
  renderEntityIconSVG,
  preloadAllIcons,
} from './IconRenderer';
