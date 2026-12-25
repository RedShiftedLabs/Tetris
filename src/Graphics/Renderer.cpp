#include "Renderer.h"
#include "Shader.h"
#include <SDL3/SDL_log.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <map>
#include <optional>

namespace {
  constexpr uint32_t kInitialQuadCapacity = 4096;
  constexpr uint32_t kInitialUiCapacity = 256;
  constexpr uint32_t kInitialSnowCapacity = 512;
  constexpr uint32_t kBlockTexSize = 64;
  constexpr uint32_t kBlockArrayCapacity = 64;
  constexpr uint32_t kStarTableSize = 64;
  constexpr SDL_GPUTextureFormat kSceneFormat =
    SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
  constexpr SDL_GPUTextureFormat kBlockFormat =
    SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
  constexpr SDL_GPUTextureFormat kStarTableFormat =
    SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT;

  struct Vec4Compare {
    bool operator()(const glm::vec4 &a, const glm::vec4 &b) const {
      if (a.r != b.r) {
        return a.r < b.r;
      }
      if (a.g != b.g) {
        return a.g < b.g;
      }
      if (a.b != b.b) {
        return a.b < b.b;
      }
      return a.a < b.a;
    }
  };

  struct UiShapeInstance {
    glm::vec4 rect;
    glm::vec4 color;
    glm::vec4 borderColor;
    glm::vec4 params;
  };

  struct SpriteUniforms {
    glm::mat4 viewProj;
    glm::vec4 tint;
  };

  struct BackdropUniforms {
    glm::vec4 blue;
    glm::vec4 violet;
    glm::vec4 viewTime;
    glm::vec4 modeParams;
  };

  struct SaveIconUniforms {
    glm::vec4 primary;
    glm::vec4 secondary;
    glm::vec4 flags;
  };

  struct FrostUniforms {
    glm::vec4 viewTime;
    glm::vec4 style;
  };

  enum class DrawKind {
    Backdrop,
    FrostCorners,
    SaveIcon,
    SolidQuads,
    TexturedQuadsLinear,
    TexturedQuadsNearest,
    AtlasQuads,
    TextQuads,
    UiShapes,
    SnowCrystals,
    StaticGridLines
  };

  struct DrawCmd {
    DrawKind kind = DrawKind::SolidQuads;
    uint32_t matrixIdx = 0;
    uint32_t first = 0;
    uint32_t count = 0;
    uint32_t gridId = 0;
    bool hasScissor = false;
    SDL_Rect scissor{};
    glm::vec4 color{1.0f};
    BackdropUniforms backdrop{};
    SaveIconUniforms saveIcon{};
    FrostUniforms frost{};
  };

  bool SameClip(const DrawCmd &cmd, bool hasClip, const SDL_Rect &clip) {
    if (cmd.hasScissor != hasClip) {
      return false;
    }
    if (!hasClip) {
      return true;
    }
    return cmd.scissor.x == clip.x && cmd.scissor.y == clip.y &&
           cmd.scissor.w == clip.w && cmd.scissor.h == clip.h;
  }

  struct PendingBlockRender {
    uint32_t layer = 0;
    glm::vec4 color{1.0f};
  };

  struct StaticGrid {
    SDL_GPUBuffer *vertexBuffer = nullptr;
    uint32_t vertexCount = 0;
    std::vector<Renderer::SpriteQuad::Vertex> pendingVertices;
    bool needsUpload = false;
  };

  SDL_GPUColorTargetBlendState AlphaBlendState() {
    SDL_GPUColorTargetBlendState b{};
    b.enable_blend = true;
    b.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    b.color_blend_op = SDL_GPU_BLENDOP_ADD;
    b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    return b;
  }

  SDL_GPUColorTargetBlendState OpaqueBlendState() {
    SDL_GPUColorTargetBlendState b{};
    b.enable_blend = false;
    return b;
  }
} // namespace

struct Renderer::RenderData {
  // Shaders
  Shader spriteVert;
  Shader solidFrag;
  Shader texturedFrag;
  Shader textFrag;
  Shader uiShapeVert;
  Shader uiShapeFrag;
  Shader snowVert;
  Shader snowFrag;
  Shader atlasVert;
  Shader atlasFrag;
  Shader fullscreenVert;
  Shader screenQuadVert;
  Shader starTableFrag;
  Shader backdropFrag;
  Shader frostCornerFrag;
  Shader bloomExtractFrag;
  Shader blurFrag;
  Shader bloomCombineFrag;
  Shader blitCopyFrag;
  Shader saveIconFrag;

  // Pipelines
  SDL_GPUGraphicsPipeline *solidScenePipeline = nullptr;
  SDL_GPUGraphicsPipeline *linesScenePipeline = nullptr;
  SDL_GPUGraphicsPipeline *texturedScenePipeline = nullptr;
  SDL_GPUGraphicsPipeline *atlasScenePipeline = nullptr;
  SDL_GPUGraphicsPipeline *textScenePipeline = nullptr;
  SDL_GPUGraphicsPipeline *uiShapeScenePipeline = nullptr;
  SDL_GPUGraphicsPipeline *snowCrystalScenePipeline = nullptr;
  SDL_GPUGraphicsPipeline *backdropScenePipeline = nullptr;
  SDL_GPUGraphicsPipeline *frostCornerScenePipeline = nullptr;
  SDL_GPUGraphicsPipeline *saveIconScenePipeline = nullptr;
  SDL_GPUGraphicsPipeline *blockGenPipeline = nullptr;
  SDL_GPUGraphicsPipeline *bloomExtractPipeline = nullptr;
  SDL_GPUGraphicsPipeline *blurPipeline = nullptr;
  SDL_GPUGraphicsPipeline *bloomCombinePipeline = nullptr;
  SDL_GPUGraphicsPipeline *bloomCombineRgba8Pipeline = nullptr;
  SDL_GPUGraphicsPipeline *blitSwapchainPipeline = nullptr;
  SDL_GPUGraphicsPipeline *blitRgba8Pipeline = nullptr;

  SDL_GPUTextureFormat swapchainFormat = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
  SDL_GPUSampleCount sampleCount = SDL_GPU_SAMPLECOUNT_1;

  // Samplers
  SDL_GPUSampler *linearClampSampler = nullptr;
  SDL_GPUSampler *nearestClampSampler = nullptr;
  SDL_GPUSampler *fontLinearMipSampler = nullptr;

  // Static meshes
  SDL_GPUBuffer *fullscreenTriVB = nullptr;
  SDL_GPUBuffer *unitQuadVB = nullptr;
  SDL_GPUBuffer *unitQuadIB = nullptr;
  SDL_GPUBuffer *spriteQuadIB = nullptr;
  uint32_t spriteQuadIBCapacity = 0;

  // Dynamic frame buffers
  SDL_GPUBuffer *spriteVB = nullptr;
  uint32_t spriteVertexCapacity = 0;
  SDL_GPUBuffer *uiInstanceVB = nullptr;
  uint32_t uiInstanceCapacity = 0;
  SDL_GPUBuffer *snowInstanceVB = nullptr;
  uint32_t snowInstanceCapacity = 0;
  SDL_GPUTransferBuffer *frameTransfer = nullptr;
  uint32_t frameTransferCapacity = 0;

  // Cached art resources
  SDL_GPUTexture *starTableTex = nullptr;
  SDL_GPUTexture *blockArrayTex = nullptr;
  SDL_GPUTexture *winterAtlasTex = nullptr;
  int winterAtlasW = 0;
  int winterAtlasH = 0;
  float winterAtlasTime = 0.0f;
  float winterLightBlend = 0.0f;
  uint32_t nextBlockLayer = 0;
  std::map<glm::vec4, TextureHandle, Vec4Compare> blockTextureCache;
  std::vector<PendingBlockRender> pendingBlockRenders;
  SDL_GPUBuffer *blockScratchVB = nullptr;
  SDL_GPUTransferBuffer *blockScratchTransfer = nullptr;

  // Font atlas
  SDL_GPUTexture *fontAtlasTex = nullptr;
  SDL_GPUTextureFormat fontAtlasFormat = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
  int fontAtlasW = 0;
  int fontAtlasH = 0;
  int fontAtlasMipLevels = 1;
  bool pendingFontUpload = false;
  std::vector<uint8_t> pendingFontBytes;

  // Static grids
  std::map<uint32_t, StaticGrid> staticGrids;
  uint32_t nextGridId = 1;

  // Offscreen scene & bloom targets
  int targetW = 0;
  int targetH = 0;
  int blurW = 0;
  int blurH = 0;
  int wideW = 0;
  int wideH = 0;
  SDL_GPUTexture *msaaSceneTex = nullptr;
  SDL_GPUTexture *sceneTex = nullptr;
  SDL_GPUTexture *pingpongTex[2] = {nullptr, nullptr};
  SDL_GPUTexture *wideTex[2] = {nullptr, nullptr};
  SDL_GPUTexture *rgba8ReadbackTex = nullptr;
  int rgba8ReadbackW = 0;
  int rgba8ReadbackH = 0;

  // Per-frame recording state
  bool sceneRecording = false;
  bool frameActive = false;
  bool batchActive = false;
  int captureWidth = 0;
  int captureHeight = 0;
  int viewportPad = 0;
  glm::vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f};
  uint32_t currentMatrixIdx = 0;
  std::vector<glm::mat4> frameMatrices;
  std::vector<SpriteQuad::Vertex> frameSpriteVerts;
  std::vector<UiShapeInstance> frameUiInstances;
  std::vector<Renderer::SnowInstance> frameSnowInstances;
  std::vector<DrawCmd> drawCommands;
  bool scissorActive = false;
  SDL_Rect scissorRect{};
};

Renderer::Renderer() : m_data(std::make_unique<RenderData>()) {}

Renderer::~Renderer() {
  Shutdown();
}

bool Renderer::Initialize(SDL_GPUDevice *device, SDL_Window *window) {
  if (device == nullptr) {
    return false;
  }
  Shutdown();
  m_device = device;
  m_window = window;
  m_hasError = false;

  m_data->swapchainFormat =
    m_window != nullptr
    ? SDL_GetGPUSwapchainTextureFormat(m_device, m_window)
    : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

  // Prefer 4x MSAA -> 2x MSAA -> 1x on scene R16F target.
  m_data->sampleCount = SDL_GPU_SAMPLECOUNT_1;
  for (SDL_GPUSampleCount sc : {
         SDL_GPU_SAMPLECOUNT_4, SDL_GPU_SAMPLECOUNT_2
       }) {
    if (SDL_GPUTextureSupportsSampleCount(m_device, kSceneFormat, sc)) {
      m_data->sampleCount = sc;
      break;
    }
  }

  if (!CreateSamplersAndMeshes() || !CreatePipelines() || !CreateStarTable()) {
    m_hasError = true;
    Shutdown();
    return false;
  }

  SDL_Log("SDL_GPU Renderer initialized (driver=%s, samples=%d, swapchainFmt=%d)",
          SDL_GetGPUDeviceDriver(m_device),
          1 << static_cast<int>(m_data->sampleCount),
          static_cast<int>(m_data->swapchainFormat));
  return true;
}

void Renderer::OnSwapchainChanged() {
  if (m_device == nullptr || m_window == nullptr) {
    return;
  }
  const SDL_GPUTextureFormat fmt =
    SDL_GetGPUSwapchainTextureFormat(m_device, m_window);
  if (fmt != m_data->swapchainFormat) {
    m_data->swapchainFormat = fmt;
    CreateSwapchainPipelines();
  }
}

void Renderer::Shutdown() {
  if (!m_data) {
    return;
  }
  if (m_device != nullptr) {
    SDL_WaitForGPUIdle(m_device);

    for (auto &[id, grid] : m_data->staticGrids) {
      if (grid.vertexBuffer != nullptr) {
        SDL_ReleaseGPUBuffer(m_device, grid.vertexBuffer);
      }
    }
    m_data->staticGrids.clear();

    DestroySceneTargets();

    auto releaseBuf = [this](SDL_GPUBuffer *&buf) {
      if (buf != nullptr) {
        SDL_ReleaseGPUBuffer(m_device, buf);
        buf = nullptr;
      }
    };
    auto releaseXfer = [this](SDL_GPUTransferBuffer *&buf) {
      if (buf != nullptr) {
        SDL_ReleaseGPUTransferBuffer(m_device, buf);
        buf = nullptr;
      }
    };
    auto releaseTex = [this](SDL_GPUTexture *&tex) {
      if (tex != nullptr) {
        SDL_ReleaseGPUTexture(m_device, tex);
        tex = nullptr;
      }
    };
    auto releaseSampler = [this](SDL_GPUSampler *&s) {
      if (s != nullptr) {
        SDL_ReleaseGPUSampler(m_device, s);
        s = nullptr;
      }
    };
    auto releasePipe = [this](SDL_GPUGraphicsPipeline *&p) {
      if (p != nullptr) {
        SDL_ReleaseGPUGraphicsPipeline(m_device, p);
        p = nullptr;
      }
    };

    releaseBuf(m_data->fullscreenTriVB);
    releaseBuf(m_data->unitQuadVB);
    releaseBuf(m_data->unitQuadIB);
    releaseBuf(m_data->spriteQuadIB);
    releaseBuf(m_data->spriteVB);
    releaseBuf(m_data->uiInstanceVB);
    releaseBuf(m_data->snowInstanceVB);
    releaseBuf(m_data->blockScratchVB);
    releaseXfer(m_data->frameTransfer);
    releaseXfer(m_data->blockScratchTransfer);
    releaseTex(m_data->starTableTex);
    releaseTex(m_data->blockArrayTex);
    releaseTex(m_data->winterAtlasTex);
    releaseTex(m_data->fontAtlasTex);
    releaseTex(m_data->rgba8ReadbackTex);
    releaseSampler(m_data->linearClampSampler);
    releaseSampler(m_data->nearestClampSampler);
    releaseSampler(m_data->fontLinearMipSampler);

    releasePipe(m_data->solidScenePipeline);
    releasePipe(m_data->linesScenePipeline);
    releasePipe(m_data->texturedScenePipeline);
    releasePipe(m_data->atlasScenePipeline);
    releasePipe(m_data->textScenePipeline);
    releasePipe(m_data->uiShapeScenePipeline);
    releasePipe(m_data->snowCrystalScenePipeline);
    releasePipe(m_data->backdropScenePipeline);
    releasePipe(m_data->frostCornerScenePipeline);
    releasePipe(m_data->saveIconScenePipeline);
    releasePipe(m_data->blockGenPipeline);
    releasePipe(m_data->bloomExtractPipeline);
    releasePipe(m_data->blurPipeline);
    releasePipe(m_data->bloomCombinePipeline);
    releasePipe(m_data->bloomCombineRgba8Pipeline);
    releasePipe(m_data->blitSwapchainPipeline);
    releasePipe(m_data->blitRgba8Pipeline);

    m_data->spriteVert.Release();
    m_data->solidFrag.Release();
    m_data->texturedFrag.Release();
    m_data->textFrag.Release();
    m_data->uiShapeVert.Release();
    m_data->uiShapeFrag.Release();
    m_data->snowVert.Release();
    m_data->snowFrag.Release();
    m_data->atlasVert.Release();
    m_data->atlasFrag.Release();
    m_data->fullscreenVert.Release();
    m_data->screenQuadVert.Release();
    m_data->starTableFrag.Release();
    m_data->backdropFrag.Release();
    m_data->frostCornerFrag.Release();
    m_data->bloomExtractFrag.Release();
    m_data->blurFrag.Release();
    m_data->bloomCombineFrag.Release();
    m_data->blitCopyFrag.Release();
    m_data->saveIconFrag.Release();
  }
  m_data->blockTextureCache.clear();
  m_data->pendingBlockRenders.clear();
  m_data->pendingFontBytes.clear();
  m_data->pendingFontUpload = false;
  m_data->nextBlockLayer = 0;
  m_device = nullptr;
  m_window = nullptr;
}

bool Renderer::CreateSamplersAndMeshes() {
  SDL_GPUSamplerCreateInfo linInfo{};
  linInfo.min_filter = SDL_GPU_FILTER_LINEAR;
  linInfo.mag_filter = SDL_GPU_FILTER_LINEAR;
  linInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
  linInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  linInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  linInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  m_data->linearClampSampler = SDL_CreateGPUSampler(m_device, &linInfo);

  SDL_GPUSamplerCreateInfo nearInfo{};
  nearInfo.min_filter = SDL_GPU_FILTER_NEAREST;
  nearInfo.mag_filter = SDL_GPU_FILTER_NEAREST;
  nearInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
  nearInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  nearInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  nearInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  m_data->nearestClampSampler = SDL_CreateGPUSampler(m_device, &nearInfo);

  SDL_GPUSamplerCreateInfo fontInfo = linInfo;
  fontInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
  fontInfo.max_lod = 3.0f;
  m_data->fontLinearMipSampler = SDL_CreateGPUSampler(m_device, &fontInfo);

  if (!m_data->linearClampSampler || !m_data->nearestClampSampler ||
      !m_data->fontLinearMipSampler) {
    SDL_Log("Failed to create GPU samplers: %s", SDL_GetError());
    return false;
  }

  static constexpr glm::vec2 fullscreenTri[3] = {
    {-1.0f, -1.0f}, {3.0f, -1.0f}, {-1.0f, 3.0f}
  };
  static constexpr glm::vec2 unitQuadVerts[4] = {
    {-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}
  };
  static constexpr uint16_t unitQuadIndices[6] = {0, 1, 2, 2, 3, 0};

  auto createAndUpload = [&](SDL_GPUBufferUsageFlags usage, const void *data,
  uint32_t size) -> SDL_GPUBuffer * {
    SDL_GPUBufferCreateInfo bci{};
    bci.usage = usage;
    bci.size = size;
    SDL_GPUBuffer *buf = SDL_CreateGPUBuffer(m_device, &bci);
    if (!buf) {
      return nullptr;
    }
    SDL_GPUTransferBufferCreateInfo tci{};
    tci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tci.size = size;
    SDL_GPUTransferBuffer *xfer = SDL_CreateGPUTransferBuffer(m_device, &tci);
    if (!xfer) {
      SDL_ReleaseGPUBuffer(m_device, buf);
      return nullptr;
    }
    void *mapped = SDL_MapGPUTransferBuffer(m_device, xfer, false);
    std::memcpy(mapped, data, size);
    SDL_UnmapGPUTransferBuffer(m_device, xfer);

    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTransferBufferLocation src{xfer, 0};
    SDL_GPUBufferRegion dst{buf, 0, size};
    SDL_UploadToGPUBuffer(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(m_device, xfer);
    return buf;
  };

  m_data->fullscreenTriVB =
    createAndUpload(SDL_GPU_BUFFERUSAGE_VERTEX, fullscreenTri, sizeof(fullscreenTri));
  m_data->unitQuadVB =
    createAndUpload(SDL_GPU_BUFFERUSAGE_VERTEX, unitQuadVerts, sizeof(unitQuadVerts));
  m_data->unitQuadIB =
    createAndUpload(SDL_GPU_BUFFERUSAGE_INDEX, unitQuadIndices, sizeof(unitQuadIndices));

  // Pre-build 32-bit sprite index buffer up to kInitialQuadCapacity quads.
  m_data->spriteQuadIBCapacity = kInitialQuadCapacity;
  std::vector<uint32_t> indices(static_cast<size_t>(kInitialQuadCapacity) * 6);
  for (uint32_t q = 0; q < kInitialQuadCapacity; ++q) {
    const uint32_t base = q * 4;
    const size_t idx = static_cast<size_t>(q) * 6;
    indices[idx + 0] = base + 0;
    indices[idx + 1] = base + 1;
    indices[idx + 2] = base + 2;
    indices[idx + 3] = base + 2;
    indices[idx + 4] = base + 3;
    indices[idx + 5] = base + 0;
  }
  m_data->spriteQuadIB = createAndUpload(
                           SDL_GPU_BUFFERUSAGE_INDEX, indices.data(),
                           static_cast<uint32_t>(indices.size() * sizeof(uint32_t)));

  // Dynamic per-frame buffers
  m_data->spriteVertexCapacity = kInitialQuadCapacity * 4;
  m_data->uiInstanceCapacity = kInitialUiCapacity;
  m_data->snowInstanceCapacity = kInitialSnowCapacity;
  const uint32_t vbBytes =
    m_data->spriteVertexCapacity * sizeof(SpriteQuad::Vertex);
  const uint32_t ibBytes =
    m_data->uiInstanceCapacity * sizeof(UiShapeInstance);
  const uint32_t sbBytes =
    m_data->snowInstanceCapacity * sizeof(SnowInstance);
  m_data->frameTransferCapacity = vbBytes + ibBytes + sbBytes;

  SDL_GPUBufferCreateInfo sbci{SDL_GPU_BUFFERUSAGE_VERTEX, vbBytes, 0};
  m_data->spriteVB = SDL_CreateGPUBuffer(m_device, &sbci);

  SDL_GPUBufferCreateInfo ubci{SDL_GPU_BUFFERUSAGE_VERTEX, ibBytes, 0};
  m_data->uiInstanceVB = SDL_CreateGPUBuffer(m_device, &ubci);

  SDL_GPUBufferCreateInfo snci{SDL_GPU_BUFFERUSAGE_VERTEX, sbBytes, 0};
  m_data->snowInstanceVB = SDL_CreateGPUBuffer(m_device, &snci);

  SDL_GPUBufferCreateInfo bsVB{SDL_GPU_BUFFERUSAGE_VERTEX,
                               20 * sizeof(SpriteQuad::Vertex), 0};
  m_data->blockScratchVB = SDL_CreateGPUBuffer(m_device, &bsVB);

  SDL_GPUTransferBufferCreateInfo ftci{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                       m_data->frameTransferCapacity, 0};
  m_data->frameTransfer = SDL_CreateGPUTransferBuffer(m_device, &ftci);

  SDL_GPUTransferBufferCreateInfo btci{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                       20 * sizeof(SpriteQuad::Vertex), 0};
  m_data->blockScratchTransfer = SDL_CreateGPUTransferBuffer(m_device, &btci);

  // Cached 2D array for 64x64 pixel-glint block textures
  SDL_GPUTextureCreateInfo blockTexInfo{};
  blockTexInfo.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
  blockTexInfo.format = kBlockFormat;
  blockTexInfo.usage =
    SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
  blockTexInfo.width = kBlockTexSize;
  blockTexInfo.height = kBlockTexSize;
  blockTexInfo.layer_count_or_depth = kBlockArrayCapacity;
  blockTexInfo.num_levels = 1;
  blockTexInfo.sample_count = SDL_GPU_SAMPLECOUNT_1;
  m_data->blockArrayTex = SDL_CreateGPUTexture(m_device, &blockTexInfo);

  // Reserve layer 0 for pure solid white fallback if ever needed.
  return m_data->fullscreenTriVB && m_data->unitQuadVB && m_data->unitQuadIB &&
         m_data->spriteQuadIB && m_data->spriteVB && m_data->uiInstanceVB &&
         m_data->snowInstanceVB && m_data->blockScratchVB &&
         m_data->frameTransfer && m_data->blockScratchTransfer &&
         m_data->blockArrayTex;
}

bool Renderer::CreatePipelines() {
  if (!m_data->spriteVert.Load(m_device, "sprite.vert",
                               SDL_GPU_SHADERSTAGE_VERTEX, 0, 1) ||
      !m_data->solidFrag.Load(m_device, "solid.frag",
                              SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0) ||
      !m_data->texturedFrag.Load(m_device, "textured.frag",
                                 SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0) ||
      !m_data->textFrag.Load(m_device, "text.frag",
                             SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0) ||
      !m_data->uiShapeVert.Load(m_device, "ui_shape.vert",
                                SDL_GPU_SHADERSTAGE_VERTEX, 0, 1) ||
      !m_data->uiShapeFrag.Load(m_device, "ui_shape.frag",
                                SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0) ||
      !m_data->snowVert.Load(m_device, "snow_crystal.vert",
                             SDL_GPU_SHADERSTAGE_VERTEX, 0, 1) ||
      !m_data->snowFrag.Load(m_device, "snow_crystal.frag",
                             SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0) ||
      !m_data->atlasVert.Load(m_device, "atlas_sprite.vert",
                              SDL_GPU_SHADERSTAGE_VERTEX, 0, 1) ||
      !m_data->atlasFrag.Load(m_device, "atlas_sprite.frag",
                              SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1) ||
      !m_data->fullscreenVert.Load(m_device, "fullscreen.vert",
                                   SDL_GPU_SHADERSTAGE_VERTEX, 0, 0) ||
      !m_data->screenQuadVert.Load(m_device, "screen_quad.vert",
                                   SDL_GPU_SHADERSTAGE_VERTEX, 0, 0) ||
      !m_data->starTableFrag.Load(m_device, "star_table.frag",
                                  SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0) ||
      !m_data->backdropFrag.Load(m_device, "backdrop.frag",
                                 SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1) ||
      !m_data->frostCornerFrag.Load(m_device, "frost_corner.frag",
                                    SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1) ||
      !m_data->bloomExtractFrag.Load(m_device, "bloom_extract.frag",
                                     SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1) ||
      !m_data->blurFrag.Load(m_device, "blur.frag",
                             SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1) ||
      !m_data->bloomCombineFrag.Load(m_device, "bloom_combine.frag",
                                     SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 1) ||
      !m_data->blitCopyFrag.Load(m_device, "blit_copy.frag",
                                 SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0) ||
      !m_data->saveIconFrag.Load(m_device, "save_icon.frag",
                                 SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1)) {
    return false;
  }

  // Sprite vertex layout
  SDL_GPUVertexBufferDescription spriteVbd{};
  spriteVbd.slot = 0;
  spriteVbd.pitch = sizeof(SpriteQuad::Vertex);
  spriteVbd.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

  SDL_GPUVertexAttribute spriteAttrs[4] = {
    {
      0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,
      static_cast<Uint32>(offsetof(SpriteQuad::Vertex, pos))
    },
    {
      1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,
      static_cast<Uint32>(offsetof(SpriteQuad::Vertex, uv))
    },
    {
      2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
      static_cast<Uint32>(offsetof(SpriteQuad::Vertex, color))
    },
    {
      3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT,
      static_cast<Uint32>(offsetof(SpriteQuad::Vertex, layer))
    },
  };

  auto makeSpritePipe = [&](const Shader & frag, SDL_GPUPrimitiveType prim,
                            SDL_GPUTextureFormat fmt, SDL_GPUSampleCount sc,
  bool blend) -> SDL_GPUGraphicsPipeline * {
    SDL_GPUColorTargetDescription ctd{};
    ctd.format = fmt;
    ctd.blend_state = blend ? AlphaBlendState() : OpaqueBlendState();
    SDL_GPUGraphicsPipelineCreateInfo pci{};
    pci.vertex_shader = m_data->spriteVert.Handle();
    pci.fragment_shader = frag.Handle();
    pci.vertex_input_state = {&spriteVbd, 1, spriteAttrs, 4};
    pci.primitive_type = prim;
    pci.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.multisample_state.sample_count = sc;
    pci.target_info.color_target_descriptions = &ctd;
    pci.target_info.num_color_targets = 1;
    return SDL_CreateGPUGraphicsPipeline(m_device, &pci);
  };

  m_data->solidScenePipeline = makeSpritePipe(
                                 m_data->solidFrag, SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, kSceneFormat,
                                 m_data->sampleCount, true);
  m_data->linesScenePipeline = makeSpritePipe(
                                 m_data->solidFrag, SDL_GPU_PRIMITIVETYPE_LINELIST, kSceneFormat,
                                 m_data->sampleCount, true);
  m_data->texturedScenePipeline = makeSpritePipe(
                                    m_data->texturedFrag, SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, kSceneFormat,
                                    m_data->sampleCount, true);
  {
    SDL_GPUColorTargetDescription ctd{kSceneFormat, AlphaBlendState()};
    SDL_GPUGraphicsPipelineCreateInfo pci{};
    pci.vertex_shader = m_data->atlasVert.Handle();
    pci.fragment_shader = m_data->atlasFrag.Handle();
    pci.vertex_input_state = {&spriteVbd, 1, spriteAttrs, 4};
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.multisample_state.sample_count = m_data->sampleCount;
    pci.target_info = {&ctd, 1, SDL_GPU_TEXTUREFORMAT_INVALID, false, 0, 0, 0};
    m_data->atlasScenePipeline = SDL_CreateGPUGraphicsPipeline(m_device, &pci);
  }
  m_data->textScenePipeline = makeSpritePipe(
                                m_data->textFrag, SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, kSceneFormat,
                                m_data->sampleCount, true);
  m_data->blockGenPipeline = makeSpritePipe(
                               m_data->solidFrag, SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, kBlockFormat,
                               SDL_GPU_SAMPLECOUNT_1, true);

  // Instanced UI Shape pipeline
  {
    SDL_GPUVertexBufferDescription vbds[2] {};
    vbds[0] = {0, sizeof(glm::vec2), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    vbds[1] = {1, sizeof(UiShapeInstance), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0};
    SDL_GPUVertexAttribute attrs[5] = {
      {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0},
      {
        1, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
        static_cast<Uint32>(offsetof(UiShapeInstance, rect))
      },
      {
        2, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
        static_cast<Uint32>(offsetof(UiShapeInstance, color))
      },
      {
        3, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
        static_cast<Uint32>(offsetof(UiShapeInstance, borderColor))
      },
      {
        4, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
        static_cast<Uint32>(offsetof(UiShapeInstance, params))
      },
    };
    SDL_GPUColorTargetDescription ctd{kSceneFormat, AlphaBlendState()};
    SDL_GPUGraphicsPipelineCreateInfo pci{};
    pci.vertex_shader = m_data->uiShapeVert.Handle();
    pci.fragment_shader = m_data->uiShapeFrag.Handle();
    pci.vertex_input_state = {vbds, 2, attrs, 5};
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.multisample_state.sample_count = m_data->sampleCount;
    pci.target_info = {&ctd, 1, SDL_GPU_TEXTUREFORMAT_INVALID, false, 0, 0, 0};
    m_data->uiShapeScenePipeline =
      SDL_CreateGPUGraphicsPipeline(m_device, &pci);
  }

  // Instanced 6-Fold Snow Crystal pipeline
  {
    SDL_GPUVertexBufferDescription vbds[2]{};
    vbds[0] = {0, sizeof(glm::vec2), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    vbds[1] = {1, sizeof(SnowInstance), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0};
    SDL_GPUVertexAttribute attrs[4] = {
      {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0},
      {1, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
       static_cast<Uint32>(offsetof(SnowInstance, centerSize))},
      {2, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
       static_cast<Uint32>(offsetof(SnowInstance, color))},
      {3, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
       static_cast<Uint32>(offsetof(SnowInstance, seedParams))},
    };
    SDL_GPUColorTargetDescription ctd{kSceneFormat, AlphaBlendState()};
    SDL_GPUGraphicsPipelineCreateInfo pci{};
    pci.vertex_shader = m_data->snowVert.Handle();
    pci.fragment_shader = m_data->snowFrag.Handle();
    pci.vertex_input_state = {vbds, 2, attrs, 4};
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.multisample_state.sample_count = m_data->sampleCount;
    pci.target_info = {&ctd, 1, SDL_GPU_TEXTUREFORMAT_INVALID, false, 0, 0, 0};
    m_data->snowCrystalScenePipeline =
      SDL_CreateGPUGraphicsPipeline(m_device, &pci);
  }

  // Fullscreen pipelines helper
  SDL_GPUVertexBufferDescription fsVbd{
    0, sizeof(glm::vec2), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
  SDL_GPUVertexAttribute fsAttr{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0};
  auto makeFullscreenPipe = [&](const Shader & vert, const Shader & frag,
                                SDL_GPUTextureFormat fmt,
  SDL_GPUSampleCount sc) {
    SDL_GPUColorTargetDescription ctd{fmt, OpaqueBlendState()};
    SDL_GPUGraphicsPipelineCreateInfo pci{};
    pci.vertex_shader = vert.Handle();
    pci.fragment_shader = frag.Handle();
    pci.vertex_input_state = {&fsVbd, 1, &fsAttr, 1};
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.multisample_state.sample_count = sc;
    pci.target_info = {&ctd, 1, SDL_GPU_TEXTUREFORMAT_INVALID, false, 0, 0, 0};
    return SDL_CreateGPUGraphicsPipeline(m_device, &pci);
  };

  m_data->backdropScenePipeline = makeFullscreenPipe(
                                    m_data->fullscreenVert, m_data->backdropFrag, kSceneFormat, m_data->sampleCount);
  {
    SDL_GPUColorTargetDescription ctd{kSceneFormat, AlphaBlendState()};
    SDL_GPUGraphicsPipelineCreateInfo pci{};
    pci.vertex_shader = m_data->fullscreenVert.Handle();
    pci.fragment_shader = m_data->frostCornerFrag.Handle();
    pci.vertex_input_state = {&fsVbd, 1, &fsAttr, 1};
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.multisample_state.sample_count = m_data->sampleCount;
    pci.target_info = {&ctd, 1, SDL_GPU_TEXTUREFORMAT_INVALID, false, 0, 0, 0};
    m_data->frostCornerScenePipeline =
        SDL_CreateGPUGraphicsPipeline(m_device, &pci);
  }
  m_data->saveIconScenePipeline = makeFullscreenPipe(
                                    m_data->fullscreenVert, m_data->saveIconFrag, kSceneFormat, m_data->sampleCount);
  m_data->bloomExtractPipeline = makeFullscreenPipe(
                                   m_data->screenQuadVert, m_data->bloomExtractFrag, kSceneFormat, SDL_GPU_SAMPLECOUNT_1);
  m_data->blurPipeline = makeFullscreenPipe(
                           m_data->screenQuadVert, m_data->blurFrag, kSceneFormat, SDL_GPU_SAMPLECOUNT_1);
  m_data->bloomCombineRgba8Pipeline = makeFullscreenPipe(
                                        m_data->screenQuadVert, m_data->bloomCombineFrag, kBlockFormat, SDL_GPU_SAMPLECOUNT_1);
  m_data->blitRgba8Pipeline = makeFullscreenPipe(
                                m_data->screenQuadVert, m_data->blitCopyFrag, kBlockFormat, SDL_GPU_SAMPLECOUNT_1);

  return m_data->solidScenePipeline && m_data->linesScenePipeline &&
         m_data->texturedScenePipeline && m_data->atlasScenePipeline &&
         m_data->textScenePipeline && m_data->uiShapeScenePipeline &&
         m_data->snowCrystalScenePipeline && m_data->backdropScenePipeline &&
         m_data->frostCornerScenePipeline &&
         m_data->saveIconScenePipeline && m_data->blockGenPipeline &&
         m_data->bloomExtractPipeline && m_data->blurPipeline &&
         m_data->bloomCombineRgba8Pipeline && m_data->blitRgba8Pipeline &&
         CreateSwapchainPipelines();
}

bool Renderer::CreateSwapchainPipelines() {
  if (m_data->bloomCombinePipeline != nullptr) {
    SDL_ReleaseGPUGraphicsPipeline(m_device, m_data->bloomCombinePipeline);
    m_data->bloomCombinePipeline = nullptr;
  }
  if (m_data->blitSwapchainPipeline != nullptr) {
    SDL_ReleaseGPUGraphicsPipeline(m_device, m_data->blitSwapchainPipeline);
    m_data->blitSwapchainPipeline = nullptr;
  }

  SDL_GPUVertexBufferDescription fsVbd{
    0, sizeof(glm::vec2), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
  SDL_GPUVertexAttribute fsAttr{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0};
  auto makeSwapPipe = [&](const Shader & frag) {
    SDL_GPUColorTargetDescription ctd{m_data->swapchainFormat,
                                      OpaqueBlendState()};
    SDL_GPUGraphicsPipelineCreateInfo pci{};
    pci.vertex_shader = m_data->screenQuadVert.Handle();
    pci.fragment_shader = frag.Handle();
    pci.vertex_input_state = {&fsVbd, 1, &fsAttr, 1};
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
    pci.target_info = {&ctd, 1, SDL_GPU_TEXTUREFORMAT_INVALID, false, 0, 0, 0};
    return SDL_CreateGPUGraphicsPipeline(m_device, &pci);
  };

  m_data->bloomCombinePipeline = makeSwapPipe(m_data->bloomCombineFrag);
  m_data->blitSwapchainPipeline = makeSwapPipe(m_data->blitCopyFrag);
  return m_data->bloomCombinePipeline && m_data->blitSwapchainPipeline;
}

bool Renderer::CreateStarTable() {
  SDL_GPUTextureCreateInfo texInfo{};
  texInfo.type = SDL_GPU_TEXTURETYPE_2D;
  texInfo.format = kStarTableFormat;
  texInfo.usage =
    SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
  texInfo.width = kStarTableSize;
  texInfo.height = kStarTableSize;
  texInfo.layer_count_or_depth = 1;
  texInfo.num_levels = 1;
  texInfo.sample_count = SDL_GPU_SAMPLECOUNT_1;
  m_data->starTableTex = SDL_CreateGPUTexture(m_device, &texInfo);
  if (!m_data->starTableTex) {
    SDL_Log("Cannot create starTable texture: %s", SDL_GetError());
    return false;
  }

  SDL_GPUVertexBufferDescription fsVbd{
    0, sizeof(glm::vec2), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
  SDL_GPUVertexAttribute fsAttr{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0};
  SDL_GPUColorTargetDescription ctd{kStarTableFormat, OpaqueBlendState()};
  SDL_GPUGraphicsPipelineCreateInfo pci{};
  pci.vertex_shader = m_data->fullscreenVert.Handle();
  pci.fragment_shader = m_data->starTableFrag.Handle();
  pci.vertex_input_state = {&fsVbd, 1, &fsAttr, 1};
  pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
  pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
  pci.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
  pci.target_info = {&ctd, 1, SDL_GPU_TEXTUREFORMAT_INVALID, false, 0, 0, 0};
  SDL_GPUGraphicsPipeline *pipe = SDL_CreateGPUGraphicsPipeline(m_device, &pci);
  if (!pipe) {
    SDL_Log("Cannot create starTable pipeline: %s", SDL_GetError());
    return false;
  }

  SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
  SDL_GPUColorTargetInfo cti{};
  cti.texture = m_data->starTableTex;
  cti.load_op = SDL_GPU_LOADOP_DONT_CARE;
  cti.store_op = SDL_GPU_STOREOP_STORE;
  SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &cti, 1, nullptr);
  SDL_BindGPUGraphicsPipeline(pass, pipe);
  SDL_GPUBufferBinding vbb{m_data->fullscreenTriVB, 0};
  SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
  SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
  SDL_EndGPURenderPass(pass);
  SDL_SubmitGPUCommandBuffer(cmd);
  SDL_ReleaseGPUGraphicsPipeline(m_device, pipe);
  return true;
}

void Renderer::DestroySceneTargets() {
  if (!m_data || !m_device) {
    return;
  }
  auto rel = [this](SDL_GPUTexture *&t) {
    if (t != nullptr) {
      SDL_ReleaseGPUTexture(m_device, t);
      t = nullptr;
    }
  };
  rel(m_data->msaaSceneTex);
  rel(m_data->sceneTex);
  for (int i = 0; i < 2; ++i) {
    rel(m_data->pingpongTex[i]);
    rel(m_data->wideTex[i]);
  }
  m_data->targetW = m_data->targetH = 0;
  m_data->blurW = m_data->blurH = 0;
  m_data->wideW = m_data->wideH = 0;
}

bool Renderer::EnsureSceneTargets(int width, int height, bool needBloom,
                                  bool rgba8Offscreen) {
  if (width <= 0 || height <= 0) {
    return false;
  }
  const bool haveSize =
    m_data->targetW == width && m_data->targetH == height && m_data->sceneTex;
  const bool haveBloom = !needBloom || (m_data->pingpongTex[0] != nullptr &&
                                        m_data->wideTex[0] != nullptr);
  if (haveSize && haveBloom) {
    if (rgba8Offscreen && (!m_data->rgba8ReadbackTex ||
                           m_data->rgba8ReadbackW != width ||
                           m_data->rgba8ReadbackH != height)) {
      if (m_data->rgba8ReadbackTex) {
        SDL_ReleaseGPUTexture(m_device, m_data->rgba8ReadbackTex);
      }
      SDL_GPUTextureCreateInfo rci{};
      rci.type = SDL_GPU_TEXTURETYPE_2D;
      rci.format = kBlockFormat;
      rci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET |
                  SDL_GPU_TEXTUREUSAGE_SAMPLER;
      rci.width = static_cast<Uint32>(width);
      rci.height = static_cast<Uint32>(height);
      rci.layer_count_or_depth = 1;
      rci.num_levels = 1;
      rci.sample_count = SDL_GPU_SAMPLECOUNT_1;
      m_data->rgba8ReadbackTex = SDL_CreateGPUTexture(m_device, &rci);
      m_data->rgba8ReadbackW = width;
      m_data->rgba8ReadbackH = height;
      return m_data->rgba8ReadbackTex != nullptr;
    }
    return true;
  }

  if (!haveSize) {
    DestroySceneTargets();
    auto createTarget = [&](int w, int h, SDL_GPUTextureUsageFlags usage,
    SDL_GPUSampleCount sc) {
      SDL_GPUTextureCreateInfo tci{};
      tci.type = SDL_GPU_TEXTURETYPE_2D;
      tci.format = kSceneFormat;
      tci.usage = usage;
      tci.width = static_cast<Uint32>(w);
      tci.height = static_cast<Uint32>(h);
      tci.layer_count_or_depth = 1;
      tci.num_levels = 1;
      tci.sample_count = sc;
      return SDL_CreateGPUTexture(m_device, &tci);
    };

    if (m_data->sampleCount > SDL_GPU_SAMPLECOUNT_1) {
      m_data->msaaSceneTex = createTarget(
                               width, height, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, m_data->sampleCount);
      if (!m_data->msaaSceneTex) {
        return false;
      }
    }
    m_data->sceneTex = createTarget(
                         width, height,
                         SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
                         SDL_GPU_SAMPLECOUNT_1);
    if (!m_data->sceneTex) {
      DestroySceneTargets();
      return false;
    }
    m_data->targetW = width;
    m_data->targetH = height;
  }

  if (needBloom && m_data->pingpongTex[0] == nullptr) {
    const int bw = std::max(1, width / 4);
    const int bh = std::max(1, height / 4);
    const int ww = std::max(1, bw / 4);
    const int wh = std::max(1, bh / 4);
    auto createPP = [&](int w, int h) {
      SDL_GPUTextureCreateInfo tci{};
      tci.type = SDL_GPU_TEXTURETYPE_2D;
      tci.format = kSceneFormat;
      tci.usage =
        SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
      tci.width = static_cast<Uint32>(w);
      tci.height = static_cast<Uint32>(h);
      tci.layer_count_or_depth = 1;
      tci.num_levels = 1;
      tci.sample_count = SDL_GPU_SAMPLECOUNT_1;
      return SDL_CreateGPUTexture(m_device, &tci);
    };
    for (int i = 0; i < 2; ++i) {
      m_data->pingpongTex[i] = createPP(bw, bh);
      m_data->wideTex[i] = createPP(ww, wh);
      if (!m_data->pingpongTex[i] || !m_data->wideTex[i]) {
        DestroySceneTargets();
        return false;
      }
    }
    m_data->blurW = bw;
    m_data->blurH = bh;
    m_data->wideW = ww;
    m_data->wideH = wh;
  }

  if (rgba8Offscreen && (!m_data->rgba8ReadbackTex ||
                         m_data->rgba8ReadbackW != width ||
                         m_data->rgba8ReadbackH != height)) {
    if (m_data->rgba8ReadbackTex) {
      SDL_ReleaseGPUTexture(m_device, m_data->rgba8ReadbackTex);
    }
    SDL_GPUTextureCreateInfo rci{};
    rci.type = SDL_GPU_TEXTURETYPE_2D;
    rci.format = kBlockFormat;
    rci.usage =
      SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    rci.width = static_cast<Uint32>(width);
    rci.height = static_cast<Uint32>(height);
    rci.layer_count_or_depth = 1;
    rci.num_levels = 1;
    rci.sample_count = SDL_GPU_SAMPLECOUNT_1;
    m_data->rgba8ReadbackTex = SDL_CreateGPUTexture(m_device, &rci);
    m_data->rgba8ReadbackW = width;
    m_data->rgba8ReadbackH = height;
    if (!m_data->rgba8ReadbackTex) {
      return false;
    }
  }
  return true;
}

bool Renderer::BeginSceneCapture(int width, int height,
                                 const glm::vec4 &clearColor, int viewportPad) {
  if (!m_device || width <= 0 || height <= 0) {
    return false;
  }
  m_data->sceneRecording = true;
  m_data->frameActive = false;
  m_data->batchActive = false;
  m_data->captureWidth = width;
  m_data->captureHeight = height;
  m_data->viewportPad = viewportPad;
  m_data->clearColor = clearColor;
  m_data->frameMatrices.clear();
  m_data->frameSpriteVerts.clear();
  m_data->frameUiInstances.clear();
  m_data->frameSnowInstances.clear();
  m_data->drawCommands.clear();
  m_data->scissorActive = false;
  return true;
}

void Renderer::BeginFrame(const glm::mat4 &projection, const glm::mat4 &view) {
  const glm::mat4 vp = projection * view;
  if (m_data->frameMatrices.empty() || m_data->frameMatrices.back() != vp) {
    m_data->frameMatrices.push_back(vp);
  }
  m_data->currentMatrixIdx =
    static_cast<uint32_t>(m_data->frameMatrices.size() - 1);
  m_data->frameActive = true;
}

void Renderer::EndFrame() {
  if (m_data->batchActive) {
    EndBatchQuads();
  }
  m_data->frameActive = false;
}

void Renderer::DrawQuad(const glm::mat4 &transform, const glm::vec4 &color) {
  if (!m_data->frameActive) {
    return;
  }
  const auto firstQuad =
    static_cast<uint32_t>(m_data->frameSpriteVerts.size() / 4);
  const glm::vec2 corners[4] = {
    {-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}
  };
  const glm::vec2 uvs[4] = {
    {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}
  };
  for (int i = 0; i < 4; ++i) {
    const glm::vec4 wp = transform * glm::vec4(corners[i], 0.0f, 1.0f);
    m_data->frameSpriteVerts.push_back({{wp.x, wp.y}, uvs[i], color, 0.0f});
  }
  auto &cmds = m_data->drawCommands;
  if (!cmds.empty() && cmds.back().kind == DrawKind::SolidQuads &&
      cmds.back().matrixIdx == m_data->currentMatrixIdx &&
      SameClip(cmds.back(), m_data->scissorActive, m_data->scissorRect)) {
    cmds.back().count += 1;
  } else {
    DrawCmd cmd{};
    cmd.kind = DrawKind::SolidQuads;
    cmd.matrixIdx = m_data->currentMatrixIdx;
    cmd.first = firstQuad;
    cmd.count = 1;
    cmd.hasScissor = m_data->scissorActive;
    cmd.scissor = m_data->scissorRect;
    cmds.push_back(cmd);
  }
}

void Renderer::DrawQuad(const glm::vec3 &position, const glm::vec2 &size,
                        const glm::vec4 &color) {
  auto model = glm::mat4(1.0f);
  model = glm::translate(model,
                         glm::vec3(position.x + (size.x * 0.5f),
                                   position.y + (size.y * 0.5f), position.z));
  model = glm::scale(model, glm::vec3(size.x, size.y, 1.0f));
  DrawQuad(model, color);
}

void Renderer::DrawTexturedQuad(const glm::mat4 &transform,
                                const glm::vec4 &tint, TextureHandle texture,
                                bool nearestFilter) {
  if (!m_data->frameActive) {
    return;
  }
  if (texture == 0) {
    DrawQuad(transform, tint);
    return;
  }
  const auto layer = static_cast<float>(texture - 1);
  const auto firstQuad =
    static_cast<uint32_t>(m_data->frameSpriteVerts.size() / 4);
  const glm::vec2 corners[4] = {
    {-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}
  };
  const glm::vec2 uvs[4] = {
    {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}
  };
  for (int i = 0; i < 4; ++i) {
    const glm::vec4 wp = transform * glm::vec4(corners[i], 0.0f, 1.0f);
    m_data->frameSpriteVerts.push_back({{wp.x, wp.y}, uvs[i], tint, layer});
  }
  const DrawKind kind = nearestFilter ? DrawKind::TexturedQuadsNearest
                        : DrawKind::TexturedQuadsLinear;
  auto &cmds = m_data->drawCommands;
  if (!cmds.empty() && cmds.back().kind == kind &&
      cmds.back().matrixIdx == m_data->currentMatrixIdx) {
    cmds.back().count += 1;
  } else {
    DrawCmd cmd{};
    cmd.kind = kind;
    cmd.matrixIdx = m_data->currentMatrixIdx;
    cmd.first = firstQuad;
    cmd.count = 1;
    cmds.push_back(cmd);
  }
}

void Renderer::BeginBatchQuads() {
  m_data->batchActive = true;
}

void Renderer::AddQuadToBatch(const glm::mat4 &transform,
                              const glm::vec4 &color) {
  if (!m_data->batchActive || !m_data->frameActive) {
    return;
  }
  DrawQuad(transform, color);
}

void Renderer::EndBatchQuads() {
  m_data->batchActive = false;
}

void Renderer::DrawBackdrop(glm::vec2 size, glm::vec4 blue, glm::vec4 violet,
                            float time, bool menu, float intensity,
                            float danger, bool kingArena, float lightBlend) {
  DrawCmd cmd{};
  cmd.kind = DrawKind::Backdrop;
  cmd.backdrop.blue = blue;
  cmd.backdrop.violet = violet;
  cmd.backdrop.viewTime = {size.x, size.y, time, lightBlend};
  cmd.backdrop.modeParams = {menu ? 1.0f : 0.0f, std::clamp(intensity, 0.0f, 1.0f),
                             std::clamp(danger, 0.0f, 1.0f),
                             kingArena ? 1.0f : 0.0f
                            };
  m_data->drawCommands.push_back(cmd);
}

void Renderer::DrawFrostCorners(glm::vec2 size, float time, float intensity,
                                float lightBlend, float warmBounce) {
  DrawCmd cmd{};
  cmd.kind = DrawKind::FrostCorners;
  cmd.frost.viewTime = {size.x, size.y, time, lightBlend};
  cmd.frost.style = {intensity, warmBounce, 1.0f, 0.0f};
  m_data->drawCommands.push_back(cmd);
}

void Renderer::PushScissor(const glm::vec2 &bottomLeftPx,
                           const glm::vec2 &sizePx,
                           float framebufferHeight) {
  const int rx = std::max(0, static_cast<int>(std::floor(bottomLeftPx.x)));
  const int topPx = static_cast<int>(
      std::floor(framebufferHeight - (bottomLeftPx.y + sizePx.y)));
  const int ry = std::max(0, topPx);
  const int rw = std::max(1, static_cast<int>(std::ceil(sizePx.x)));
  const int rh = std::max(1, static_cast<int>(std::ceil(sizePx.y)));
  m_data->scissorActive = true;
  m_data->scissorRect = {rx, ry, rw, rh};
}

void Renderer::ClearScissor() {
  m_data->scissorActive = false;
}

bool Renderer::HasWinterAtlas() const {
  return m_data && m_data->winterAtlasTex != nullptr;
}

void Renderer::ReleaseWinterAtlas() {
  if (!m_data || !m_device || !m_data->winterAtlasTex) {
    return;
  }
  SDL_WaitForGPUIdle(m_device);
  SDL_ReleaseGPUTexture(m_device, m_data->winterAtlasTex);
  m_data->winterAtlasTex = nullptr;
  m_data->winterAtlasW = 0;
  m_data->winterAtlasH = 0;
}

void Renderer::SetWinterAtlasEnv(float timeSec, float lightBlend) {
  if (!m_data) {
    return;
  }
  m_data->winterAtlasTime = timeSec;
  m_data->winterLightBlend = std::clamp(lightBlend, 0.0f, 1.0f);
}

bool Renderer::UploadWinterPixelAtlas(int width, int height,
                                      const uint8_t *albedoRgba,
                                      const uint8_t *attrRgba) {
  if (!m_device || !m_data || width <= 0 || height <= 0 || !albedoRgba ||
      !attrRgba) {
    return false;
  }

  ReleaseWinterAtlas();
  SDL_GPUTextureCreateInfo tci{};
  tci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
  tci.format = kBlockFormat;
  tci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
  tci.width = static_cast<Uint32>(width);
  tci.height = static_cast<Uint32>(height);
  tci.layer_count_or_depth = 2;
  tci.num_levels = 1;
  tci.sample_count = SDL_GPU_SAMPLECOUNT_1;
  m_data->winterAtlasTex = SDL_CreateGPUTexture(m_device, &tci);
  if (!m_data->winterAtlasTex) {
    return false;
  }
  m_data->winterAtlasW = width;
  m_data->winterAtlasH = height;

  const size_t layerBytes =
      static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
  SDL_GPUTransferBufferCreateInfo xci{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                      static_cast<Uint32>(layerBytes * 2u), 0};
  SDL_GPUTransferBuffer *xfer = SDL_CreateGPUTransferBuffer(m_device, &xci);
  if (!xfer) {
    ReleaseWinterAtlas();
    return false;
  }
  auto *mapped =
      static_cast<uint8_t *>(SDL_MapGPUTransferBuffer(m_device, xfer, false));
  std::memcpy(mapped, albedoRgba, layerBytes);
  std::memcpy(mapped + layerBytes, attrRgba, layerBytes);
  SDL_UnmapGPUTransferBuffer(m_device, xfer);

  SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
  SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
  for (Uint32 layer = 0; layer < 2; ++layer) {
    SDL_GPUTextureTransferInfo src{};
    src.transfer_buffer = xfer;
    src.offset = static_cast<Uint32>(layer * layerBytes);
    SDL_GPUTextureRegion dst{};
    dst.texture = m_data->winterAtlasTex;
    dst.layer = layer;
    dst.mip_level = 0;
    dst.w = static_cast<Uint32>(width);
    dst.h = static_cast<Uint32>(height);
    dst.d = 1;
    SDL_UploadToGPUTexture(cp, &src, &dst, false);
  }
  SDL_EndGPUCopyPass(cp);
  SDL_SubmitGPUCommandBuffer(cmd);
  SDL_ReleaseGPUTransferBuffer(m_device, xfer);
  return true;
}

void Renderer::DrawAtlasSprite(const glm::mat4 &transform,
                               const glm::vec2 &uvMin, const glm::vec2 &uvMax,
                               const glm::vec4 &tint, float shaderMode) {
  if (!m_data->frameActive || !m_data->winterAtlasTex) {
    return;
  }
  const auto firstQuad =
      static_cast<uint32_t>(m_data->frameSpriteVerts.size() / 4);
  const glm::vec2 corners[4] = {
      {-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
  const glm::vec2 uvs[4] = {
      {uvMin.x, uvMax.y}, {uvMax.x, uvMax.y}, {uvMax.x, uvMin.y}, {uvMin.x, uvMin.y}};
  for (int i = 0; i < 4; ++i) {
    const glm::vec4 wp = transform * glm::vec4(corners[i], 0.0f, 1.0f);
    m_data->frameSpriteVerts.push_back({{wp.x, wp.y}, uvs[i], tint, shaderMode});
  }
  auto &cmds = m_data->drawCommands;
  if (!cmds.empty() && cmds.back().kind == DrawKind::AtlasQuads &&
      cmds.back().matrixIdx == m_data->currentMatrixIdx &&
      SameClip(cmds.back(), m_data->scissorActive, m_data->scissorRect)) {
    cmds.back().count += 1;
  } else {
    DrawCmd cmd{};
    cmd.kind = DrawKind::AtlasQuads;
    cmd.matrixIdx = m_data->currentMatrixIdx;
    cmd.first = firstQuad;
    cmd.count = 1;
    cmd.hasScissor = m_data->scissorActive;
    cmd.scissor = m_data->scissorRect;
    cmds.push_back(cmd);
  }
}

void Renderer::DrawSnowCrystals(const SnowInstance *instances, size_t count,
                                const glm::mat4 &projection) {
  if (!instances || count == 0) {
    return;
  }
  if (m_data->frameMatrices.empty() ||
      m_data->frameMatrices.back() != projection) {
    m_data->frameMatrices.push_back(projection);
  }
  const auto matrixIdx =
      static_cast<uint32_t>(m_data->frameMatrices.size() - 1);
  const auto first =
      static_cast<uint32_t>(m_data->frameSnowInstances.size());
  m_data->frameSnowInstances.insert(m_data->frameSnowInstances.end(), instances,
                                    instances + count);
  auto &cmds = m_data->drawCommands;
  if (!cmds.empty() && cmds.back().kind == DrawKind::SnowCrystals &&
      cmds.back().matrixIdx == matrixIdx &&
      SameClip(cmds.back(), m_data->scissorActive, m_data->scissorRect)) {
    cmds.back().count += static_cast<uint32_t>(count);
  } else {
    DrawCmd cmd{};
    cmd.kind = DrawKind::SnowCrystals;
    cmd.matrixIdx = matrixIdx;
    cmd.first = first;
    cmd.count = static_cast<uint32_t>(count);
    cmd.hasScissor = m_data->scissorActive;
    cmd.scissor = m_data->scissorRect;
    cmds.push_back(cmd);
  }
}

float Renderer::DetectedDisplayHz() const {
  if (!m_window) {
    return 60.0f;
  }
  const SDL_DisplayID disp = SDL_GetDisplayForWindow(m_window);
  if (disp == 0) {
    return 60.0f;
  }
  if (const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(disp)) {
    if (mode->refresh_rate >= 24.0f && mode->refresh_rate <= 480.0f) {
      return mode->refresh_rate;
    }
  }
  return 60.0f;
}

void Renderer::DrawSaveIconBackdrop(glm::vec4 primary, glm::vec4 secondary,
                                    bool smallMode) {
  DrawCmd cmd{};
  cmd.kind = DrawKind::SaveIcon;
  cmd.saveIcon.primary = primary;
  cmd.saveIcon.secondary = secondary;
  cmd.saveIcon.flags = {smallMode ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f};
  m_data->drawCommands.push_back(cmd);
}

void Renderer::DrawRoundedPanel(const glm::vec2 &position,
                                const glm::vec2 &size, const glm::vec4 &color,
                                float cornerRadius, float borderWidth,
                                const glm::vec4 &borderColor,
                                const glm::mat4 &projection, float sheen,
                                float sheenPhase) {
  if (m_data->frameMatrices.empty() ||
      m_data->frameMatrices.back() != projection) {
    m_data->frameMatrices.push_back(projection);
  }
  const auto matrixIdx =
    static_cast<uint32_t>(m_data->frameMatrices.size() - 1);
  const auto first = static_cast<uint32_t>(m_data->frameUiInstances.size());
  m_data->frameUiInstances.push_back({
    {position.x + size.x * 0.5f, position.y + size.y * 0.5f, size.x, size.y},
    color,
    borderColor,
    {cornerRadius, borderWidth, sheen, sheenPhase},
  });

  auto &cmds = m_data->drawCommands;
  if (!cmds.empty() && cmds.back().kind == DrawKind::UiShapes &&
      cmds.back().matrixIdx == matrixIdx &&
      SameClip(cmds.back(), m_data->scissorActive, m_data->scissorRect)) {
    cmds.back().count += 1;
  } else {
    DrawCmd cmd{};
    cmd.kind = DrawKind::UiShapes;
    cmd.matrixIdx = matrixIdx;
    cmd.first = first;
    cmd.count = 1;
    cmd.hasScissor = m_data->scissorActive;
    cmd.scissor = m_data->scissorRect;
    cmds.push_back(cmd);
  }
}

void Renderer::DrawPanelWithShadow(
  const glm::vec2 &position, const glm::vec2 &size, const glm::vec4 &color,
  float cornerRadius, float borderWidth, const glm::vec4 &borderColor,
  const glm::vec2 &shadowOffset, float shadowBlur,
  const glm::vec4 &shadowColor, const glm::mat4 &projection) {
  for (int i = 3; i > 0; --i) {
    const auto fi = static_cast<float>(i);
    float alpha = shadowColor.a * (1.0f - (fi / 4.0f));
    glm::vec4 layerColor = {shadowColor.r, shadowColor.g, shadowColor.b, alpha};
    glm::vec2 layerOffset = shadowOffset * fi / 3.0f;
    glm::vec2 layerSize = size + glm::vec2(shadowBlur * fi / 3.0f);
    DrawRoundedPanel(position + layerOffset - glm::vec2(shadowBlur * fi / 6.0f),
                     layerSize, layerColor, cornerRadius + (fi * 2.0f), 0.0f,
    {0, 0, 0, 0}, projection);
  }
  DrawRoundedPanel(position, size, color, cornerRadius, borderWidth,
                   borderColor, projection);
}

uint32_t Renderer::CreateStaticGrid(int width, int height, float cellSize,
                                    const glm::vec2 &offset) {
  const uint32_t gridId = m_data->nextGridId++;
  StaticGrid grid;
  const glm::vec4 white{1.0f};
  for (int x = 0; x <= width; ++x) {
    const float px = offset.x + static_cast<float>(x) * cellSize;
    grid.pendingVertices.push_back({{px, offset.y}, {0, 0}, white, 0.f});
    grid.pendingVertices.push_back(
    {{px, offset.y + static_cast<float>(height) * cellSize}, {0, 0}, white, 0.f});
  }
  for (int y = 0; y <= height; ++y) {
    const float py = offset.y + static_cast<float>(y) * cellSize;
    grid.pendingVertices.push_back({{offset.x, py}, {0, 0}, white, 0.f});
    grid.pendingVertices.push_back(
    {{offset.x + static_cast<float>(width) * cellSize, py}, {0, 0}, white, 0.f});
  }
  grid.vertexCount = static_cast<uint32_t>(grid.pendingVertices.size());
  grid.needsUpload = true;
  m_data->staticGrids.emplace(gridId, std::move(grid));
  return gridId;
}

void Renderer::DestroyStaticGrid(uint32_t gridId) {
  auto it = m_data->staticGrids.find(gridId);
  if (it != m_data->staticGrids.end()) {
    if (it->second.vertexBuffer != nullptr && m_device != nullptr) {
      SDL_ReleaseGPUBuffer(m_device, it->second.vertexBuffer);
    }
    m_data->staticGrids.erase(it);
  }
}

void Renderer::DrawStaticGrid(uint32_t gridId, const glm::vec4 &color) {
  if (!m_data->frameActive || !m_data->staticGrids.contains(gridId)) {
    return;
  }
  DrawCmd cmd{};
  cmd.kind = DrawKind::StaticGridLines;
  cmd.matrixIdx = m_data->currentMatrixIdx;
  cmd.gridId = gridId;
  cmd.color = color;
  m_data->drawCommands.push_back(cmd);
}

Renderer::TextureHandle Renderer::GetOrCreateBlockTexture(
  const glm::vec4 &color) {
  if (auto it = m_data->blockTextureCache.find(color);
      it != m_data->blockTextureCache.end()) {
    return it->second;
  }
  if (m_data->nextBlockLayer >= kBlockArrayCapacity) {
    return 0;
  }
  const uint32_t layer = m_data->nextBlockLayer++;
  const TextureHandle handle = layer + 1;
  m_data->blockTextureCache[color] = handle;
  m_data->pendingBlockRenders.push_back({layer, color});
  return handle;
}

void Renderer::ClearBlockTextureCache() {
  m_data->blockTextureCache.clear();
  m_data->pendingBlockRenders.clear();
  m_data->nextBlockLayer = 0;
}

bool Renderer::UploadFontAtlas(int width, int height, int mipLevels,
                               const uint8_t *r8Pixels) {
  if (!m_device || width <= 0 || height <= 0 || mipLevels < 1 || !r8Pixels) {
    return false;
  }
  const bool supportsR8 = SDL_GPUTextureSupportsFormat(
                            m_device, SDL_GPU_TEXTUREFORMAT_R8_UNORM, SDL_GPU_TEXTURETYPE_2D,
                            SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
  const SDL_GPUTextureFormat fmt = supportsR8
                                   ? SDL_GPU_TEXTUREFORMAT_R8_UNORM
                                   : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

  if (m_data->fontAtlasTex &&
      (m_data->fontAtlasW != width || m_data->fontAtlasH != height ||
       m_data->fontAtlasMipLevels != mipLevels ||
       m_data->fontAtlasFormat != fmt)) {
    SDL_ReleaseGPUTexture(m_device, m_data->fontAtlasTex);
    m_data->fontAtlasTex = nullptr;
  }

  if (!m_data->fontAtlasTex) {
    SDL_GPUTextureCreateInfo tci{};
    tci.type = SDL_GPU_TEXTURETYPE_2D;
    tci.format = fmt;
    tci.usage =
      SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    tci.width = static_cast<Uint32>(width);
    tci.height = static_cast<Uint32>(height);
    tci.layer_count_or_depth = 1;
    tci.num_levels = static_cast<Uint32>(mipLevels);
    tci.sample_count = SDL_GPU_SAMPLECOUNT_1;
    m_data->fontAtlasTex = SDL_CreateGPUTexture(m_device, &tci);
    if (!m_data->fontAtlasTex) {
      SDL_Log("Failed to create font atlas texture: %s", SDL_GetError());
      return false;
    }
    m_data->fontAtlasW = width;
    m_data->fontAtlasH = height;
    m_data->fontAtlasMipLevels = mipLevels;
    m_data->fontAtlasFormat = fmt;
  }

  const size_t pixelCount = static_cast<size_t>(width) * height;
  if (supportsR8) {
    m_data->pendingFontBytes.assign(r8Pixels, r8Pixels + pixelCount);
  } else {
    m_data->pendingFontBytes.resize(pixelCount * 4);
    for (size_t i = 0; i < pixelCount; ++i) {
      const uint8_t v = r8Pixels[i];
      m_data->pendingFontBytes[i * 4 + 0] = v;
      m_data->pendingFontBytes[i * 4 + 1] = v;
      m_data->pendingFontBytes[i * 4 + 2] = v;
      m_data->pendingFontBytes[i * 4 + 3] = 255;
    }
  }
  m_data->pendingFontUpload = true;
  return true;
}

void Renderer::DrawTextQuads(const glm::mat4 &projection,
                             const glm::vec4 &color, const SpriteQuad *quads,
                             size_t count) {
  if (!m_data->fontAtlasTex || !quads || count == 0) {
    return;
  }
  if (m_data->frameMatrices.empty() ||
      m_data->frameMatrices.back() != projection) {
    m_data->frameMatrices.push_back(projection);
  }
  const auto matrixIdx =
    static_cast<uint32_t>(m_data->frameMatrices.size() - 1);
  const auto firstQuad =
    static_cast<uint32_t>(m_data->frameSpriteVerts.size() / 4);
  for (size_t q = 0; q < count; ++q) {
    for (const auto &src : quads[q].v) {
      SpriteQuad::Vertex v = src;
      v.color = color;
      v.layer = 0.0f;
      m_data->frameSpriteVerts.push_back(v);
    }
  }
  auto &cmds = m_data->drawCommands;
  if (!cmds.empty() && cmds.back().kind == DrawKind::TextQuads &&
      cmds.back().matrixIdx == matrixIdx &&
      SameClip(cmds.back(), m_data->scissorActive, m_data->scissorRect)) {
    cmds.back().count += static_cast<uint32_t>(count);
  } else {
    DrawCmd cmd{};
    cmd.kind = DrawKind::TextQuads;
    cmd.matrixIdx = matrixIdx;
    cmd.first = firstQuad;
    cmd.count = static_cast<uint32_t>(count);
    cmd.hasScissor = m_data->scissorActive;
    cmd.scissor = m_data->scissorRect;
    cmds.push_back(cmd);
  }
}

void Renderer::EndSceneAndDrawBloom(float intensity, float threshold,
                                    float impactPunch) {
  if (!SubmitScene(true, intensity, threshold, impactPunch, nullptr)) {
    m_hasError = true;
  }
}

void Renderer::EndSceneWithoutBloom() {
  if (!SubmitScene(false, 0.0f, 0.7f, 0.0f, nullptr)) {
    m_hasError = true;
  }
}

bool Renderer::EndSceneAndReadbackRGBA(std::vector<uint8_t> &outRgba,
                                       bool applyBloom, float intensity,
                                       float threshold) {
  return SubmitScene(applyBloom, intensity, threshold, 0.0f, &outRgba);
}

bool Renderer::SubmitScene(bool applyBloom, float intensity, float threshold,
                           float impactPunch,
                           std::vector<uint8_t> *readbackRgba) {
  if (!m_data->sceneRecording) {
    return true;
  }
  m_data->sceneRecording = false;
  if (!m_device) {
    return false;
  }

  const bool offscreenReadback = (readbackRgba != nullptr);
  SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
  if (!cmd) {
    SDL_Log("SDL_AcquireGPUCommandBuffer failed: %s", SDL_GetError());
    return false;
  }

  SDL_GPUTexture *swapchainTex = nullptr;
  auto swW = static_cast<Uint32>(m_data->captureWidth);
  auto swH = static_cast<Uint32>(m_data->captureHeight);
  if (!offscreenReadback) {
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmd, m_window, &swapchainTex,
        &swW, &swH)) {
      SDL_Log("SDL_WaitAndAcquireGPUSwapchainTexture failed: %s", SDL_GetError());
      SDL_CancelGPUCommandBuffer(cmd);
      return false;
    }
    if (swapchainTex == nullptr || swW == 0 || swH == 0) {
      // Window minimized or occluded; skip this frame cleanly.
      SDL_CancelGPUCommandBuffer(cmd);
      return true;
    }
  }

  const int sceneW = static_cast<int>(swW);
  const int sceneH = static_cast<int>(swH);
  if (!EnsureSceneTargets(sceneW, sceneH, applyBloom, offscreenReadback)) {
    SDL_CancelGPUCommandBuffer(cmd);
    return false;
  }

  // Ensure dynamic GPU buffers are large enough for this frame.
  const auto neededVerts =
    static_cast<uint32_t>(m_data->frameSpriteVerts.size());
  const uint32_t neededQuads = neededVerts / 4;
  if (neededQuads > m_data->spriteQuadIBCapacity) {
    uint32_t newQuadCap = m_data->spriteQuadIBCapacity;
    while (newQuadCap < neededQuads) {
      newQuadCap *= 2;
    }
    SDL_ReleaseGPUBuffer(m_device, m_data->spriteQuadIB);
    const uint32_t ibBytes = newQuadCap * 6 * sizeof(uint32_t);
    SDL_GPUBufferCreateInfo ibci{SDL_GPU_BUFFERUSAGE_INDEX, ibBytes, 0};
    m_data->spriteQuadIB = SDL_CreateGPUBuffer(m_device, &ibci);
    SDL_GPUTransferBufferCreateInfo tci{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                        ibBytes, 0};
    SDL_GPUTransferBuffer *xfer = SDL_CreateGPUTransferBuffer(m_device, &tci);
    auto *indices =
      static_cast<uint32_t *>(SDL_MapGPUTransferBuffer(m_device, xfer, false));
    for (uint32_t q = 0; q < newQuadCap; ++q) {
      const uint32_t base = q * 4;
      const size_t idx = static_cast<size_t>(q) * 6;
      indices[idx + 0] = base + 0;
      indices[idx + 1] = base + 1;
      indices[idx + 2] = base + 2;
      indices[idx + 3] = base + 2;
      indices[idx + 4] = base + 3;
      indices[idx + 5] = base + 0;
    }
    SDL_UnmapGPUTransferBuffer(m_device, xfer);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTransferBufferLocation src{xfer, 0};
    SDL_GPUBufferRegion dst{m_data->spriteQuadIB, 0, ibBytes};
    SDL_UploadToGPUBuffer(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    SDL_ReleaseGPUTransferBuffer(m_device, xfer);
    m_data->spriteQuadIBCapacity = newQuadCap;
  }

  if (neededVerts > m_data->spriteVertexCapacity) {
    uint32_t newCap = m_data->spriteVertexCapacity;
    while (newCap < neededVerts) {
      newCap *= 2;
    }
    SDL_ReleaseGPUBuffer(m_device, m_data->spriteVB);
    SDL_GPUBufferCreateInfo bci{
      SDL_GPU_BUFFERUSAGE_VERTEX,
      newCap *static_cast<uint32_t>(sizeof(SpriteQuad::Vertex)), 0};
    m_data->spriteVB = SDL_CreateGPUBuffer(m_device, &bci);
    m_data->spriteVertexCapacity = newCap;
  }

  const auto neededUi =
    static_cast<uint32_t>(m_data->frameUiInstances.size());
  if (neededUi > m_data->uiInstanceCapacity) {
    uint32_t newCap = m_data->uiInstanceCapacity;
    while (newCap < neededUi) {
      newCap *= 2;
    }
    SDL_ReleaseGPUBuffer(m_device, m_data->uiInstanceVB);
    SDL_GPUBufferCreateInfo bci{
      SDL_GPU_BUFFERUSAGE_VERTEX,
      newCap *static_cast<uint32_t>(sizeof(UiShapeInstance)), 0};
    m_data->uiInstanceVB = SDL_CreateGPUBuffer(m_device, &bci);
    m_data->uiInstanceCapacity = newCap;
  }

  const auto neededSnow =
      static_cast<uint32_t>(m_data->frameSnowInstances.size());
  if (neededSnow > m_data->snowInstanceCapacity) {
    uint32_t newCap = std::max(kInitialSnowCapacity, m_data->snowInstanceCapacity);
    while (newCap < neededSnow) {
      newCap *= 2;
    }
    SDL_ReleaseGPUBuffer(m_device, m_data->snowInstanceVB);
    SDL_GPUBufferCreateInfo bci{
        SDL_GPU_BUFFERUSAGE_VERTEX,
        newCap * static_cast<uint32_t>(sizeof(SnowInstance)), 0};
    m_data->snowInstanceVB = SDL_CreateGPUBuffer(m_device, &bci);
    m_data->snowInstanceCapacity = newCap;
  }

  const uint32_t spriteBytes =
    neededVerts * static_cast<uint32_t>(sizeof(SpriteQuad::Vertex));
  const uint32_t uiBytes =
    neededUi * static_cast<uint32_t>(sizeof(UiShapeInstance));
  const uint32_t snowBytes =
    neededSnow * static_cast<uint32_t>(sizeof(SnowInstance));
  const uint32_t totalFrameBytes = spriteBytes + uiBytes + snowBytes;
  if (totalFrameBytes > m_data->frameTransferCapacity) {
    uint32_t newCap = m_data->frameTransferCapacity;
    while (newCap < totalFrameBytes) {
      newCap *= 2;
    }
    SDL_ReleaseGPUTransferBuffer(m_device, m_data->frameTransfer);
    SDL_GPUTransferBufferCreateInfo tci{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                        newCap, 0};
    m_data->frameTransfer = SDL_CreateGPUTransferBuffer(m_device, &tci);
    m_data->frameTransferCapacity = newCap;
  }

  // 1) Consolidated CopyPass: dynamic frame vertices/instances, static grids, font atlas
  bool hasStaticGridUploads = false;
  for (const auto &[id, g] : m_data->staticGrids) {
    if (g.needsUpload && !g.pendingVertices.empty()) {
      hasStaticGridUploads = true;
      break;
    }
  }
  std::vector<SDL_GPUTransferBuffer *> tempUploadBufs;
  if (totalFrameBytes > 0 || hasStaticGridUploads || m_data->pendingFontUpload) {
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
    if (totalFrameBytes > 0) {
      auto *dstPtr = static_cast<uint8_t *>(
                       SDL_MapGPUTransferBuffer(m_device, m_data->frameTransfer, true));
      if (spriteBytes > 0) {
        std::memcpy(dstPtr, m_data->frameSpriteVerts.data(), spriteBytes);
      }
      if (uiBytes > 0) {
        std::memcpy(dstPtr + spriteBytes, m_data->frameUiInstances.data(),
                    uiBytes);
      }
      if (snowBytes > 0) {
        std::memcpy(dstPtr + spriteBytes + uiBytes,
                    m_data->frameSnowInstances.data(), snowBytes);
      }
      SDL_UnmapGPUTransferBuffer(m_device, m_data->frameTransfer);

      if (spriteBytes > 0) {
        SDL_GPUTransferBufferLocation src{m_data->frameTransfer, 0};
        SDL_GPUBufferRegion dst{m_data->spriteVB, 0, spriteBytes};
        SDL_UploadToGPUBuffer(cp, &src, &dst, true);
      }
      if (uiBytes > 0) {
        SDL_GPUTransferBufferLocation src{m_data->frameTransfer, spriteBytes};
        SDL_GPUBufferRegion dst{m_data->uiInstanceVB, 0, uiBytes};
        SDL_UploadToGPUBuffer(cp, &src, &dst, true);
      }
      if (snowBytes > 0) {
        SDL_GPUTransferBufferLocation src{m_data->frameTransfer,
                                          spriteBytes + uiBytes};
        SDL_GPUBufferRegion dst{m_data->snowInstanceVB, 0, snowBytes};
        SDL_UploadToGPUBuffer(cp, &src, &dst, true);
      }
    }

    for (auto &[id, grid] : m_data->staticGrids) {
      if (!grid.needsUpload || grid.pendingVertices.empty()) {
        continue;
      }
      const auto bytes =
        static_cast<uint32_t>(grid.pendingVertices.size() *
                              sizeof(SpriteQuad::Vertex));
      SDL_GPUBufferCreateInfo bci{SDL_GPU_BUFFERUSAGE_VERTEX, bytes, 0};
      grid.vertexBuffer = SDL_CreateGPUBuffer(m_device, &bci);
      SDL_GPUTransferBufferCreateInfo tci{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                          bytes, 0};
      SDL_GPUTransferBuffer *xfer =
        SDL_CreateGPUTransferBuffer(m_device, &tci);
      void *mapped = SDL_MapGPUTransferBuffer(m_device, xfer, false);
      std::memcpy(mapped, grid.pendingVertices.data(), bytes);
      SDL_UnmapGPUTransferBuffer(m_device, xfer);

      SDL_GPUTransferBufferLocation src{xfer, 0};
      SDL_GPUBufferRegion dst{grid.vertexBuffer, 0, bytes};
      SDL_UploadToGPUBuffer(cp, &src, &dst, false);
      tempUploadBufs.push_back(xfer);
      grid.pendingVertices.clear();
      grid.needsUpload = false;
    }

    if (m_data->pendingFontUpload && m_data->fontAtlasTex &&
        !m_data->pendingFontBytes.empty()) {
      const auto bytes =
        static_cast<uint32_t>(m_data->pendingFontBytes.size());
      SDL_GPUTransferBufferCreateInfo tci{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                          bytes, 0};
      SDL_GPUTransferBuffer *xfer =
        SDL_CreateGPUTransferBuffer(m_device, &tci);
      void *mapped = SDL_MapGPUTransferBuffer(m_device, xfer, false);
      std::memcpy(mapped, m_data->pendingFontBytes.data(), bytes);
      SDL_UnmapGPUTransferBuffer(m_device, xfer);

      SDL_GPUTextureTransferInfo src{};
      src.transfer_buffer = xfer;
      SDL_GPUTextureRegion dst{};
      dst.texture = m_data->fontAtlasTex;
      dst.w = static_cast<Uint32>(m_data->fontAtlasW);
      dst.h = static_cast<Uint32>(m_data->fontAtlasH);
      dst.d = 1;
      SDL_UploadToGPUTexture(cp, &src, &dst, true);
      tempUploadBufs.push_back(xfer);
    }
    SDL_EndGPUCopyPass(cp);
  }

  for (SDL_GPUTransferBuffer *tb : tempUploadBufs) {
    SDL_ReleaseGPUTransferBuffer(m_device, tb);
  }

  if (m_data->pendingFontUpload && m_data->fontAtlasTex) {
    if (m_data->fontAtlasMipLevels > 1) {
      SDL_GenerateMipmapsForGPUTexture(cmd, m_data->fontAtlasTex);
    }
    m_data->pendingFontUpload = false;
    m_data->pendingFontBytes.clear();
  }

  // 2) Render any newly requested cached 64x64 block textures into blockArrayTex.
  if (!m_data->pendingBlockRenders.empty()) {
    const glm::mat4 ortho = glm::ortho(
                              0.0f, static_cast<float>(kBlockTexSize),
                              static_cast<float>(kBlockTexSize), 0.0f, -1.0f, 1.0f);
    for (const auto &pending : m_data->pendingBlockRenders) {
      // Build 5 quads (1 base + 4 pixel glints) = 20 vertices.
      std::array<SpriteQuad::Vertex, 20> verts{};
      const glm::vec2 corners[4] = {
        {-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}
      };
      auto pushQuad = [&](size_t quadIdx, glm::vec2 center, glm::vec2 qSize,
      glm::vec4 col) {
        for (int i = 0; i < 4; ++i) {
          verts[quadIdx * 4 + i] = {
            {
              center.x + corners[i].x * qSize.x,
              center.y + corners[i].y *qSize.y
            },
            {0.0f, 0.0f},
            col,
            0.0f,
          };
        }
      };
      const float half = kBlockTexSize * 0.5f;
      const float hs = kBlockTexSize / 7.0f;
      const glm::vec4 hl(1.0f, 1.0f, 1.0f, std::min(pending.color.a * 2.0f, 1.0f));
      pushQuad(0, {half, half}, {float(kBlockTexSize), float(kBlockTexSize)},
               pending.color);
      pushQuad(1, {half - hs * 3.0f, half - hs * 3.0f}, {hs, hs}, hl);
      pushQuad(2, {half - hs * 2.0f, half - hs * 2.0f}, {hs, hs}, hl);
      pushQuad(3, {half - hs * 2.0f, half - hs * 1.0f}, {hs, hs}, hl);
      pushQuad(4, {half - hs * 1.0f, half - hs * 2.0f}, {hs, hs}, hl);

      void *mapped =
        SDL_MapGPUTransferBuffer(m_device, m_data->blockScratchTransfer, true);
      std::memcpy(mapped, verts.data(), sizeof(verts));
      SDL_UnmapGPUTransferBuffer(m_device, m_data->blockScratchTransfer);

      SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
      SDL_GPUTransferBufferLocation src{m_data->blockScratchTransfer, 0};
      SDL_GPUBufferRegion dst{m_data->blockScratchVB, 0, sizeof(verts)};
      SDL_UploadToGPUBuffer(cp, &src, &dst, true);
      SDL_EndGPUCopyPass(cp);

      SDL_GPUColorTargetInfo cti{};
      cti.texture = m_data->blockArrayTex;
      cti.layer_or_depth_plane = pending.layer;
      cti.clear_color = {0.0f, 0.0f, 0.0f, 0.0f};
      cti.load_op = SDL_GPU_LOADOP_CLEAR;
      cti.store_op = SDL_GPU_STOREOP_STORE;
      cti.cycle = false;
      SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &cti, 1, nullptr);
      SDL_BindGPUGraphicsPipeline(pass, m_data->blockGenPipeline);
      const SpriteUniforms ubo{ortho, glm::vec4(1.0f)};
      SDL_PushGPUVertexUniformData(cmd, 0, &ubo, sizeof(ubo));
      SDL_GPUBufferBinding vbb{m_data->blockScratchVB, 0};
      SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
      SDL_GPUBufferBinding ibb{m_data->spriteQuadIB, 0};
      SDL_BindGPUIndexBuffer(pass, &ibb, SDL_GPU_INDEXELEMENTSIZE_32BIT);
      SDL_DrawGPUIndexedPrimitives(pass, 5 * 6, 1, 0, 0, 0);
      SDL_EndGPURenderPass(pass);
    }
    m_data->pendingBlockRenders.clear();
  }

  // 3) Main Scene RenderPass (renders MSAA -> resolves directly to sceneTex)
  {
    SDL_GPUColorTargetInfo cti{};
    cti.clear_color = {m_data->clearColor.r, m_data->clearColor.g,
                       m_data->clearColor.b, m_data->clearColor.a
                      };
    cti.load_op = SDL_GPU_LOADOP_CLEAR;
    if (m_data->sampleCount > SDL_GPU_SAMPLECOUNT_1) {
      cti.texture = m_data->msaaSceneTex;
      cti.store_op = SDL_GPU_STOREOP_RESOLVE;
      cti.resolve_texture = m_data->sceneTex;
      cti.cycle = true;
      cti.cycle_resolve_texture = true;
    } else {
      cti.texture = m_data->sceneTex;
      cti.store_op = SDL_GPU_STOREOP_STORE;
      cti.cycle = true;
    }
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &cti, 1, nullptr);
    if (m_data->viewportPad > 0) {
      const auto pad = static_cast<float>(m_data->viewportPad);
      const SDL_GPUViewport vp{pad, pad, static_cast<float>(sceneW) - 2.f * pad,
                               static_cast<float>(sceneH) - 2.f * pad, 0.f, 1.f};
      SDL_SetGPUViewport(pass, &vp);
    }

    SDL_GPUGraphicsPipeline *boundPipe = nullptr;
    auto bindPipe = [&](SDL_GPUGraphicsPipeline * p) {
      if (boundPipe != p) {
        SDL_BindGPUGraphicsPipeline(pass, p);
        boundPipe = p;
      }
    };
    const SDL_Rect fullRect{0, 0, sceneW, sceneH};
    bool curScissor = false;
    SDL_Rect curClip = fullRect;
    SDL_SetGPUScissor(pass, &fullRect);

    for (const auto &c : m_data->drawCommands) {
      if (!SameClip(c, curScissor, curClip)) {
        curScissor = c.hasScissor;
        curClip = c.hasScissor ? c.scissor : fullRect;
        SDL_Rect clamped = curClip;
        clamped.x = std::clamp(clamped.x, 0, sceneW);
        clamped.y = std::clamp(clamped.y, 0, sceneH);
        clamped.w = std::clamp(clamped.w, 1, std::max(1, sceneW - clamped.x));
        clamped.h = std::clamp(clamped.h, 1, std::max(1, sceneH - clamped.y));
        SDL_SetGPUScissor(pass, c.hasScissor ? &clamped : &fullRect);
      }
      switch (c.kind) {
        case DrawKind::Backdrop: {
          bindPipe(m_data->backdropScenePipeline);
          SDL_GPUBufferBinding vbb{m_data->fullscreenTriVB, 0};
          SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
          SDL_GPUTextureSamplerBinding tsb{m_data->starTableTex,
                                           m_data->nearestClampSampler};
          SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
          SDL_PushGPUFragmentUniformData(cmd, 0, &c.backdrop, sizeof(c.backdrop));
          SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
          break;
        }
        case DrawKind::FrostCorners: {
          bindPipe(m_data->frostCornerScenePipeline);
          SDL_GPUBufferBinding vbb{m_data->fullscreenTriVB, 0};
          SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
          SDL_PushGPUFragmentUniformData(cmd, 0, &c.frost, sizeof(c.frost));
          SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
          break;
        }
        case DrawKind::SaveIcon: {
          bindPipe(m_data->saveIconScenePipeline);
          SDL_GPUBufferBinding vbb{m_data->fullscreenTriVB, 0};
          SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
          SDL_PushGPUFragmentUniformData(cmd, 0, &c.saveIcon, sizeof(c.saveIcon));
          SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
          break;
        }
        case DrawKind::SolidQuads:
        case DrawKind::TexturedQuadsLinear:
        case DrawKind::TexturedQuadsNearest:
        case DrawKind::AtlasQuads:
        case DrawKind::TextQuads: {
          SDL_GPUGraphicsPipeline *p = m_data->solidScenePipeline;
          if (c.kind == DrawKind::TexturedQuadsLinear ||
              c.kind == DrawKind::TexturedQuadsNearest) {
            p = m_data->texturedScenePipeline;
          } else if (c.kind == DrawKind::AtlasQuads) {
            p = m_data->atlasScenePipeline;
          } else if (c.kind == DrawKind::TextQuads) {
            p = m_data->textScenePipeline;
          }
          bindPipe(p);
          const SpriteUniforms ubo{m_data->frameMatrices[c.matrixIdx],
                                   glm::vec4(1.0f)};
          SDL_PushGPUVertexUniformData(cmd, 0, &ubo, sizeof(ubo));
          SDL_GPUBufferBinding vbb{m_data->spriteVB, 0};
          SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
          SDL_GPUBufferBinding ibb{m_data->spriteQuadIB, 0};
          SDL_BindGPUIndexBuffer(pass, &ibb, SDL_GPU_INDEXELEMENTSIZE_32BIT);
          if (c.kind == DrawKind::TexturedQuadsLinear ||
              c.kind == DrawKind::TexturedQuadsNearest) {
            SDL_GPUTextureSamplerBinding tsb{
              m_data->blockArrayTex, c.kind == DrawKind::TexturedQuadsNearest
              ? m_data->nearestClampSampler
              : m_data->linearClampSampler};
            SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
          } else if (c.kind == DrawKind::AtlasQuads) {
            SDL_GPUTextureSamplerBinding tsb{m_data->winterAtlasTex,
                                             m_data->nearestClampSampler};
            SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
            const glm::vec4 env{static_cast<float>(std::max(1, m_data->winterAtlasW)),
                                static_cast<float>(std::max(1, m_data->winterAtlasH)),
                                m_data->winterAtlasTime, m_data->winterLightBlend};
            SDL_PushGPUFragmentUniformData(cmd, 0, &env, sizeof(env));
          } else if (c.kind == DrawKind::TextQuads) {
            SDL_GPUTextureSamplerBinding tsb{m_data->fontAtlasTex,
                                             m_data->fontLinearMipSampler};
            SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
          }
          SDL_DrawGPUIndexedPrimitives(pass, c.count * 6, 1, c.first * 6, 0, 0);
          break;
        }
        case DrawKind::UiShapes: {
          bindPipe(m_data->uiShapeScenePipeline);
          SDL_PushGPUVertexUniformData(cmd, 0, &m_data->frameMatrices[c.matrixIdx],
                                       sizeof(glm::mat4));
          const SDL_GPUBufferBinding vbds[2] = {
            {m_data->unitQuadVB, 0},
            {m_data->uiInstanceVB, c.first *static_cast<Uint32>(sizeof(UiShapeInstance))},
          };
          SDL_BindGPUVertexBuffers(pass, 0, vbds, 2);
          SDL_GPUBufferBinding ibb{m_data->unitQuadIB, 0};
          SDL_BindGPUIndexBuffer(pass, &ibb, SDL_GPU_INDEXELEMENTSIZE_16BIT);
          SDL_DrawGPUIndexedPrimitives(pass, 6, c.count, 0, 0, 0);
          break;
        }
        case DrawKind::SnowCrystals: {
          bindPipe(m_data->snowCrystalScenePipeline);
          SDL_PushGPUVertexUniformData(cmd, 0, &m_data->frameMatrices[c.matrixIdx],
                                       sizeof(glm::mat4));
          const SDL_GPUBufferBinding vbds[2] = {
            {m_data->unitQuadVB, 0},
            {m_data->snowInstanceVB, c.first * static_cast<Uint32>(sizeof(SnowInstance))},
          };
          SDL_BindGPUVertexBuffers(pass, 0, vbds, 2);
          SDL_GPUBufferBinding ibb{m_data->unitQuadIB, 0};
          SDL_BindGPUIndexBuffer(pass, &ibb, SDL_GPU_INDEXELEMENTSIZE_16BIT);
          SDL_DrawGPUIndexedPrimitives(pass, 6, c.count, 0, 0, 0);
          break;
        }
        case DrawKind::StaticGridLines: {
          auto it = m_data->staticGrids.find(c.gridId);
          if (it == m_data->staticGrids.end() || !it->second.vertexBuffer) {
            break;
          }
          bindPipe(m_data->linesScenePipeline);
          const SpriteUniforms ubo{m_data->frameMatrices[c.matrixIdx], c.color};
          SDL_PushGPUVertexUniformData(cmd, 0, &ubo, sizeof(ubo));
          SDL_GPUBufferBinding vbb{it->second.vertexBuffer, 0};
          SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
          SDL_DrawGPUPrimitives(pass, it->second.vertexCount, 1, 0, 0);
          break;
        }
      }
    }
    SDL_EndGPURenderPass(pass);
  }

  // 4) Dual-Stage Bloom or Direct Present / Offscreen Readback
  if (applyBloom) {
    // 4a) Extract -> pingpong[0]
    {
      SDL_GPUColorTargetInfo cti{};
      cti.texture = m_data->pingpongTex[0];
      cti.load_op = SDL_GPU_LOADOP_DONT_CARE;
      cti.store_op = SDL_GPU_STOREOP_STORE;
      cti.cycle = true;
      SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &cti, 1, nullptr);
      SDL_BindGPUGraphicsPipeline(pass, m_data->bloomExtractPipeline);
      SDL_GPUBufferBinding vbb{m_data->fullscreenTriVB, 0};
      SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
      SDL_GPUTextureSamplerBinding tsb{m_data->sceneTex,
                                       m_data->linearClampSampler};
      SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
      const glm::vec4 extractParams{threshold, 0.0f, 0.0f, 0.0f};
      SDL_PushGPUFragmentUniformData(cmd, 0, &extractParams, sizeof(extractParams));
      SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
      SDL_EndGPURenderPass(pass);
    }

    // 4b) Tight 1/4-res blur (4 passes, 5-tap linear Gaussian)
    const glm::vec2 tightStep{1.0f / static_cast<float>(m_data->blurW),
                              1.0f / static_cast<float>(m_data->blurH)};
    bool horizontal = true;
    for (int i = 0; i < 4; ++i) {
      const int src = horizontal ? 0 : 1;
      const int dst = horizontal ? 1 : 0;
      SDL_GPUColorTargetInfo cti{};
      cti.texture = m_data->pingpongTex[dst];
      cti.load_op = SDL_GPU_LOADOP_DONT_CARE;
      cti.store_op = SDL_GPU_STOREOP_STORE;
      cti.cycle = true;
      SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &cti, 1, nullptr);
      SDL_BindGPUGraphicsPipeline(pass, m_data->blurPipeline);
      SDL_GPUBufferBinding vbb{m_data->fullscreenTriVB, 0};
      SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
      SDL_GPUTextureSamplerBinding tsb{m_data->pingpongTex[src],
                                       m_data->linearClampSampler};
      SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
      const glm::vec4 blurDir{horizontal ? tightStep.x : 0.0f,
                              horizontal ? 0.0f : tightStep.y, 0.0f, 0.0f};
      SDL_PushGPUFragmentUniformData(cmd, 0, &blurDir, sizeof(blurDir));
      SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
      SDL_EndGPURenderPass(pass);
      horizontal = !horizontal;
    }

    // 4c) Wide 1/16-res blur (6 passes)
    const glm::vec2 wideStep{1.0f / static_cast<float>(m_data->wideW),
                             1.0f / static_cast<float>(m_data->wideH)};
    horizontal = true;
    for (int i = 0; i < 6; ++i) {
      const int dst = horizontal ? 1 : 0;
      SDL_GPUTexture *srcTex = (i == 0)
                               ? m_data->pingpongTex[0]
                               : m_data->wideTex[horizontal ? 0 : 1];
      SDL_GPUColorTargetInfo cti{};
      cti.texture = m_data->wideTex[dst];
      cti.load_op = SDL_GPU_LOADOP_DONT_CARE;
      cti.store_op = SDL_GPU_STOREOP_STORE;
      cti.cycle = true;
      SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &cti, 1, nullptr);
      SDL_BindGPUGraphicsPipeline(pass, m_data->blurPipeline);
      SDL_GPUBufferBinding vbb{m_data->fullscreenTriVB, 0};
      SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
      SDL_GPUTextureSamplerBinding tsb{srcTex, m_data->linearClampSampler};
      SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
      const glm::vec4 blurDir{horizontal ? wideStep.x : 0.0f,
                              horizontal ? 0.0f : wideStep.y, 0.0f, 0.0f};
      SDL_PushGPUFragmentUniformData(cmd, 0, &blurDir, sizeof(blurDir));
      SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
      SDL_EndGPURenderPass(pass);
      horizontal = !horizontal;
    }

    // 4d) Combine onto swapchain or offscreen RGBA8 readback target
    SDL_GPUColorTargetInfo cti{};
    cti.texture = offscreenReadback ? m_data->rgba8ReadbackTex : swapchainTex;
    cti.load_op = SDL_GPU_LOADOP_DONT_CARE;
    cti.store_op = SDL_GPU_STOREOP_STORE;
    cti.cycle = offscreenReadback;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &cti, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(
      pass, offscreenReadback ? m_data->bloomCombineRgba8Pipeline
      : m_data->bloomCombinePipeline);
    SDL_GPUBufferBinding vbb{m_data->fullscreenTriVB, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
    const SDL_GPUTextureSamplerBinding tsbs[3] = {
      {m_data->sceneTex, m_data->linearClampSampler},
      {m_data->pingpongTex[0], m_data->linearClampSampler},
      {m_data->wideTex[0], m_data->linearClampSampler},
    };
    SDL_BindGPUFragmentSamplers(pass, 0, tsbs, 3);
    const glm::vec4 combineParams{intensity, impactPunch,
                                  offscreenReadback ? 1.0f : 0.0f, 0.0f};
    SDL_PushGPUFragmentUniformData(cmd, 0, &combineParams,
                                   sizeof(combineParams));
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
  } else if (!offscreenReadback) {
    SDL_GPUColorTargetInfo cti{};
    cti.texture = swapchainTex;
    cti.load_op = SDL_GPU_LOADOP_DONT_CARE;
    cti.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &cti, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, m_data->blitSwapchainPipeline);
    SDL_GPUBufferBinding vbb{m_data->fullscreenTriVB, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
    SDL_GPUTextureSamplerBinding tsb{m_data->sceneTex,
                                     m_data->nearestClampSampler};
    SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
  } else {
    SDL_GPUColorTargetInfo cti{};
    cti.texture = m_data->rgba8ReadbackTex;
    cti.load_op = SDL_GPU_LOADOP_DONT_CARE;
    cti.store_op = SDL_GPU_STOREOP_STORE;
    cti.cycle = true;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &cti, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, m_data->blitRgba8Pipeline);
    SDL_GPUBufferBinding vbb{m_data->fullscreenTriVB, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
    SDL_GPUTextureSamplerBinding tsb{m_data->sceneTex,
                                     m_data->nearestClampSampler};
    SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
  }

  if (offscreenReadback) {
    const uint32_t byteSize = static_cast<uint32_t>(sceneW) * sceneH * 4;
    SDL_GPUTransferBufferCreateInfo dtci{SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
                                         byteSize, 0};
    SDL_GPUTransferBuffer *dlBuf = SDL_CreateGPUTransferBuffer(m_device, &dtci);
    if (!dlBuf) {
      SDL_CancelGPUCommandBuffer(cmd);
      return false;
    }
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion srcReg{m_data->rgba8ReadbackTex, 0, 0, 0, 0, 0,
                                static_cast<Uint32>(sceneW),
                                static_cast<Uint32>(sceneH), 1};
    SDL_GPUTextureTransferInfo dstInfo{dlBuf, 0, static_cast<Uint32>(sceneW),
                                       static_cast<Uint32>(sceneH)};
    SDL_DownloadFromGPUTexture(cp, &srcReg, &dstInfo);
    SDL_EndGPUCopyPass(cp);

    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (!fence || !SDL_WaitForGPUFences(m_device, true, &fence, 1)) {
      if (fence) {
        SDL_ReleaseGPUFence(m_device, fence);
      }
      SDL_ReleaseGPUTransferBuffer(m_device, dlBuf);
      return false;
    }
    SDL_ReleaseGPUFence(m_device, fence);
    const void *mapped = SDL_MapGPUTransferBuffer(m_device, dlBuf, false);
    readbackRgba->resize(byteSize);
    std::memcpy(readbackRgba->data(), mapped, byteSize);
    SDL_UnmapGPUTransferBuffer(m_device, dlBuf);
    SDL_ReleaseGPUTransferBuffer(m_device, dlBuf);
    return true;
  }

  return SDL_SubmitGPUCommandBuffer(cmd);
}
