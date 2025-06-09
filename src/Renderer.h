#pragma once

#include "Shader.h"
#include <glm/glm.hpp>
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

  // Custom mesh rendering
  void DrawMesh(const std::vector<Vertex> &vertices,
                const std::vector<uint32_t> &indices);

  // Immediate mode style (for debug/simple rendering)
  void DrawLine(const glm::vec3 &start, const glm::vec3 &end,
                const glm::vec4 &color = glm::vec4(1.0f));
  void DrawTriangle(const glm::vec3 &p1, const glm::vec3 &p2,
                    const glm::vec3 &p3,
                    const glm::vec4 &color = glm::vec4(1.0f));

  // Utility
  static void SetLineWidth(float width);
  static void EnableWireframe(bool enable);

private:
  struct RenderData {
    GLuint quadVAO, quadVBO, quadEBO;
    GLuint lineVAO, lineVBO;
    std::unique_ptr<Shader> basicShader;
    glm::mat4 projectionMatrix;
    glm::mat4 viewMatrix;
    bool isFrameActive;
  };

  std::unique_ptr<RenderData> m_data;

  void CreateQuadMesh();
  void CreateLineMesh();
  bool CreateBasicShader();
};