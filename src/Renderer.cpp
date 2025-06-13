#include "Renderer.h"
#include <iostream>

static const char *basicVertexShader = R"(
    #version 410 core
    layout (location = 0) in vec3 aPosition;
    layout (location = 1) in vec4 aColor; // Now ALWAYS accept a color attribute

    out vec4 v_Color; // Always pass color to fragment shader

    uniform mat4 uProjection;
    uniform mat4 uView;
    uniform mat4 uModel;

    void main() {
        gl_Position = uProjection * uView * uModel * vec4(aPosition, 1.0);
        v_Color = aColor; // Pass the vertex color through
    }
)";

static const char *basicFragmentShader = R"(
    #version 410 core
    in vec4 v_Color; // The color from the vertex
    out vec4 color;
    
    uniform vec4 uObjectColor; // A uniform for overriding vertex color
    uniform bool uUseUniformColor; // A flag to control which color to use

    void main() {
        if (uUseUniformColor) {
            // Used for objects like the active piece that have one solid color
            color = uObjectColor;
        } else {
            // Used for objects like the batched grid with per-vertex colors
            color = v_Color;
        }
    }
)";

static const char *uiShapeVertexShader = R"(
    #version 410 core
    layout (location = 0) in vec3 aPosition;

    out vec2 v_localPos; // The vertex position in local space [-0.5, 0.5]
    out vec2 v_uv;       // The UV coordinates [0, 1]

    uniform mat4 uProjection;
    uniform mat4 uModel;

    void main() {
        gl_Position = uProjection * uModel * vec4(aPosition, 1.0);
        v_localPos = aPosition.xy;
        v_uv = aPosition.xy + 0.5;
    }
)";

static const char *uiShapeFragmentShader = R"(
    #version 410 core
    in vec2 v_localPos;
    in vec2 v_uv;
    out vec4 FragColor;

    uniform vec4 u_color;
    uniform vec2 u_size;          // The size of the panel in pixels
    uniform float u_cornerRadius; // The radius of the corners in pixels
    uniform float u_borderWidth;  // The width of the border in pixels
    uniform vec4 u_borderColor;  // The color of the border

    // Signed distance function for a rounded rectangle
    // Returns negative for inside, positive for outside
    float sdRoundedBox(vec2 p, vec2 b, float r) {
        vec2 q = abs(p) - b + r;
        return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
    }

    void main() {
        // Convert from [-0.5, 0.5] local space to pixel-like space for distance calc
        vec2 p = v_localPos * u_size;
        vec2 halfSize = u_size * 0.5;

        // Calculate signed distance
        float distance = sdRoundedBox(p, halfSize, u_cornerRadius);

        // Antialiasing feathering (smoothness)
        float smoothness = 2.0; 
        float alpha = 1.0 - smoothstep(-smoothness, smoothness, distance);

        // Border logic
        // Distance to the outer edge of the border
        float borderDistance = distance + u_borderWidth;
        float borderAlpha = 1.0 - smoothstep(-smoothness, smoothness, borderDistance);

        // Mix background and border colors
        vec4 finalColor = mix(u_borderColor, u_color, borderAlpha);
        
        FragColor = vec4(finalColor.rgb, finalColor.a * alpha);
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
    if (!CreateShaders()) {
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

bool Renderer::CreateShaders() {
  m_data->basicShader = std::make_unique<Shader>();
  if (!m_data->basicShader->LoadFromSource(basicVertexShader,
                                           basicFragmentShader)) {
    std::cerr << "Failed to create Basic shader\n";
    return false;
  }

  m_data->uiShapeShader = std::make_unique<Shader>();
  if (!m_data->uiShapeShader->LoadFromSource(uiShapeVertexShader,
                                             uiShapeFragmentShader)) {
    std::cerr << "Failed to create UI Shape shader\n";
    return false;
  }

  return true;
}

void Renderer::CreateQuadMesh() {
  float quadVertices[] = {
      // positions        // colors
      -0.5f, -0.5f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, // bottom-left
      0.5f,  -0.5f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, // bottom-right
      0.5f,  0.5f,  0.0f, 1.0f, 1.0f, 1.0f, 1.0f, // top-right
      -0.5f, 0.5f,  0.0f, 1.0f, 1.0f, 1.0f, 1.0f  // top-left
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

  const int stride = 7 * sizeof(float);

  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void *)0);
  glEnableVertexAttribArray(0);

  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride,
                        (void *)(3 * sizeof(float)));
  glEnableVertexAttribArray(1);

  glBindVertexArray(0);
}

void Renderer::CreateLineMesh() {
  glGenVertexArrays(1, &m_data->lineVAO);
  glGenBuffers(1, &m_data->lineVBO);

  glBindVertexArray(m_data->lineVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->lineVBO);

  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void *)0);
  glEnableVertexAttribArray(0);

  glBindVertexArray(0);
}

void Renderer::CreateBatchMesh() {
  glGenVertexArrays(1, &m_data->batchVAO);
  glGenBuffers(1, &m_data->batchVBO);

  glBindVertexArray(m_data->batchVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->batchVBO);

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
                        const glm::vec4 &color, bool useUniformColor) {
  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model, position);
  model = glm::scale(model, glm::vec3(size.x, size.y, 1.0f));
  DrawQuad(model, color, useUniformColor);
}

void Renderer::DrawQuad(const glm::mat4 &transform, const glm::vec4 &color,
                        bool useUniformColor) {
  m_data->basicShader->Use();
  m_data->basicShader->SetMat4("uProjection", m_data->projectionMatrix);
  m_data->basicShader->SetMat4("uView", m_data->viewMatrix);

  if (!m_data->isFrameActive || !m_data->basicShader) {
    return;
  }

  m_data->basicShader->SetMat4("uModel", transform);
  m_data->basicShader->SetVec4("uObjectColor", color);
  m_data->basicShader->SetBool("uUseUniformColor", useUniformColor);

  glBindVertexArray(m_data->quadVAO);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);
}

void Renderer::DrawQuad(const glm::vec2 &position, const glm::vec2 &size,
                        const glm::vec4 &color, const glm::mat4 &projection) {
  if (!m_data->basicShader) {
    return;
  }

  m_data->basicShader->Use();
  m_data->basicShader->SetMat4("uProjection", projection);

  glm::vec3 centerPos = glm::vec3(position.x + (size.x * 0.5f),
                                  position.y + (size.y * 0.5f), 0.0f);

  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model, centerPos);
  model = glm::scale(model, glm::vec3(size.x, size.y, 1.0f));

  m_data->basicShader->SetMat4("uModel", model);
  m_data->basicShader->SetVec4("uObjectColor", color);

  glBindVertexArray(m_data->quadVAO);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);
}

void Renderer::DrawRoundedPanel(const glm::vec2 &position,
                                const glm::vec2 &size, const glm::vec4 &color,
                                float cornerRadius, float borderWidth,
                                const glm::vec4 &borderColor,
                                const glm::mat4 &projection) {
  if (!m_data->uiShapeShader) {
    return;
  }

  m_data->uiShapeShader->Use();

  m_data->uiShapeShader->SetMat4("uProjection", projection);

  m_data->uiShapeShader->SetVec4("u_color", color);
  m_data->uiShapeShader->SetVec2("u_size", size);
  m_data->uiShapeShader->SetFloat("u_cornerRadius", cornerRadius);
  m_data->uiShapeShader->SetFloat("u_borderWidth", borderWidth);
  m_data->uiShapeShader->SetVec4("u_borderColor", borderColor);

  glm::vec3 centerPos = glm::vec3(position.x + (size.x * 0.5f),
                                  position.y + (size.y * 0.5f), 0.0f);
  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model, centerPos);
  model = glm::scale(model, glm::vec3(size.x, size.y, 1.0f));
  m_data->uiShapeShader->SetMat4("uModel", model);

  glBindVertexArray(m_data->quadVAO);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);
}

void Renderer::DrawLine(const glm::vec3 &start, const glm::vec3 &end,
                        const glm::vec4 &color) {
  if (!m_data->isFrameActive || !m_data->basicShader) {
    return;
  }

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