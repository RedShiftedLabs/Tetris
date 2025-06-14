#include "Renderer.h"
#include <iostream>
#include <map>
#include <vector>

static const char *basicVertexShader = R"(
    #version 410 core
    layout (location = 0) in vec3 aPosition;
    layout (location = 1) in vec4 aColor;
    layout (location = 2) in vec2 aTexCoord;
    out vec4 v_Color;
    out vec2 v_TexCoord;
    uniform mat4 uProjection;
    uniform mat4 uView;
    uniform mat4 uModel;
    void main() {
        gl_Position = uProjection * uView * uModel * vec4(aPosition, 1.0);
        v_Color = aColor;
        v_TexCoord = aTexCoord;
    }
)";

static const char *basicFragmentShader = R"(
    #version 410 core
    in vec4 v_Color;
    in vec2 v_TexCoord;
    out vec4 color;
    uniform sampler2D uTexture;
    uniform vec4 uObjectColor;
    uniform bool uUseTexture;
    uniform bool uUseUniformColor;
    void main() {
        if (uUseTexture) {
            color = texture(uTexture, v_TexCoord) * uObjectColor;
        } else if (uUseUniformColor) {
            color = uObjectColor;
        } else {
            color = v_Color;
        }
    }
)";

static const char *uiShapeVertexShader = R"(
    #version 410 core
    layout (location = 0) in vec3 aPosition;
    out vec2 v_localPos;
    out vec2 v_uv;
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
    uniform vec2 u_size;
    uniform float u_cornerRadius;
    uniform float u_borderWidth;
    uniform vec4 u_borderColor;
    
    float sdRoundedBox(vec2 p, vec2 b, float r) {
        vec2 q = abs(p) - b + r;
        return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
    }
    
    void main() {
        vec2 p = v_localPos * u_size;
        vec2 halfSize = u_size * 0.5;
        float distance = sdRoundedBox(p, halfSize, u_cornerRadius);
        float smoothness = 2.0;
        float alpha = 1.0 - smoothstep(-smoothness, smoothness, distance);
        float borderDistance = distance + u_borderWidth;
        float borderAlpha = 1.0 - smoothstep(-smoothness, smoothness, borderDistance);
        vec4 finalColor = mix(u_borderColor, u_color, borderAlpha);
        FragColor = vec4(finalColor.rgb, finalColor.a * alpha);
    }
)";

// --- Struct Implementations ---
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
};

// --- Renderer Private Data Struct (PIMPL) ---
struct Renderer::StaticGrid {
  GLuint VAO = 0, VBO = 0;
  uint32_t vertexCount = 0;
};

struct Renderer::RenderData {
  GLuint quadVAO = 0, quadVBO = 0, quadEBO = 0;
  GLuint batchVAO = 0, batchVBO = 0;
  GLuint renderFBO = 0, renderTexture = 0, renderDepthBuffer = 0;
  std::unique_ptr<Shader> basicShader;
  std::unique_ptr<Shader> uiShapeShader;
  glm::mat4 projectionMatrix;
  glm::mat4 viewMatrix;
  bool isFrameActive = false;
  std::vector<QuadVertex> quadBatchVertices;
  bool quadBatchActive = false;
  std::map<uint32_t, StaticGrid> staticGrids;
  uint32_t nextGridId = 1;
  std::map<glm::vec4, GLuint, Vec4Compare> blockTextureCache;
};

// --- Core Lifecycle ---
Renderer::Renderer() : m_data(std::make_unique<RenderData>()) {}

Renderer::~Renderer() { Shutdown(); }

bool Renderer::Initialize() {
  try {
    if (!CreateShaders()) {
      std::cerr << "Failed to create shaders" << std::endl;
      return false;
    }

    CreateQuadMesh();
    CreateBatchMesh();

    // Create framebuffer for texture generation
    glGenFramebuffers(1, &m_data->renderFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, m_data->renderFBO);

    // Create temporary texture and depth buffer for FBO
    glGenTextures(1, &m_data->renderTexture);
    glGenRenderbuffers(1, &m_data->renderDepthBuffer);

    glBindFramebuffer(GL_FRAMEBUFFER, 0); // Unbind for now

    std::cout << "Renderer initialized successfully" << std::endl;
    return true;
  } catch (const std::exception &e) {
    std::cerr << "Renderer initialization failed: " << e.what() << std::endl;
    return false;
  }
}

void Renderer::Shutdown() {
  if (!m_data) {
    return;
  }

  // Clean up static grids
  for (const auto &[id, grid] : m_data->staticGrids) {
    if (grid.VAO != 0) {
      glDeleteVertexArrays(1, &grid.VAO);
    }
    if (grid.VBO != 0) {
      glDeleteBuffers(1, &grid.VBO);
    }
  }
  m_data->staticGrids.clear();

  // Clean up block texture cache
  ClearBlockTextureCache();

  // Clean up main geometry
  if (m_data->quadVAO != 0) {
    glDeleteVertexArrays(1, &m_data->quadVAO);
  }
  if (m_data->quadVBO != 0) {
    glDeleteBuffers(1, &m_data->quadVBO);
  }
  if (m_data->quadEBO != 0) {
    glDeleteBuffers(1, &m_data->quadEBO);
  }
  if (m_data->batchVAO != 0) {
    glDeleteVertexArrays(1, &m_data->batchVAO);
  }
  if (m_data->batchVBO != 0) {
    glDeleteBuffers(1, &m_data->batchVBO);
  }

  // Clean up framebuffer
  if (m_data->renderFBO != 0) {
    glDeleteFramebuffers(1, &m_data->renderFBO);
  }
  if (m_data->renderTexture != 0) {
    glDeleteTextures(1, &m_data->renderTexture);
  }
  if (m_data->renderDepthBuffer != 0) {
    glDeleteRenderbuffers(1, &m_data->renderDepthBuffer);
  }

  // Reset all IDs
  m_data->quadVAO = m_data->quadVBO = m_data->quadEBO = 0;
  m_data->batchVAO = m_data->batchVBO = 0;
  m_data->renderFBO = m_data->renderTexture = m_data->renderDepthBuffer = 0;
}

void Renderer::BeginFrame(const glm::mat4 &projection, const glm::mat4 &view) {
  m_data->projectionMatrix = projection;
  m_data->viewMatrix = view;
  m_data->isFrameActive = true;
}

void Renderer::EndFrame() {
  // End any active batches
  if (m_data->quadBatchActive) {
    EndBatchQuads();
  }
  m_data->isFrameActive = false;
}

void Renderer::SetLineWidth(float width) { glLineWidth(width); }

// --- Primitive Drawing ---
void Renderer::DrawQuad(const glm::mat4 &transform, const glm::vec4 &color) {
  if (!m_data->isFrameActive || !m_data->basicShader) {
    return;
  }

  m_data->basicShader->Use();
  m_data->basicShader->SetMat4("uProjection", m_data->projectionMatrix);
  m_data->basicShader->SetMat4("uView", m_data->viewMatrix);
  m_data->basicShader->SetMat4("uModel", transform);
  m_data->basicShader->SetBool("uUseTexture", false);
  m_data->basicShader->SetBool("uUseUniformColor", true);
  m_data->basicShader->SetVec4("uObjectColor", color);

  glBindVertexArray(m_data->quadVAO);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);
}

void Renderer::DrawQuad(const glm::vec3 &position, const glm::vec2 &size,
                        const glm::vec4 &color) {
  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model,
                         glm::vec3(position.x + (size.x * 0.5f),
                                   position.y + (size.y * 0.5f), position.z));
  model = glm::scale(model, glm::vec3(size.x, size.y, 1.0f));
  DrawQuad(model, color);
}

void Renderer::DrawTexturedQuad(const glm::mat4 &transform,
                                const glm::vec4 &tint, GLuint textureID) {
  if (!m_data->isFrameActive || !m_data->basicShader) {
    return;
  }

  m_data->basicShader->Use();
  m_data->basicShader->SetMat4("uProjection", m_data->projectionMatrix);
  m_data->basicShader->SetMat4("uView", m_data->viewMatrix);
  m_data->basicShader->SetMat4("uModel", transform);
  m_data->basicShader->SetBool("uUseTexture", true);
  m_data->basicShader->SetBool("uUseUniformColor", false);
  m_data->basicShader->SetInt("uTexture", 0);
  m_data->basicShader->SetVec4("uObjectColor", tint);

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, textureID);

  glBindVertexArray(m_data->quadVAO);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);

  // Unbind texture to prevent issues
  glBindTexture(GL_TEXTURE_2D, 0);
}

// --- Specialized UI & Game Objects ---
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

  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model, {position.x + (size.x * 0.5f),
                                 position.y + (size.y * 0.5f), 0.0f});
  model = glm::scale(model, {size.x, size.y, 1.0f});
  m_data->uiShapeShader->SetMat4("uModel", model);

  glBindVertexArray(m_data->quadVAO);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);
}

void Renderer::DrawStaticGrid(uint32_t gridId, const glm::vec4 &color) {
  if (!m_data->isFrameActive || !m_data->basicShader) {
    return;
  }

  auto it = m_data->staticGrids.find(gridId);
  if (it == m_data->staticGrids.end() || it->second.VAO == 0) {
    return;
  }

  m_data->basicShader->Use();
  m_data->basicShader->SetMat4("uProjection", m_data->projectionMatrix);
  m_data->basicShader->SetMat4("uView", m_data->viewMatrix);
  m_data->basicShader->SetMat4("uModel", glm::mat4(1.0f));
  m_data->basicShader->SetBool("uUseTexture", false);
  m_data->basicShader->SetBool("uUseUniformColor", true);
  m_data->basicShader->SetVec4("uObjectColor", color);

  glBindVertexArray(it->second.VAO);
  glDrawArrays(GL_LINES, 0, it->second.vertexCount);
  glBindVertexArray(0);
}

uint32_t Renderer::CreateStaticGrid(int width, int height, float cellSize,
                                    const glm::vec2 &offset) {
  std::vector<glm::vec3> vertices;

  // Horizontal lines
  for (int i = 0; i <= height; ++i) {
    vertices.emplace_back(offset.x, offset.y + (i * cellSize), 0.0f);
    vertices.emplace_back(offset.x + (width * cellSize),
                          offset.y + (i * cellSize), 0.0f);
  }

  // Vertical lines
  for (int i = 0; i <= width; ++i) {
    vertices.emplace_back(offset.x + (i * cellSize), offset.y, 0.0f);
    vertices.emplace_back(offset.x + (i * cellSize),
                          offset.y + (height * cellSize), 0.0f);
  }

  uint32_t gridId = m_data->nextGridId++;
  StaticGrid grid;
  grid.vertexCount = static_cast<uint32_t>(vertices.size());

  glGenVertexArrays(1, &grid.VAO);
  glGenBuffers(1, &grid.VBO);

  glBindVertexArray(grid.VAO);
  glBindBuffer(GL_ARRAY_BUFFER, grid.VBO);
  glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(glm::vec3),
               vertices.data(), GL_STATIC_DRAW);

  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
  glEnableVertexAttribArray(0);

  glBindVertexArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);

  m_data->staticGrids[gridId] = grid;
  return gridId;
}

void Renderer::DestroyStaticGrid(uint32_t gridId) {
  auto it = m_data->staticGrids.find(gridId);
  if (it != m_data->staticGrids.end()) {
    if (it->second.VAO != 0) {
      glDeleteVertexArrays(1, &it->second.VAO);
    }
    if (it->second.VBO != 0) {
      glDeleteBuffers(1, &it->second.VBO);
    }
    m_data->staticGrids.erase(it);
  }
}

// --- Texture Management ---
void Renderer::_drawBlockToFBO(const glm::vec4 &color) {
  const int TEXTURE_SIZE = 64;
  glm::mat4 ortho =
      glm::ortho(0.0f, (float)TEXTURE_SIZE, 0.0f, (float)TEXTURE_SIZE);

  // Save current state
  glm::mat4 mainProj = m_data->projectionMatrix;
  glm::mat4 mainView = m_data->viewMatrix;
  bool wasFrameActive = m_data->isFrameActive;

  // Set temporary state for FBO rendering
  m_data->projectionMatrix = ortho;
  m_data->viewMatrix = glm::mat4(1.0f);
  m_data->isFrameActive = true;

  // Draw main block
  float mainSize = TEXTURE_SIZE;
  glm::vec3 center = {TEXTURE_SIZE / 2.0f, TEXTURE_SIZE / 2.0f, 0.0f};
  DrawQuad(glm::translate(glm::mat4(1.0f), center) *
               glm::scale(glm::mat4(1.0f), {mainSize, mainSize, 1.0f}),
           color);

  // Draw highlight squares
  float highlightSize = mainSize / 7.0f;
  glm::vec4 highlightColor(1.0f, 1.0f, 1.0f, std::min(color.a * 2.0f, 1.0f));

  // Multiple highlight squares for a nice effect
  DrawQuad(
      glm::translate(glm::mat4(1.0f), {center.x - (highlightSize * 3),
                                       center.y - (highlightSize * 3), 0.0f}) *
          glm::scale(glm::mat4(1.0f), {highlightSize, highlightSize, 1.0f}),
      highlightColor);
  DrawQuad(
      glm::translate(glm::mat4(1.0f), {center.x - (highlightSize * 2),
                                       center.y - (highlightSize * 2), 0.0f}) *
          glm::scale(glm::mat4(1.0f), {highlightSize, highlightSize, 1.0f}),
      highlightColor);
  DrawQuad(
      glm::translate(glm::mat4(1.0f), {center.x - (highlightSize * 2),
                                       center.y - (highlightSize * 1), 0.0f}) *
          glm::scale(glm::mat4(1.0f), {highlightSize, highlightSize, 1.0f}),
      highlightColor);
  DrawQuad(
      glm::translate(glm::mat4(1.0f), {center.x - (highlightSize * 1),
                                       center.y - (highlightSize * 2), 0.0f}) *
          glm::scale(glm::mat4(1.0f), {highlightSize, highlightSize, 1.0f}),
      highlightColor);

  // Restore previous state
  m_data->projectionMatrix = mainProj;
  m_data->viewMatrix = mainView;
  m_data->isFrameActive = wasFrameActive;
}

GLuint Renderer::GetOrCreateBlockTexture(const glm::vec4 &color) {
  // Check cache first
  auto it = m_data->blockTextureCache.find(color);
  if (it != m_data->blockTextureCache.end()) {
    return it->second;
  }

  // Save current OpenGL state
  GLint last_viewport[4];
  glGetIntegerv(GL_VIEWPORT, last_viewport);
  GLuint last_fbo;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, (GLint *)&last_fbo);

  const int TEXTURE_SIZE = 64;
  GLuint textureID;

  // Create new texture
  glGenTextures(1, &textureID);
  glBindTexture(GL_TEXTURE_2D, textureID);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, TEXTURE_SIZE, TEXTURE_SIZE, 0,
               GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

  // Setup framebuffer for rendering to texture
  glBindFramebuffer(GL_FRAMEBUFFER, m_data->renderFBO);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                         textureID, 0);

  // Check framebuffer completeness
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
    std::cerr << "Framebuffer not complete for block texture generation!"
              << std::endl;
    glBindFramebuffer(GL_FRAMEBUFFER, last_fbo);
    glDeleteTextures(1, &textureID);
    return 0;
  }

  // Set viewport and clear
  glViewport(0, 0, TEXTURE_SIZE, TEXTURE_SIZE);
  glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
  glClear(GL_COLOR_BUFFER_BIT);

  // Draw the block design to the framebuffer
  _drawBlockToFBO(color);

  // Restore OpenGL state
  glBindFramebuffer(GL_FRAMEBUFFER, last_fbo);
  glViewport(last_viewport[0], last_viewport[1], last_viewport[2],
             last_viewport[3]);
  glBindTexture(GL_TEXTURE_2D, 0);

  // Cache the texture
  m_data->blockTextureCache[color] = textureID;
  return textureID;
}

void Renderer::ClearBlockTextureCache() {
  for (const auto &[color, textureId] : m_data->blockTextureCache) {
    if (textureId != 0) {
      glDeleteTextures(1, &textureId);
    }
  }
  m_data->blockTextureCache.clear();
}

// --- Setup Helpers ---
void Renderer::CreateQuadMesh() {
  float quadVertices[] = {
      // positions          // colors                 // texture coords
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

  const int stride = 9 * sizeof(float);
  // Position attribute
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void *)0);
  glEnableVertexAttribArray(0);
  // Color attribute
  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride,
                        (void *)(3 * sizeof(float)));
  glEnableVertexAttribArray(1);
  // Texture coordinate attribute
  glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride,
                        (void *)(7 * sizeof(float)));
  glEnableVertexAttribArray(2);

  glBindVertexArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

void Renderer::CreateBatchMesh() {
  glGenVertexArrays(1, &m_data->batchVAO);
  glGenBuffers(1, &m_data->batchVBO);

  glBindVertexArray(m_data->batchVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->batchVBO);
  // Buffer will be populated dynamically during batch rendering
  glBindVertexArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
}

bool Renderer::CreateShaders() {
  // Create basic shader
  m_data->basicShader = std::make_unique<Shader>();
  if (!m_data->basicShader->LoadFromSource(basicVertexShader,
                                           basicFragmentShader)) {
    std::cerr << "Failed to create Basic shader" << std::endl;
    return false;
  }

  // Create UI shape shader
  m_data->uiShapeShader = std::make_unique<Shader>();
  if (!m_data->uiShapeShader->LoadFromSource(uiShapeVertexShader,
                                             uiShapeFragmentShader)) {
    std::cerr << "Failed to create UI Shape shader" << std::endl;
    return false;
  }

  return true;
}

// --- Batching Implementation ---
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

  // Transform quad corners
  const glm::vec3 p0 = transform * glm::vec4(-0.5f, -0.5f, 0.0f, 1.0f);
  const glm::vec3 p1 = transform * glm::vec4(0.5f, -0.5f, 0.0f, 1.0f);
  const glm::vec3 p2 = transform * glm::vec4(0.5f, 0.5f, 0.0f, 1.0f);
  const glm::vec3 p3 = transform * glm::vec4(-0.5f, 0.5f, 0.0f, 1.0f);

  // Add two triangles (6 vertices total)
  m_data->quadBatchVertices.push_back({p0, color});
  m_data->quadBatchVertices.push_back({p1, color});
  m_data->quadBatchVertices.push_back({p2, color});

  m_data->quadBatchVertices.push_back({p0, color});
  m_data->quadBatchVertices.push_back({p2, color});
  m_data->quadBatchVertices.push_back({p3, color});
}

void Renderer::EndBatchQuads() {
  if (!m_data->quadBatchActive || m_data->quadBatchVertices.empty()) {
    m_data->quadBatchActive = false;
    return;
  }

  if (!m_data->basicShader) {
    m_data->quadBatchActive = false;
    return;
  }

  // Setup shader
  m_data->basicShader->Use();
  m_data->basicShader->SetMat4("uProjection", m_data->projectionMatrix);
  m_data->basicShader->SetMat4("uView", m_data->viewMatrix);
  m_data->basicShader->SetMat4("uModel", glm::mat4(1.0f));
  m_data->basicShader->SetBool("uUseTexture", false);
  m_data->basicShader->SetBool("uUseUniformColor", false);

  // Bind VAO and upload vertex data
  glBindVertexArray(m_data->batchVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->batchVBO);
  glBufferData(GL_ARRAY_BUFFER,
               m_data->quadBatchVertices.size() * sizeof(QuadVertex),
               m_data->quadBatchVertices.data(), GL_DYNAMIC_DRAW);

  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(QuadVertex),
                        (void *)offsetof(QuadVertex, Position));
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(QuadVertex),
                        (void *)offsetof(QuadVertex, Color));
  glEnableVertexAttribArray(1);

  glDrawArrays(GL_TRIANGLES, 0, (GLsizei)m_data->quadBatchVertices.size());

  glDisableVertexAttribArray(1);
  glDisableVertexAttribArray(0);
  glBindVertexArray(0);

  m_data->quadBatchVertices.clear();
  m_data->quadBatchActive = false;
}