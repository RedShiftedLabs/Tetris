#pragma once

#include "Shader.h"
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <vector>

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

  // Prevent copying
  Renderer(const Renderer &) = delete;
  Renderer &operator=(const Renderer &) = delete;

  bool Initialize();
  void Shutdown();

  void BeginFrame(const glm::mat4 &projection,
                  const glm::mat4 &view = glm::mat4(1.0f));
  void EndFrame();

  // Basic shape rendering
  void DrawQuad(const glm::vec3 &position, const glm::vec2 &size,
                const glm::vec4 &color = glm::vec4(1.0f));
  void DrawQuad(const glm::mat4 &transform,
                const glm::vec4 &color = glm::vec4(1.0f));

  void DrawQuad(const glm::vec2 &position, const glm::vec2 &size,
                const glm::vec4 &color, const glm::mat4 &projection);

  // Immediate mode style (for simple cases)
  void DrawLine(const glm::vec3 &start, const glm::vec3 &end,
                const glm::vec4 &color = glm::vec4(1.0f));

  void DrawRoundedPanel(const glm::vec2 &position, const glm::vec2 &size,
                        const glm::vec4 &color, float cornerRadius,
                        float borderWidth, const glm::vec4 &borderColor,
                        const glm::mat4 &projection);

  // Batched line rendering - much more efficient for multiple lines
  void BeginBatchLines();
  void AddBatchLine(const glm::vec3 &start, const glm::vec3 &end);
  void EndBatchLines(const glm::vec4 &color = glm::vec4(1.0f));

  // Static grid rendering - optimal for unchanging grids
  uint32_t CreateStaticGrid(int width, int height, float cellSize,
                            const glm::vec2 &offset = glm::vec2(0.0f));
  void DrawStaticGrid(uint32_t gridId,
                      const glm::vec4 &color = glm::vec4(1.0f));
  void DestroyStaticGrid(uint32_t gridId);

  // Utility
  static void SetLineWidth(float width);
  static void EnableWireframe(bool enable);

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

    // Batching data
    std::vector<glm::vec3> batchVertices;
    bool batchActive;

    // Static grids
    std::map<uint32_t, StaticGrid> staticGrids;
    uint32_t nextGridId;
  };

  std::unique_ptr<RenderData> m_data;

  void CreateQuadMesh();
  void CreateLineMesh();
  void CreateBatchMesh();
  bool CreateShaders();
};