#pragma once

#include "Shader.h"
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <vector>

constexpr int BLOCK_TEXTURE_SIZE = 64;
constexpr int NUM_BLOCK_COLORS = 7;
constexpr int ATLAS_WIDTH = BLOCK_TEXTURE_SIZE * NUM_BLOCK_COLORS;
constexpr int ATLAS_HEIGHT = BLOCK_TEXTURE_SIZE;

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

struct QuadVertex {
  glm::vec3 Position;
  glm::vec4 Color;
};

struct Vertex {
  glm::vec3 position;
  glm::vec4 color;
  glm::vec2 texCoord;

  Vertex() = default;
  Vertex(const glm::vec3 &pos, const glm::vec4 &col = glm::vec4(1.0f),
         const glm::vec2 &tex = glm::vec2(0.0f))
      : position(pos), color(col), texCoord(tex) {}
};

class Renderer {
public:
  Renderer();
  ~Renderer();

  Renderer(const Renderer &) = delete;
  Renderer &operator=(const Renderer &) = delete;

  bool Initialize();
  void Shutdown();

  void BeginFrame(const glm::mat4 &projection,
                  const glm::mat4 &view = glm::mat4(1.0f));
  void EndFrame();

  void DrawQuad(const glm::vec3 &position, const glm::vec2 &size,
                const glm::vec4 &color, bool useUniformColor = true,
                bool useProceduralBlock = false);
  void DrawQuad(const glm::mat4 &transform, const glm::vec4 &color,
                bool useUniformColor = true, bool useProceduralBlock = false);

  void DrawQuad(const glm::vec2 &position, const glm::vec2 &size,
                const glm::vec4 &color, const glm::mat4 &projection);

  void DrawLine(const glm::vec3 &start, const glm::vec3 &end,
                const glm::vec4 &color = glm::vec4(1.0f));
  void DrawRoundedPanel(const glm::vec2 &position, const glm::vec2 &size,
                        const glm::vec4 &color, float cornerRadius,
                        float borderWidth, const glm::vec4 &borderColor,
                        const glm::mat4 &projection);

  void BeginBatchLines();
  void AddBatchLine(const glm::vec3 &start, const glm::vec3 &end);
  void EndBatchLines(const glm::vec4 &color = glm::vec4(1.0f));

  Shader *GetBasicShader() { return m_data->basicShader.get(); }

  void BeginBatchQuads();
  void AddQuadToBatch(const glm::mat4 &transform, const glm::vec4 &color);
  void EndBatchQuads();

  uint32_t CreateStaticGrid(int width, int height, float cellSize,
                            const glm::vec2 &offset = glm::vec2(0.0f));
  void DrawStaticGrid(uint32_t gridId,
                      const glm::vec4 &color = glm::vec4(1.0f));
  void DestroyStaticGrid(uint32_t gridId);

  static void SetLineWidth(float width);
  static void EnableWireframe(bool enable);

  void DrawTexturedQuad(const glm::mat4 &transform, const glm::vec4 &tint,
                        GLuint textureID);

  GLuint GetOrCreateBlockTexture(const glm::vec4 &color);

private:
  struct StaticGrid {
    GLuint VAO, VBO;
    uint32_t vertexCount;
  };

  struct RenderData {
    GLuint quadVAO, quadVBO, quadEBO;
    GLuint lineVAO, lineVBO;
    GLuint batchVAO, batchVBO;
    std::unique_ptr<Shader> basicShader;
    std::unique_ptr<Shader> uiShapeShader;
    glm::mat4 projectionMatrix;
    glm::mat4 viewMatrix;
    bool isFrameActive;

    std::vector<glm::vec3> batchVertices;
    bool batchActive;

    std::vector<QuadVertex> quadBatchVertices;
    bool quadBatchActive;

    std::map<uint32_t, StaticGrid> staticGrids;
    uint32_t nextGridId;

    std::map<glm::vec4, GLuint, Vec4Compare> blockTextureCache;
    GLuint renderFBO = 0;
  };

  void CreateBlockTextureAtlas();

  std::unique_ptr<RenderData> m_data;

  void CreateQuadMesh();
  void CreateLineMesh();
  void CreateBatchMesh();
  bool CreateShaders();
};