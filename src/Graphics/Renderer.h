#pragma once

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>
#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <vector>

class Renderer {
public:
  using TextureHandle = uint32_t;

  struct SpriteQuad {
    struct Vertex {
      glm::vec2 pos;
      glm::vec2 uv;
      glm::vec4 color;
      float layer;
    };
    Vertex v[4];
  };

  struct SnowInstance {
    glm::vec4 centerSize; // x, y, radiusPx, rotationRad
    glm::vec4 color;
    glm::vec4 seedParams; // arms, branches, type, shimmer
  };

  Renderer();
  ~Renderer();

  Renderer(const Renderer &) = delete;
  Renderer &operator=(const Renderer &) = delete;

  bool Initialize(SDL_GPUDevice *device, SDL_Window *window = nullptr);
  void Shutdown();
  void OnSwapchainChanged();

  [[nodiscard]] SDL_GPUDevice *Device() const { return m_device; }
  [[nodiscard]] bool HasError() const { return m_hasError; }

  bool BeginSceneCapture(int width, int height, const glm::vec4 &clearColor,
                         int viewportPad = 0);
  void EndSceneAndDrawBloom(float intensity = 0.30f, float threshold = 0.68f,
                            float impactPunch = 0.0f);
  void EndSceneWithoutBloom();
  bool EndSceneAndReadbackRGBA(std::vector<uint8_t> &outRgba,
                               bool applyBloom = false,
                               float intensity = 0.24f,
                               float threshold = 0.68f);

  void BeginFrame(const glm::mat4 &projection,
                  const glm::mat4 &view = glm::mat4(1.0f));
  void EndFrame();
  static void SetLineWidth(float) {}

  void DrawQuad(const glm::mat4 &transform, const glm::vec4 &color);
  void DrawQuad(const glm::vec3 &position, const glm::vec2 &size,
                const glm::vec4 &color);

  void DrawTexturedQuad(const glm::mat4 &transform, const glm::vec4 &tint,
                        TextureHandle texture, bool nearestFilter = false);

  void DrawBackdrop(glm::vec2 size, glm::vec4 blue, glm::vec4 violet,
                    float time, bool menu, float intensity = 0.0f,
                    float danger = 0.0f, bool kingArena = false,
                    float lightBlend = 0.0f);
  void DrawFrostCorners(glm::vec2 size, float time, float intensity,
                        float lightBlend, float warmBounce = 0.6f);
  void PushScissor(const glm::vec2 &bottomLeftPx, const glm::vec2 &sizePx,
                   float framebufferHeight);
  void ClearScissor();
  bool UploadWinterPixelAtlas(int width, int height, const uint8_t *albedoRgba,
                              const uint8_t *attrRgba);
  void ReleaseWinterAtlas();
  [[nodiscard]] bool HasWinterAtlas() const;
  void SetWinterAtlasEnv(float timeSec, float lightBlend);
  void DrawAtlasSprite(const glm::mat4 &transform, const glm::vec2 &uvMin,
                       const glm::vec2 &uvMax,
                       const glm::vec4 &tint = glm::vec4(1.0f),
                       float shaderMode = 0.0f);
  void DrawSnowCrystals(const SnowInstance *instances, size_t count,
                        const glm::mat4 &projection);
  [[nodiscard]] float DetectedDisplayHz() const;
  void DrawSaveIconBackdrop(glm::vec4 primary, glm::vec4 secondary,
                            bool smallMode = false);
  void DrawRoundedPanel(const glm::vec2 &position, const glm::vec2 &size,
                        const glm::vec4 &color, float cornerRadius,
                        float borderWidth, const glm::vec4 &borderColor,
                        const glm::mat4 &projection, float sheen = 0.0f,
                        float sheenPhase = 0.0f);

  void DrawPanelWithShadow(const glm::vec2 &position, const glm::vec2 &size,
                           const glm::vec4 &color, float cornerRadius,
                           float borderWidth, const glm::vec4 &borderColor,
                           const glm::vec2 &shadowOffset, float shadowBlur,
                           const glm::vec4 &shadowColor,
                           const glm::mat4 &projection);

  void DrawStaticGrid(uint32_t gridId,
                      const glm::vec4 &color = glm::vec4(1.0f));
  uint32_t CreateStaticGrid(int width, int height, float cellSize,
                            const glm::vec2 &offset = glm::vec2(0.0f));
  void DestroyStaticGrid(uint32_t gridId);

  void BeginBatchQuads();
  void AddQuadToBatch(const glm::mat4 &transform, const glm::vec4 &color);
  void EndBatchQuads();

  TextureHandle GetOrCreateBlockTexture(const glm::vec4 &color);
  void ClearBlockTextureCache();

  bool UploadFontAtlas(int width, int height, int mipLevels,
                       const uint8_t *r8Pixels);
  void DrawTextQuads(const glm::mat4 &projection, const glm::vec4 &color,
                     const SpriteQuad *quads, size_t count);

private:
  struct RenderData;
  SDL_GPUDevice *m_device = nullptr;
  SDL_Window *m_window = nullptr;
  bool m_hasError = false;
  std::unique_ptr<RenderData> m_data;

  bool CreateSamplersAndMeshes();
  bool CreatePipelines();
  bool CreateSwapchainPipelines();
  bool CreateStarTable();
  bool EnsureSceneTargets(int width, int height, bool needBloom,
                          bool rgba8Offscreen);
  void DestroySceneTargets();
  bool SubmitScene(bool applyBloom, float intensity, float threshold,
                   float impactPunch, std::vector<uint8_t> *readbackRgba);
};
