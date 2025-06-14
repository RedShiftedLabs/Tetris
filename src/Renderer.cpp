#include "Renderer.h"
#include "TetrisCell.h"
#include <iostream>

static const char *basicVertexShader = R"(
    #version 410 core
    layout (location = 0) in vec3 aPosition;
    layout (location = 1) in vec4 aColor;
    layout (location = 2) in vec2 aTexCoord;

    out vec2 v_TexCoord;
    out vec4 v_Color; // For simple quads

    uniform mat4 uProjection;
    uniform mat4 uView;
    uniform mat4 uModel;

    void main() {
        gl_Position = uProjection * uView * uModel * vec4(aPosition, 1.0);
        v_TexCoord = aTexCoord;
        v_Color = aColor;
    }
)";

// Correct fragment shader. It draws a texture (tinted by uObjectColor)
// OR it draws a simple, untextured quad (using uObjectColor directly).
static const char *basicFragmentShader = R"(
    #version 410 core
    in vec2 v_TexCoord;
    in vec4 v_Color;
    out vec4 color;

    uniform sampler2D uTexture;
    uniform bool uUseTexture;
    uniform vec4 uObjectColor;

    void main() {
        if (uUseTexture) {
            color = texture(uTexture, v_TexCoord) * uObjectColor;
        } else {
            color = uObjectColor;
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

    glGenFramebuffers(1, &m_data->renderFBO);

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
    for (const auto &pair : m_data->blockTextureCache) {
      glDeleteTextures(1, &pair.second);
    }
    m_data->blockTextureCache.clear();
    if (m_data->renderFBO != 0) {
      glDeleteFramebuffers(1, &m_data->renderFBO);
    }
  }
}

void drawSimpleQuadInternal(Renderer *renderer, const glm::mat4 &projection,
                            const glm::vec3 &position, const glm::vec2 &size,
                            const glm::vec4 &color) {
  Shader *shader = renderer->GetBasicShader();
  shader->Use();

  // Set uniforms for a simple, untextured draw call.
  shader->SetBool("uUseTexture", false);
  shader->SetMat4("uProjection", projection);
  shader->SetMat4("uView", glm::mat4(1.0f));
  shader->SetVec4("uObjectColor", color);

  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model, position);
  model = glm::scale(model, glm::vec3(size.x, size.y, 1.0f));
  shader->SetMat4("uModel", model);

  // We can't use the public DrawQuad, so we do the GL calls directly.
  // Assuming a quadVAO is bound outside this function.
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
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
      // positions         // colors                  // texture coords
      -0.5f, -0.5f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, // bottom-left
      0.5f,  -0.5f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, // bottom-right
      0.5f,  0.5f,  0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, // top-right
      -0.5f, 0.5f,  0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f  // top-left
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

  const int stride = 9 * sizeof(float);

  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void *)0);
  glEnableVertexAttribArray(0);

  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride,
                        (void *)(3 * sizeof(float)));
  glEnableVertexAttribArray(1);

  glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride,
                        (void *)(7 * sizeof(float)));
  glEnableVertexAttribArray(2);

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
                        const glm::vec4 &color, bool useUniformColor,
                        bool useProceduralBlock) {
  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model, position);
  model = glm::scale(model, glm::vec3(size.x, size.y, 1.0f));
  // Call the main implementation with its (now ignored) extra parameters
  DrawQuad(model, color, useUniformColor, useProceduralBlock);
}

// Overload for UI with a separate projection matrix (also used by UI)
void Renderer::DrawQuad(const glm::vec2 &position, const glm::vec2 &size,
                        const glm::vec4 &color, const glm::mat4 &projection) {
  if (!m_data->basicShader) {
    return;
  }

  m_data->basicShader->Use();
  m_data->basicShader->SetBool("uUseTexture",
                               false); // Important for simple quads
  m_data->basicShader->SetMat4("uProjection", projection);
  // Restore the main view matrix in case it was changed
  m_data->basicShader->SetMat4("uView", m_data->viewMatrix);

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

void Renderer::DrawQuad(const glm::mat4 &transform, const glm::vec4 &color,
                        bool /*useUniformColor*/, bool /*useProceduralBlock*/) {
  if (!m_data->isFrameActive || !m_data->basicShader) {
    return;
  }
  m_data->basicShader->Use();

  // Set uniforms for a simple, UNTEXTURED draw
  m_data->basicShader->SetBool("uUseTexture", false);
  m_data->basicShader->SetMat4("uModel", transform);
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

void Renderer::BeginBatchQuads() {
  if (m_data->quadBatchActive) {
    EndBatchQuads();
  }
  m_data->quadBatchVertices.clear();
  m_data->quadBatchActive = true;
}

void Renderer::AddQuadToBatch(const glm::mat4 &transform,
                              const glm::vec4 &color) {
  if (!m_data->quadBatchActive) {
    return;
  }

  constexpr glm::vec3 quadPositions[4] = {{-0.5f, -0.5f, 0.0f},
                                          {0.5f, -0.5f, 0.0f},
                                          {0.5f, 0.5f, 0.0f},
                                          {-0.5f, 0.5f, 0.0f}};

  m_data->quadBatchVertices.push_back(
      {transform * glm::vec4(quadPositions[0], 1.0f), color});
  m_data->quadBatchVertices.push_back(
      {transform * glm::vec4(quadPositions[3], 1.0f), color});
  m_data->quadBatchVertices.push_back(
      {transform * glm::vec4(quadPositions[1], 1.0f), color});

  m_data->quadBatchVertices.push_back(
      {transform * glm::vec4(quadPositions[1], 1.0f), color});
  m_data->quadBatchVertices.push_back(
      {transform * glm::vec4(quadPositions[3], 1.0f), color});
  m_data->quadBatchVertices.push_back(
      {transform * glm::vec4(quadPositions[2], 1.0f), color});
}

void Renderer::EndBatchQuads() {
  if (!m_data->quadBatchActive || m_data->quadBatchVertices.empty()) {
    return;
  }

  m_data->basicShader->Use();
  m_data->basicShader->SetMat4("uProjection", m_data->projectionMatrix);
  m_data->basicShader->SetMat4("uView", m_data->viewMatrix);
  m_data->basicShader->SetMat4("uModel", glm::mat4(1.0f));
  m_data->basicShader->SetBool("uUseUniformColor", false);

  glBindVertexArray(m_data->batchVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->batchVBO);
  glBufferData(GL_ARRAY_BUFFER,
               m_data->quadBatchVertices.size() * sizeof(QuadVertex),
               m_data->quadBatchVertices.data(), GL_DYNAMIC_DRAW);

  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(QuadVertex),
                        (void *)offsetof(QuadVertex, Position));
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(QuadVertex),
                        (void *)offsetof(QuadVertex, Color));

  glDrawArrays(GL_TRIANGLES, 0, (GLsizei)m_data->quadBatchVertices.size());

  m_data->quadBatchVertices.clear();
  m_data->quadBatchActive = false;
}
GLuint Renderer::GetOrCreateBlockTexture(const glm::vec4 &color) {
  auto it = m_data->blockTextureCache.find(color);
  if (it != m_data->blockTextureCache.end()) {
    return it->second;
  }

  // Remember current state to restore it later
  GLint last_viewport[4];
  glGetIntegerv(GL_VIEWPORT, last_viewport);
  GLuint last_fbo;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, (GLint *)&last_fbo);

  const int TEXTURE_SIZE = 64;
  GLuint textureID;
  glGenTextures(1, &textureID);
  glBindTexture(GL_TEXTURE_2D, textureID);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, TEXTURE_SIZE, TEXTURE_SIZE, 0,
               GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

  glBindFramebuffer(GL_FRAMEBUFFER, m_data->renderFBO);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                         textureID, 0);

  glViewport(0, 0, TEXTURE_SIZE, TEXTURE_SIZE);
  glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
  glClear(GL_COLOR_BUFFER_BIT);

  // Temporary projection for our off-screen texture.
  glm::mat4 ortho =
      glm::ortho(0.0f, (float)TEXTURE_SIZE, 0.0f, (float)TEXTURE_SIZE);

  float pixelX = TEXTURE_SIZE / 2.0f;
  float pixelY = TEXTURE_SIZE / 2.0f;
  float cellSize = TEXTURE_SIZE;

  glBindVertexArray(m_data->quadVAO);
  // --- YOUR DRAWING LOGIC, USING THE INTERNAL HELPER ---
  float mainSize = cellSize * 0.9f;
  drawSimpleQuadInternal(this, ortho, glm::vec3(pixelX, pixelY, 0.0f),
                         glm::vec2(mainSize, mainSize), color);

  float highlightSize = mainSize / 7.0f;
  float alpha = color.a * 2.0f;
  drawSimpleQuadInternal(this, ortho,
                         glm::vec3(pixelX - (highlightSize * 3),
                                   pixelY - (highlightSize * 3), 0.0f),
                         glm::vec2(highlightSize, highlightSize),
                         glm::vec4(1.0f, 1.0f, 1.0f, alpha));
  drawSimpleQuadInternal(this, ortho,
                         glm::vec3(pixelX - (highlightSize * 2),
                                   pixelY - (highlightSize * 2), 0.0f),
                         glm::vec2(highlightSize, highlightSize),
                         glm::vec4(1.0f, 1.0f, 1.0f, alpha));
  drawSimpleQuadInternal(this, ortho,
                         glm::vec3(pixelX - (highlightSize * 2),
                                   pixelY - (highlightSize * 1), 0.0f),
                         glm::vec2(highlightSize, highlightSize),
                         glm::vec4(1.0f, 1.0f, 1.0f, alpha));
  drawSimpleQuadInternal(this, ortho,
                         glm::vec3(pixelX - (highlightSize * 1),
                                   pixelY - (highlightSize * 2), 0.0f),
                         glm::vec2(highlightSize, highlightSize),
                         glm::vec4(1.0f, 1.0f, 1.0f, alpha));
  glBindVertexArray(0);

  // Restore previous OpenGL state
  glBindFramebuffer(GL_FRAMEBUFFER, last_fbo);
  glViewport(last_viewport[0], last_viewport[1], last_viewport[2],
             last_viewport[3]);

  m_data->blockTextureCache[color] = textureID;
  return textureID;
}

// CORRECTED DrawTexturedQuad
void Renderer::DrawTexturedQuad(const glm::mat4 &transform,
                                const glm::vec4 &tint, GLuint textureID) {
  m_data->basicShader->Use();
  m_data->basicShader->SetMat4("uProjection", m_data->projectionMatrix);
  m_data->basicShader->SetMat4("uView", m_data->viewMatrix);
  m_data->basicShader->SetMat4("uModel", transform);

  // These uniforms now match the shader exactly.
  m_data->basicShader->SetVec4("uObjectColor", tint);
  m_data->basicShader->SetBool("uUseTexture", true);
  m_data->basicShader->SetInt("uTexture", 0);

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, textureID);

  glBindVertexArray(m_data->quadVAO);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);

  // Reset state for non-textured quads
  m_data->basicShader->SetBool("uUseTexture", false);
}
