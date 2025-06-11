#include "Renderer.h"
#include <iostream>

// Optimized vertex shader - only position attribute, color as uniform
static const char *basicVertexShader = R"(
#version 410 core

layout (location = 0) in vec3 aPosition;

uniform mat4 uProjection;
uniform mat4 uView;
uniform mat4 uModel;

void main() {
    gl_Position = uProjection * uView * uModel * vec4(aPosition, 1.0);
}
)";

// Optimized fragment shader - color from uniform
static const char *basicFragmentShader = R"(
#version 410 core

uniform vec4 uObjectColor;

out vec4 color;

void main() {
    color = uObjectColor;
}
)";

Renderer::Renderer() : m_data(std::make_unique<RenderData>()) {
  m_data->isFrameActive = false;
  m_data->batchActive = false;
  m_data->nextGridId = 1;
}

Renderer::~Renderer() { Shutdown(); }

bool Renderer::Initialize() {
  try {
    if (!CreateBasicShader()) {
      return false;
    }

    CreateQuadMesh();
    CreateLineMesh();
    CreateBatchMesh();

    std::cout << "Renderer initialized successfully" << std::endl;
    return true;
  } catch (const std::exception &e) {
    std::cerr << "Renderer initialization failed: " << e.what() << std::endl;
    return false;
  }
}

void Renderer::Shutdown() {
  if (m_data) {
    for (const auto &pair : m_data->staticGrids) {
      const StaticGrid &grid = pair.second;
      if (grid.VAO != 0) {
        glDeleteVertexArrays(1, &grid.VAO);
        glDeleteBuffers(1, &grid.VBO);
      }
    }
    m_data->staticGrids.clear();

    if (m_data->quadVAO != 0u) {
      glDeleteVertexArrays(1, &m_data->quadVAO);
      glDeleteBuffers(1, &m_data->quadVBO);
      glDeleteBuffers(1, &m_data->quadEBO);
    }
    if (m_data->lineVAO != 0u) {
      glDeleteVertexArrays(1, &m_data->lineVAO);
      glDeleteBuffers(1, &m_data->lineVBO);
    }
    if (m_data->batchVAO != 0u) {
      glDeleteVertexArrays(1, &m_data->batchVAO);
      glDeleteBuffers(1, &m_data->batchVBO);
    }
  }
}

bool Renderer::CreateBasicShader() {
  m_data->basicShader = std::make_unique<Shader>();
  return m_data->basicShader->LoadFromSource(basicVertexShader,
                                             basicFragmentShader);
}

void Renderer::CreateQuadMesh() {
  // Static quad vertices - only positions, unit quad from -0.5 to 0.5
  float quadVertices[] = {
      // positions
      -0.5f, -0.5f, 0.0f, // bottom-left
      0.5f,  -0.5f, 0.0f, // bottom-right
      0.5f,  0.5f,  0.0f, // top-right
      -0.5f, 0.5f,  0.0f  // top-left
  };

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

  // Position attribute only
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void *)0);
  glEnableVertexAttribArray(0);

  glBindVertexArray(0);
}

void Renderer::CreateLineMesh() {
  glGenVertexArrays(1, &m_data->lineVAO);
  glGenBuffers(1, &m_data->lineVBO);

  glBindVertexArray(m_data->lineVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->lineVBO);

  // Position attribute only for lines too
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void *)0);
  glEnableVertexAttribArray(0);

  glBindVertexArray(0);
}

void Renderer::CreateBatchMesh() {
  glGenVertexArrays(1, &m_data->batchVAO);
  glGenBuffers(1, &m_data->batchVBO);

  glBindVertexArray(m_data->batchVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->batchVBO);

  // Position attribute
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void *)0);
  glEnableVertexAttribArray(0);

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

  // Set uniforms - no vertex data recreation needed!
  m_data->basicShader->SetMat4("uModel", transform);
  m_data->basicShader->SetVec4("uObjectColor", color);

  // Draw using pre-created static geometry
  glBindVertexArray(m_data->quadVAO);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);
}

void Renderer::DrawLine(const glm::vec3 &start, const glm::vec3 &end,
                        const glm::vec4 &color) {
  if (!m_data->isFrameActive || !m_data->basicShader) {
    return;
  }

  // Lines still need dynamic data, but only positions
  float lineVertices[] = {start.x, start.y, start.z, end.x, end.y, end.z};

  glBindVertexArray(m_data->lineVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->lineVBO);
  glBufferData(GL_ARRAY_BUFFER, sizeof(lineVertices), lineVertices,
               GL_DYNAMIC_DRAW);

  glm::mat4 model = glm::mat4(1.0f);
  m_data->basicShader->SetMat4("uModel", model);
  m_data->basicShader->SetVec4("uObjectColor", color);

  glDrawArrays(GL_LINES, 0, 2);
  glBindVertexArray(0);
}

void Renderer::BeginBatchLines() {
  if (!m_data->isFrameActive) {
    return;
  }

  m_data->batchVertices.clear();
  m_data->batchActive = true;
}

void Renderer::AddBatchLine(const glm::vec3 &start, const glm::vec3 &end) {
  if (!m_data->batchActive) {
    return;
  }

  m_data->batchVertices.push_back(start);
  m_data->batchVertices.push_back(end);
}

void Renderer::EndBatchLines(const glm::vec4 &color) {
  if (!m_data->batchActive || !m_data->basicShader ||
      m_data->batchVertices.empty()) {
    m_data->batchActive = false;
    return;
  }

  glBindVertexArray(m_data->batchVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->batchVBO);
  glBufferData(GL_ARRAY_BUFFER,
               m_data->batchVertices.size() * sizeof(glm::vec3),
               m_data->batchVertices.data(), GL_DYNAMIC_DRAW);

  glm::mat4 model = glm::mat4(1.0f);
  m_data->basicShader->SetMat4("uModel", model);
  m_data->basicShader->SetVec4("uObjectColor", color);

  glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(m_data->batchVertices.size()));
  glBindVertexArray(0);

  m_data->batchActive = false;
}

uint32_t Renderer::CreateStaticGrid(int width, int height, float cellSize,
                                    const glm::vec2 &offset) {
  std::vector<glm::vec3> vertices;

  // Generate horizontal lines
  for (int i = 0; i <= height; ++i) {
    float yPos = offset.y + (static_cast<float>(i) * cellSize);
    vertices.emplace_back(offset.x, yPos, 0.0f);
    vertices.emplace_back(offset.x + (static_cast<float>(width) * cellSize),
                          yPos, 0.0f);
  }

  // Generate vertical lines
  for (int i = 0; i <= width; ++i) {
    float xPos = offset.x + (static_cast<float>(i) * cellSize);
    vertices.emplace_back(xPos, offset.y, 0.0f);
    vertices.emplace_back(
        xPos, offset.y + (static_cast<float>(height) * cellSize), 0.0f);
  }

  StaticGrid grid;
  glGenVertexArrays(1, &grid.VAO);
  glGenBuffers(1, &grid.VBO);
  grid.vertexCount = static_cast<uint32_t>(vertices.size());

  glBindVertexArray(grid.VAO);
  glBindBuffer(GL_ARRAY_BUFFER, grid.VBO);
  glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(glm::vec3),
               vertices.data(), GL_STATIC_DRAW);

  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void *)0);
  glEnableVertexAttribArray(0);

  glBindVertexArray(0);

  uint32_t gridId = m_data->nextGridId++;
  m_data->staticGrids[gridId] = grid;
  return gridId;
}

void Renderer::DrawStaticGrid(uint32_t gridId, const glm::vec4 &color) {
  if (!m_data->isFrameActive || !m_data->basicShader) {
    return;
  }

  auto it = m_data->staticGrids.find(gridId);
  if (it == m_data->staticGrids.end() || it->second.VAO == 0) {
    return;
  }

  const StaticGrid *grid = &it->second;
  glm::mat4 model = glm::mat4(1.0f);
  m_data->basicShader->SetMat4("uModel", model);
  m_data->basicShader->SetVec4("uObjectColor", color);

  glBindVertexArray(grid->VAO);
  glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(grid->vertexCount));
  glBindVertexArray(0); // Unbind VAO
}

void Renderer::DestroyStaticGrid(uint32_t gridId) {
  auto it = m_data->staticGrids.find(gridId);
  if (it != m_data->staticGrids.end()) {
    if (it->second.VAO != 0) {
      glDeleteVertexArrays(1, &it->second.VAO);
      glDeleteBuffers(1, &it->second.VBO);
    }
    m_data->staticGrids.erase(it);
  }
}

void Renderer::SetLineWidth(float width) { glLineWidth(width); }

void Renderer::EnableWireframe(bool enable) {
  if (enable) {
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
  } else {
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
  }
}