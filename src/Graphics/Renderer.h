#pragma once

#include "Shader.h"
#include <glm/glm.hpp>
#include <memory>

struct Vec4Compare;
struct QuadVertex;
struct Vertex;

class Renderer {
public:
  Renderer();
  ~Renderer();

  Renderer(const Renderer &) = delete;
  Renderer &operator=(const Renderer &) = delete;

  bool Initialize();
  void Shutdown();
  bool BeginSceneCapture(int width, int height, const glm::vec4 &clearColor);
  void EndSceneAndDrawBloom(float intensity = 0.26f, float threshold = 0.70f);
  void BeginFrame(const glm::mat4 &projection, const glm::mat4 &view = glm::mat4(1.0f));
  void EndFrame();
  static void SetLineWidth(float width);

  void DrawQuad(const glm::mat4 &transform, const glm::vec4 &color);
  void DrawQuad(const glm::vec3 &position, const glm::vec2 &size, const glm::vec4 &color);

  void DrawTexturedQuad(const glm::mat4 &transform, const glm::vec4 &tint, GLuint textureID);

  void DrawBackdrop(glm::vec2 size, glm::vec4 blue, glm::vec4 violet, float time, bool menu);
  void DrawRoundedPanel(const glm::vec2 &position, const glm::vec2 &size,
                        const glm::vec4 &color, float cornerRadius,
                        float borderWidth, const glm::vec4 &borderColor,
                        const glm::mat4 &projection);

  // Draw panel with shadow/glow effect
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

  GLuint GetOrCreateBlockTexture(const glm::vec4 &color);
  void ClearBlockTextureCache();

private:
  struct StaticGrid;
  struct RenderData;
  std::unique_ptr<RenderData> m_data;

  void CreateQuadMesh();
  void CreateScreenQuadMesh();
  void CreateBatchMesh();
  bool CreateShaders();
  bool CreateBloomShaders();
  bool EnsureBloomTargets(int width, int height);
  void DestroyBloomTargets();
  bool CreateStarTable();

  void _drawBlockToFBO(const glm::vec4 &color);
};
