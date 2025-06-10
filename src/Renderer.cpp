#include "Renderer.h"
#include <iostream>

// Basic vertex shader source
static const char *basicVertexShader = R"(
#version 410 core

layout (location = 0) in vec3 aPosition;
layout (location = 1) in vec4 aColor;
layout (location = 2) in vec2 aTexCoord;

uniform mat4 uProjection;
uniform mat4 uView;
uniform mat4 uModel;

out vec4 FragColor;
out vec2 TexCoord;

void main() {
    FragColor = aColor;
    TexCoord = aTexCoord;
    gl_Position = uProjection * uView * uModel * vec4(aPosition, 1.0);
}
)";

// Basic fragment shader source
static const char *basicFragmentShader = R"(
#version 410 core

in vec4 FragColor;
in vec2 TexCoord;

out vec4 color;

void main() {
    color = FragColor;
}
)";

Renderer::Renderer() : m_data(std::make_unique<RenderData>()) {
  m_data->isFrameActive = false;
}

Renderer::~Renderer() { Shutdown(); }

bool Renderer::Initialize() {
  try {
    if (!CreateBasicShader()) {
      return false;
    }

    CreateQuadMesh();
    CreateLineMesh();

    std::cout << "Renderer initialized successfully" << std::endl;
    return true;
  } catch (const std::exception &e) {
    std::cerr << "Renderer initialization failed: " << e.what() << std::endl;
    return false;
  }
}

void Renderer::Shutdown() {
  if (m_data) {
    if (m_data->quadVAO != 0u) {
      glDeleteVertexArrays(1, &m_data->quadVAO);
      glDeleteBuffers(1, &m_data->quadVBO);
      glDeleteBuffers(1, &m_data->quadEBO);
    }
    if (m_data->lineVAO != 0u) {
      glDeleteVertexArrays(1, &m_data->lineVAO);
      glDeleteBuffers(1, &m_data->lineVBO);
    }
  }
}

bool Renderer::CreateBasicShader() {
  m_data->basicShader = std::make_unique<Shader>();
  return m_data->basicShader->LoadFromSource(basicVertexShader,
                                             basicFragmentShader);
}

void Renderer::CreateQuadMesh() {
  // Quad vertices (position, color, texcoord)
  float quadVertices[] = {
      // positions        // colors           // texture coords
      -0.5f, -0.5f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f,
      0.5f,  -0.5f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f,
      0.5f,  0.5f,  0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
      -0.5f, 0.5f,  0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f};

  uint32_t quadIndices[] = {0, 1, 2, 2, 3, 0};

  glGenVertexArrays(1, &m_data->quadVAO);
  glGenBuffers(1, &m_data->quadVBO);
  glGenBuffers(1, &m_data->quadEBO);

  glBindVertexArray(m_data->quadVAO);

  glBindBuffer(GL_ARRAY_BUFFER, m_data->quadVBO);
  glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices,
               GL_STATIC_DRAW);

  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_data->quadEBO);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(quadIndices), quadIndices,
               GL_STATIC_DRAW);

  // Position attribute
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void *)0);
  glEnableVertexAttribArray(0);

  // Color attribute
  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 9 * sizeof(float),
                        (void *)(3 * sizeof(float)));
  glEnableVertexAttribArray(1);

  // Texture coordinate attribute
  glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 9 * sizeof(float),
                        (void *)(7 * sizeof(float)));
  glEnableVertexAttribArray(2);

  glBindVertexArray(0);
}

void Renderer::CreateLineMesh() {
  glGenVertexArrays(1, &m_data->lineVAO);
  glGenBuffers(1, &m_data->lineVBO);

  glBindVertexArray(m_data->lineVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->lineVBO);

  // We'll upload line data dynamically, so just set up the vertex attributes
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void *)0);
  glEnableVertexAttribArray(0);

  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 9 * sizeof(float),
                        (void *)(3 * sizeof(float)));
  glEnableVertexAttribArray(1);

  glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 9 * sizeof(float),
                        (void *)(7 * sizeof(float)));
  glEnableVertexAttribArray(2);

  glBindVertexArray(0);
}

void Renderer::BeginFrame(const glm::mat4 &projection, const glm::mat4 &view) {
  m_data->projectionMatrix = projection;
  m_data->viewMatrix = view;
  m_data->isFrameActive = true;

  if (m_data->basicShader) {
    m_data->basicShader->Use();
    m_data->basicShader->SetMat4("uProjection", projection);
    m_data->basicShader->SetMat4("uView", view);
  }
}

void Renderer::EndFrame() {
  if (m_data->basicShader) {
    Shader::Unuse();
  }
  m_data->isFrameActive = false;
}

void Renderer::DrawQuad(const glm::vec3 &position, const glm::vec2 &size,
                        const glm::vec4 &color) {
  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model, position);
  model = glm::scale(model, glm::vec3(size.x, size.y, 1.0f));

  DrawQuad(model, color);
}

void Renderer::DrawQuad(const glm::mat4 &transform, const glm::vec4 &color) {
  if (!m_data->isFrameActive || !m_data->basicShader) {
    return;
  }

  // Create quad vertices with the specified color
  float quadVertices[] = {
      // positions        // colors    // texture coords
      -0.5f, -0.5f, 0.0f, color.r, color.g, color.b, color.a, 0.0f, 0.0f,
      0.5f,  -0.5f, 0.0f, color.r, color.g, color.b, color.a, 1.0f, 0.0f,
      0.5f,  0.5f,  0.0f, color.r, color.g, color.b, color.a, 1.0f, 1.0f,
      -0.5f, 0.5f,  0.0f, color.r, color.g, color.b, color.a, 0.0f, 1.0f};

  // Update the vertex buffer with new color data
  glBindVertexArray(m_data->quadVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->quadVBO);
  glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices,
               GL_DYNAMIC_DRAW);

  m_data->basicShader->SetMat4("uModel", transform);

  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);
}

void Renderer::DrawLine(const glm::vec3 &start, const glm::vec3 &end,
                        const glm::vec4 &color) {
  if (!m_data->isFrameActive || !m_data->basicShader) {
    return;
  }

  float lineVertices[] = {start.x, start.y, start.z, color.r, color.g, color.b,
                          color.a, 0.0f,    0.0f,    end.x,   end.y,   end.z,
                          color.r, color.g, color.b, color.a, 0.0f,    0.0f};

  glBindVertexArray(m_data->lineVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->lineVBO);
  glBufferData(GL_ARRAY_BUFFER, sizeof(lineVertices), lineVertices,
               GL_DYNAMIC_DRAW);

  glm::mat4 model = glm::mat4(1.0f);
  m_data->basicShader->SetMat4("uModel", model);

  glDrawArrays(GL_LINES, 0, 2);
  glBindVertexArray(0);
}

void Renderer::DrawTriangle(const glm::vec3 &p1, const glm::vec3 &p2,
                            const glm::vec3 &p3, const glm::vec4 &color) {
  if (!m_data->isFrameActive || !m_data->basicShader) {
    return;
  }

  float triangleVertices[] = {
      p1.x, p1.y, p1.z, color.r, color.g, color.b, color.a, 0.0f, 0.0f,
      p2.x, p2.y, p2.z, color.r, color.g, color.b, color.a, 0.0f, 0.0f,
      p3.x, p3.y, p3.z, color.r, color.g, color.b, color.a, 0.0f, 0.0f};

  glBindVertexArray(m_data->lineVAO); // Reuse line VAO for dynamic geometry
  glBindBuffer(GL_ARRAY_BUFFER, m_data->lineVBO);
  glBufferData(GL_ARRAY_BUFFER, sizeof(triangleVertices), triangleVertices,
               GL_DYNAMIC_DRAW);

  glm::mat4 model = glm::mat4(1.0f);
  m_data->basicShader->SetMat4("uModel", model);

  glDrawArrays(GL_TRIANGLES, 0, 3);
  glBindVertexArray(0);
}

void Renderer::SetLineWidth(float width) { glLineWidth(width); }

void Renderer::EnableWireframe(bool enable) {
  if (enable) {
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
  } else {
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
  }
}