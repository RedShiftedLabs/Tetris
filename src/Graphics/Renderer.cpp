#include "Renderer.h"
#include "Paths.h"
#include <SDL3/SDL_log.h>
#include <algorithm>
#include <filesystem>
#include <map>
#include <vector>

static const char *basicVertexShader = R"(
    #version 330 core
    layout (location = 0) in vec3 aPosition;
    layout (location = 2) in vec2 aTexCoord;
    out vec2 v_TexCoord;
    uniform mat4 uProjection;
    uniform mat4 uView;
    uniform mat4 uModel;
    void main() {
        gl_Position = uProjection * uView * uModel * vec4(aPosition, 1.0);
        v_TexCoord = aTexCoord;
    }
)";

static const char *basicFragmentShader = R"(
    #version 330 core
    in vec2 v_TexCoord;
    out vec4 color;
    uniform sampler2D uTexture;
    uniform vec4 uObjectColor;
    void main() {
        color = texture(uTexture, v_TexCoord) * uObjectColor;
    }
)";

static const char *uiShapeVertexShader = R"(
    #version 330 core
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
    #version 330 core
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
        float smoothness = 0.70;
        float alpha = 1.0 - smoothstep(-smoothness, smoothness, distance);
        float borderDistance = distance + u_borderWidth;
        float borderAlpha = 1.0 - smoothstep(-smoothness, smoothness, borderDistance);
        vec4 finalColor = mix(u_borderColor, u_color, borderAlpha);
        FragColor = vec4(finalColor.rgb, finalColor.a * alpha);
    }
)";

static const char *fullscreenVertexShader = R"(
    #version 330 core
    layout (location = 0) in vec3 aPosition;
    out vec2 v_uv;
    void main() {
        gl_Position = vec4(2. * aPosition.xy, 0., 1.);
        v_uv = aPosition.xy + .5;
    }
)";

static const std::string starFunctions = R"(
    #version 330 core
    float hash(vec2 p) {
        vec3 q = fract(p.xyx * vec3(.1031, .1030, .0973));
        q += dot(q, q.yzx + 33.33);
        return fract((q.x + q.y) * q.z);
    }
    vec2 starCenter(vec2 id) {
        return .15 + .7 * vec2(hash(id + 7.), hash(id + 19.));
    }
    vec4 starData(vec2 id) {
        return vec4(hash(id), starCenter(id), hash(id + 4.));
    }
)";

// Generate one texel per star, independent of screen size and animation time.
static const auto starTableFragmentShader = starFunctions + R"(
    out vec4 data;
    void main() {
        data = starData(floor(gl_FragCoord.xy));
    }
)";

// One full-screen pass for the sky, stars and faint stacks along the horizon.
static const auto backdropFragmentShader = starFunctions + R"(
    in vec2 v_uv;
    out vec4 color;
    uniform vec2 size;
    uniform vec4 blue;
    uniform vec4 violet;
    uniform float time;
    uniform bool menu;
    uniform sampler2D starTable;
    float light(vec2 d) {
        return exp(-dot(d, d));
    }
    void main() {
        vec2 uv = v_uv;
        vec2 pixel = floor(uv * size);
        float unit = max(0.7, min(size.x, size.y) / 800.);
        vec3 sky = vec3(.028, .024, .074);
        vec3 aura = blue.rgb * light((uv - vec2(.35, .65)) * vec2(2.8, 2.5))
                  + violet.rgb * light((uv - vec2(.75, .56)) * vec2(3., 2.7));
        sky += aura * (menu ? .16 : .075);

        vec2 field = pixel / (46. * unit);
        vec2 id = floor(field);
        // Unusually wide or tall windows can extend past the cached cells.
        ivec2 cellId = ivec2(id);
        vec4 star = all(lessThan(cellId, textureSize(starTable, 0)))
                  ? texelFetch(starTable, cellId, 0) : starData(id);
        vec2 delta = abs(fract(field) - star.yz) * 46.;
        // Only the bright stars have a halo beyond the core's smoothstep.
        bool sparkle = star.x > .954;
        if (max(delta.x, delta.y) < 1.5 || sparkle) {
            // Use the original arithmetic near visible stars. Rounding the
            // center through a texture can otherwise shift a subpixel edge.
            vec2 d = abs(fract(field) - starCenter(id)) * 46.;
            float radius = max(d.x, d.y);
            float shine = 1.0 - smoothstep(.4, 1.4, radius);
            if (sparkle) {
                shine += (1.0 - smoothstep(.3, 1.1, min(d.x,d.y)))
                       * (1.0 - smoothstep(2., 5., radius));
                shine += .28 * exp(-.05 * dot(d,d));
            }
            vec3 tint = mix(vec3(.51,.59,1.),vec3(1.,.63,.97),star.w);
            float pulse = .3 + .25 * sin(star.x * 100. + time * 1.5);
            sky += tint * min(1.,shine) * (pulse + (sparkle ? .5 : 0.))
                        * (menu ? 1. : .42);
        }
        // The skyline formula below can never reach above seven rows.
        float block = floor(26. * unit);
        if (menu && pixel.y < 7. * block) {
            vec2 cell = floor(pixel / block);
            float side = pow(abs(uv.x * 2. - 1.), 2.);
            float skyline = 1. + floor((1. + side * 6.) * hash(vec2(cell.x,7.)));
            float inset = min(min(mod(pixel.x, block),mod(pixel.y, block)),
                              min(block - mod(pixel.x,block),block - mod(pixel.y,block)));
            if (cell.y < skyline && inset > 1.) {
                vec3 hue = mix(blue.rgb, violet.rgb, hash(cell + 13.));
                sky += hue * (.10 + .16 * hash(cell)) * (1. - smoothstep(0., 8., cell.y));
            }
        }
        color = vec4(sky, 1.);
    }
)";

static const char *fboVertexShaderSrc = R"(
    #version 330 core
    layout (location = 0) in vec3 aPosition;
    uniform mat4 uProjection;
    uniform mat4 uModel;
    void main() {
        gl_Position = uProjection * uModel * vec4(aPosition, 1.0);
    }
)";

static const char *fboFragmentShaderSrc = R"(
    #version 330 core
    out vec4 FragColor;
    uniform vec4 u_Color;
    void main() {
        FragColor = u_Color;
    }
)";

static const char *simpleColorVertexShaderSrc = R"(
    #version 330 core
    layout (location = 0) in vec3 aPosition;
    uniform mat4 uProjection;
    uniform mat4 uView;
    uniform mat4 uModel;
    void main() {
        gl_Position = uProjection * uView * uModel * vec4(aPosition, 1.0);
    }
)";

static const char *simpleColorFragmentShaderSrc = R"(
    #version 330 core
    out vec4 FragColor;
    uniform vec4 uObjectColor;
    void main() {
        FragColor = uObjectColor;
    }
)";

static const char *batchVertexShaderSrc = R"(
    #version 330 core
    layout (location = 0) in vec3 aPosition;
    layout (location = 1) in vec4 aColor;

    out vec4 v_Color;

    uniform mat4 uProjection;
    uniform mat4 uView;

    void main() {
        gl_Position = uProjection * uView * vec4(aPosition, 1.0);
        v_Color = aColor;
    }
)";

static const char *batchFragmentShaderSrc = R"(
    #version 330 core
    in vec4 v_Color;
    out vec4 FragColor;

    void main() {
        FragColor = v_Color;
    }
)";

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

struct Renderer::StaticGrid {
  GLuint VAO = 0, VBO = 0;
  uint32_t vertexCount = 0;
};

struct Renderer::RenderData {
  GLuint quadVAO = 0, quadVBO = 0, quadEBO = 0;
  GLuint screenQuadVAO = 0, screenQuadVBO = 0;
  GLuint batchVAO = 0, batchVBO = 0;
  GLuint renderFBO = 0;
  GLuint starTable = 0;
  GLuint msaaFBO = 0, msaaColorRBO = 0;
  GLuint sceneFBO = 0, sceneColorTex = 0;
  GLuint pingpongFBO[2] = {0, 0};
  GLuint pingpongTex[2] = {0, 0};
  int bloomWidth = 0, bloomHeight = 0;
  int blurWidth = 0, blurHeight = 0;
  int msaaSamples = 0;
  bool bloomShadersReady = false;
  bool bloomTargetsReady = false;
  bool sceneCaptureActive = false;
  std::unique_ptr<Shader> basicShader;
  std::unique_ptr<Shader> batchShader;
  std::unique_ptr<Shader> uiShapeShader;
  std::unique_ptr<Shader> backdropShader;
  std::unique_ptr<Shader> fboShader;
  std::unique_ptr<Shader> simpleColorShader;
  std::unique_ptr<Shader> bloomExtractShader;
  std::unique_ptr<Shader> blurShader;
  std::unique_ptr<Shader> bloomCombineShader;
  glm::mat4 projectionMatrix;
  glm::mat4 viewMatrix;
  bool isFrameActive = false;
  std::vector<QuadVertex> quadBatchVertices;
  bool quadBatchActive = false;
  std::map<uint32_t, StaticGrid> staticGrids;
  uint32_t nextGridId = 1;
  std::map<glm::vec4, GLuint, Vec4Compare> blockTextureCache;
};

Renderer::Renderer() : m_data(std::make_unique<RenderData>()) {}

Renderer::~Renderer() {
  Shutdown();
}

bool Renderer::Initialize() {
  try {
    if (!CreateShaders()) {
      SDL_Log("Failed to create shaders");
      return false;
    }

    CreateQuadMesh();
    CreateScreenQuadMesh();
    CreateBatchMesh();

    m_data->bloomShadersReady = CreateBloomShaders();

    glGenFramebuffers(1, &m_data->renderFBO);
    if (!CreateStarTable()) {
      return false;
    }

    SDL_Log("Renderer initialized successfully");
    return true;
  } catch (const std::exception &e) {
    SDL_Log("Renderer initialization failed: %s", e.what());
    return false;
  }
}

void Renderer::Shutdown() {
  if (!m_data) {
    return;
  }

  for (const auto &[id, grid] : m_data->staticGrids) {
    if (grid.VAO != 0) {
      glDeleteVertexArrays(1, &grid.VAO);
    }
    if (grid.VBO != 0) {
      glDeleteBuffers(1, &grid.VBO);
    }
  }
  m_data->staticGrids.clear();

  ClearBlockTextureCache();
  DestroyBloomTargets();

  if (m_data->quadVAO != 0) {
    glDeleteVertexArrays(1, &m_data->quadVAO);
  }
  if (m_data->quadVBO != 0) {
    glDeleteBuffers(1, &m_data->quadVBO);
  }
  if (m_data->quadEBO != 0) {
    glDeleteBuffers(1, &m_data->quadEBO);
  }
  if (m_data->screenQuadVAO != 0) {
    glDeleteVertexArrays(1, &m_data->screenQuadVAO);
  }
  if (m_data->screenQuadVBO != 0) {
    glDeleteBuffers(1, &m_data->screenQuadVBO);
  }
  if (m_data->batchVAO != 0) {
    glDeleteVertexArrays(1, &m_data->batchVAO);
  }
  if (m_data->batchVBO != 0) {
    glDeleteBuffers(1, &m_data->batchVBO);
  }
  glDeleteTextures(1, &m_data->starTable);
  if (m_data->renderFBO != 0) {
    glDeleteFramebuffers(1, &m_data->renderFBO);
  }

  m_data.reset();
}

void Renderer::DestroyBloomTargets() {
  if (!m_data) {
    return;
  }
  if (m_data->msaaFBO != 0) {
    glDeleteFramebuffers(1, &m_data->msaaFBO);
    m_data->msaaFBO = 0;
  }
  if (m_data->msaaColorRBO != 0) {
    glDeleteRenderbuffers(1, &m_data->msaaColorRBO);
    m_data->msaaColorRBO = 0;
  }
  if (m_data->sceneFBO != 0) {
    glDeleteFramebuffers(1, &m_data->sceneFBO);
    m_data->sceneFBO = 0;
  }
  if (m_data->sceneColorTex != 0) {
    glDeleteTextures(1, &m_data->sceneColorTex);
    m_data->sceneColorTex = 0;
  }
  for (int i = 0; i < 2; ++i) {
    if (m_data->pingpongFBO[i] != 0) {
      glDeleteFramebuffers(1, &m_data->pingpongFBO[i]);
      m_data->pingpongFBO[i] = 0;
    }
    if (m_data->pingpongTex[i] != 0) {
      glDeleteTextures(1, &m_data->pingpongTex[i]);
      m_data->pingpongTex[i] = 0;
    }
  }
  m_data->bloomWidth = 0;
  m_data->bloomHeight = 0;
  m_data->blurWidth = 0;
  m_data->blurHeight = 0;
  m_data->msaaSamples = 0;
  m_data->bloomTargetsReady = false;
  m_data->sceneCaptureActive = false;
}

bool Renderer::EnsureBloomTargets(int width, int height) {
  if (!m_data || !m_data->bloomShadersReady || width <= 0 || height <= 0) {
    return false;
  }
  if (m_data->bloomTargetsReady && m_data->bloomWidth == width &&
      m_data->bloomHeight == height) {
    return true;
  }

  DestroyBloomTargets();

  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  GLint samples = 0;
  GLint maxSamples = 0;
  glGetIntegerv(GL_SAMPLES, &samples);
  glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
  samples = std::clamp(samples, 0, maxSamples);

  if (samples > 0) {
    glGenFramebuffers(1, &m_data->msaaFBO);
    glGenRenderbuffers(1, &m_data->msaaColorRBO);
    glBindRenderbuffer(GL_RENDERBUFFER, m_data->msaaColorRBO);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA16F,
                                     width, height);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    glBindFramebuffer(GL_FRAMEBUFFER, m_data->msaaFBO);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                              GL_RENDERBUFFER, m_data->msaaColorRBO);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
      glDeleteFramebuffers(1, &m_data->msaaFBO);
      glDeleteRenderbuffers(1, &m_data->msaaColorRBO);
      m_data->msaaFBO = 0;
      m_data->msaaColorRBO = 0;
      samples = 0;
    }
  }
  m_data->msaaSamples = samples;

  glGenFramebuffers(1, &m_data->sceneFBO);
  glGenTextures(1, &m_data->sceneColorTex);
  glBindTexture(GL_TEXTURE_2D, m_data->sceneColorTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA,
               GL_FLOAT, nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

  glBindFramebuffer(GL_FRAMEBUFFER, m_data->sceneFBO);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                         m_data->sceneColorTex, 0);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    DestroyBloomTargets();
    return false;
  }

  const int blurW = std::max(1, width / 4);
  const int blurH = std::max(1, height / 4);
  glGenFramebuffers(2, m_data->pingpongFBO);
  glGenTextures(2, m_data->pingpongTex);
  for (int i = 0; i < 2; ++i) {
    glBindTexture(GL_TEXTURE_2D, m_data->pingpongTex[i]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, blurW, blurH, 0, GL_RGBA,
                 GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindFramebuffer(GL_FRAMEBUFFER, m_data->pingpongFBO[i]);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           m_data->pingpongTex[i], 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
      glBindTexture(GL_TEXTURE_2D, 0);
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      DestroyBloomTargets();
      return false;
    }
  }

  glBindTexture(GL_TEXTURE_2D, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  m_data->bloomWidth = width;
  m_data->bloomHeight = height;
  m_data->blurWidth = blurW;
  m_data->blurHeight = blurH;
  m_data->bloomTargetsReady = true;
  return true;
}

bool Renderer::BeginSceneCapture(int width, int height,
                                 const glm::vec4 &clearColor) {
  if (!EnsureBloomTargets(width, height)) {
    m_data->sceneCaptureActive = false;
    return false;
  }

  const GLuint targetFBO =
      m_data->msaaSamples > 0 ? m_data->msaaFBO : m_data->sceneFBO;
  glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);
  glViewport(0, 0, width, height);
  glClearColor(clearColor.r, clearColor.g, clearColor.b, clearColor.a);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  m_data->sceneCaptureActive = true;
  return true;
}

void Renderer::EndSceneAndDrawBloom(float intensity, float threshold) {
  if (!m_data || !m_data->sceneCaptureActive) {
    return;
  }
  m_data->sceneCaptureActive = false;

  const bool blending = glIsEnabled(GL_BLEND);
  const bool depthTest = glIsEnabled(GL_DEPTH_TEST);
  if (blending) {
    glDisable(GL_BLEND);
  }
  if (depthTest) {
    glDisable(GL_DEPTH_TEST);
  }

  if (m_data->msaaSamples > 0) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_data->msaaFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_data->sceneFBO);
    glBlitFramebuffer(0, 0, m_data->bloomWidth, m_data->bloomHeight, 0, 0,
                      m_data->bloomWidth, m_data->bloomHeight,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
  }

  glBindVertexArray(m_data->screenQuadVAO);

  // Extract bright pixels into quarter-res pingpongTex[0].
  glBindFramebuffer(GL_FRAMEBUFFER, m_data->pingpongFBO[0]);
  glViewport(0, 0, m_data->blurWidth, m_data->blurHeight);
  m_data->bloomExtractShader->Use();
  m_data->bloomExtractShader->SetInt("sceneTexture", 0);
  m_data->bloomExtractShader->SetFloat("threshold", threshold);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, m_data->sceneColorTex);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  // Separable Gaussian blur passes (even count ends in pingpongTex[0]).
  m_data->blurShader->Use();
  m_data->blurShader->SetInt("image", 0);
  bool horizontal = true;
  for (int i = 0; i < 6; ++i) {
    const int src = horizontal ? 0 : 1;
    const int dst = horizontal ? 1 : 0;
    glBindFramebuffer(GL_FRAMEBUFFER, m_data->pingpongFBO[dst]);
    m_data->blurShader->SetBool("horizontal", horizontal);
    glBindTexture(GL_TEXTURE_2D, m_data->pingpongTex[src]);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    horizontal = !horizontal;
  }

  // Composite scene + blurred glow onto the default framebuffer.
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(0, 0, m_data->bloomWidth, m_data->bloomHeight);
  m_data->bloomCombineShader->Use();
  m_data->bloomCombineShader->SetInt("sceneTexture", 0);
  m_data->bloomCombineShader->SetInt("bloomTexture", 1);
  m_data->bloomCombineShader->SetFloat("bloomIntensity", intensity);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, m_data->sceneColorTex);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, m_data->pingpongTex[0]);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  glBindTexture(GL_TEXTURE_2D, 0);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, 0);
  glBindVertexArray(0);
  Shader::Unuse();

  if (depthTest) {
    glEnable(GL_DEPTH_TEST);
  }
  if (blending) {
    glEnable(GL_BLEND);
  }
}

void Renderer::BeginFrame(const glm::mat4 &projection, const glm::mat4 &view) {
  m_data->projectionMatrix = projection;
  m_data->viewMatrix = view;
  m_data->isFrameActive = true;
}

void Renderer::EndFrame() {
  if (m_data->quadBatchActive) {
    EndBatchQuads();
  }
  m_data->isFrameActive = false;
}

void Renderer::SetLineWidth(float width) {
  glLineWidth(width);
}

void Renderer::DrawQuad(const glm::mat4 &transform, const glm::vec4 &color) {
  if (!m_data->isFrameActive || !m_data->simpleColorShader) {
    return;
  }

  auto &shader = *m_data->simpleColorShader;
  shader.Use();
  shader.SetMat4("uProjection", m_data->projectionMatrix);
  shader.SetMat4("uView", m_data->viewMatrix);
  shader.SetMat4("uModel", transform);
  shader.SetVec4("uObjectColor", color);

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
  m_data->basicShader->SetInt("uTexture", 0);
  m_data->basicShader->SetVec4("uObjectColor", tint);

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, textureID);
  glBindVertexArray(m_data->quadVAO);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);
  glBindTexture(GL_TEXTURE_2D, 0);
}

// Both backdrop passes replace every pixel in their viewport.
static void DrawFullscreenQuad(GLuint vao) {
  const bool blending = glIsEnabled(GL_BLEND);
  glDisable(GL_BLEND);
  glBindVertexArray(vao);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);
  if (blending) {
    glEnable(GL_BLEND);
  }
}

bool Renderer::CreateStarTable() {
  Shader shader;
  if (!shader.LoadFromSource(fullscreenVertexShader, starTableFragmentShader)) {
    return false;
  }

  // 64 KiB covers aspect ratios up to 3.68:1, even on Retina displays.
  constexpr int side = 64;
  glGenTextures(1, &m_data->starTable);
  glBindTexture(GL_TEXTURE_2D, m_data->starTable);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, side, side, 0, GL_RGBA, GL_FLOAT,
               nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glBindTexture(GL_TEXTURE_2D, 0);

  glBindFramebuffer(GL_FRAMEBUFFER, m_data->renderFBO);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                         m_data->starTable, 0);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    SDL_Log("Cannot render the star table");
    return false;
  }
  GLint viewport[4];
  glGetIntegerv(GL_VIEWPORT, viewport);
  glViewport(0, 0, side, side);
  shader.Use();
  DrawFullscreenQuad(m_data->quadVAO);
  Shader::Unuse();
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
  return true;
}

void Renderer::DrawBackdrop(glm::vec2 size, glm::vec4 blue, glm::vec4 violet,
                            float time, bool menu) {
  auto &shader = *m_data->backdropShader;
  shader.Use();
  shader.SetVec2("size", size);
  shader.SetVec4("blue", blue);
  shader.SetVec4("violet", violet);
  shader.SetFloat("time", time);
  shader.SetBool("menu", menu);
  shader.SetInt("starTable", 0);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, m_data->starTable);
  DrawFullscreenQuad(m_data->quadVAO);
  glBindTexture(GL_TEXTURE_2D, 0);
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
  glm::mat4 model = glm::mat4(1.0f);
  model = glm::translate(model, {position.x + (size.x * 0.5f),
                                 position.y + (size.y * 0.5f), 0.0f
                                });
  model = glm::scale(model, {size.x, size.y, 1.0f});
  m_data->uiShapeShader->SetMat4("uModel", model);
  glBindVertexArray(m_data->quadVAO);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
  glBindVertexArray(0);
}

void Renderer::DrawPanelWithShadow(
  const glm::vec2 &position, const glm::vec2 &size, const glm::vec4 &color,
  float cornerRadius, float borderWidth, const glm::vec4 &borderColor,
  const glm::vec2 &shadowOffset, float shadowBlur,
  const glm::vec4 &shadowColor, const glm::mat4 &projection) {
  // Draw shadow layers (simple multi-layer approximation)
  for (int i = 3; i > 0; --i) {
    float alpha = shadowColor.a * (1.0f - (i / 4.0f));
    glm::vec4 layerColor = {shadowColor.r, shadowColor.g, shadowColor.b, alpha};
    glm::vec2 layerOffset = shadowOffset * (float)i / 3.0f;
    glm::vec2 layerSize = size + glm::vec2(shadowBlur * i / 3.0f);

    DrawRoundedPanel(position + layerOffset - glm::vec2(shadowBlur * i / 6.0f),
                     layerSize, layerColor, cornerRadius + (i * 2.0f), 0.0f,
    {0, 0, 0, 0}, projection);
  }

  // Draw main panel on top
  DrawRoundedPanel(position, size, color, cornerRadius, borderWidth,
                   borderColor, projection);
}

void Renderer::DrawStaticGrid(uint32_t gridId, const glm::vec4 &color) {
  if (!m_data->isFrameActive || !m_data->simpleColorShader) {
    return;
  }

  auto it = m_data->staticGrids.find(gridId);
  if (it == m_data->staticGrids.end() || it->second.VAO == 0) {
    return;
  }

  m_data->simpleColorShader->Use();
  m_data->simpleColorShader->SetMat4("uProjection", m_data->projectionMatrix);
  m_data->simpleColorShader->SetMat4("uView", m_data->viewMatrix);
  m_data->simpleColorShader->SetMat4("uModel", glm::mat4(1.0f));
  m_data->simpleColorShader->SetVec4("uObjectColor", color);

  glBindVertexArray(it->second.VAO);
  glDrawArrays(GL_LINES, 0, it->second.vertexCount);
  glBindVertexArray(0);
}

uint32_t Renderer::CreateStaticGrid(int width, int height, float cellSize,
                                    const glm::vec2 &offset) {
  std::vector<glm::vec3> vertices;
  for (int i = 0; i <= height; ++i) {
    vertices.emplace_back(offset.x, offset.y + (i * cellSize), 0.0f);
    vertices.emplace_back(offset.x + (width * cellSize),
                          offset.y + (i * cellSize), 0.0f);
  }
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

void Renderer::_drawBlockToFBO(const glm::vec4 &color) {
  const int TEXTURE_SIZE = 64;
  glm::mat4 ortho =
    glm::ortho(0.0f, (float)TEXTURE_SIZE, 0.0f, (float)TEXTURE_SIZE);

  m_data->fboShader->Use();
  m_data->fboShader->SetMat4("uProjection", ortho);
  glBindVertexArray(m_data->quadVAO);

  // Draw main block
  glm::vec3 center = {TEXTURE_SIZE / 2.0f, TEXTURE_SIZE / 2.0f, 0.0f};
  glm::mat4 model =
    glm::translate(glm::mat4(1.0f), center) *
    glm::scale(glm::mat4(1.0f), {TEXTURE_SIZE, TEXTURE_SIZE, 1.0f});
  m_data->fboShader->SetMat4("uModel", model);
  m_data->fboShader->SetVec4("u_Color", color);
  glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);

  // Draw highlights
  float highlightSize = TEXTURE_SIZE / 7.0f;
  glm::vec4 highlightColor(1.0f, 1.0f, 1.0f, std::min(color.a * 2.0f, 1.0f));
  m_data->fboShader->SetVec4("u_Color", highlightColor);
  const glm::vec3 positions[] = {
    {center.x - (highlightSize * 3), center.y - (highlightSize * 3), 0.0f},
    {center.x - (highlightSize * 2), center.y - (highlightSize * 2), 0.0f},
    {center.x - (highlightSize * 2), center.y - (highlightSize * 1), 0.0f},
    {center.x - (highlightSize * 1), center.y - (highlightSize * 2), 0.0f},
  };
  for (const auto &pos : positions) {
    model = glm::translate(glm::mat4(1.0f), pos) *
            glm::scale(glm::mat4(1.0f), {highlightSize, highlightSize, 1.0f});
    m_data->fboShader->SetMat4("uModel", model);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
  }
  glBindVertexArray(0);
}

GLuint Renderer::GetOrCreateBlockTexture(const glm::vec4 &color) {
  if (m_data->blockTextureCache.contains(color)) {
    return m_data->blockTextureCache.at(color);
  }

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
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

  glBindFramebuffer(GL_FRAMEBUFFER, m_data->renderFBO);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                         textureID, 0);

  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
    SDL_Log("Framebuffer incomplete for texture generation!");
    glBindFramebuffer(GL_FRAMEBUFFER, last_fbo);
    glDeleteTextures(1, &textureID);
    return 0;
  }

  glViewport(0, 0, TEXTURE_SIZE, TEXTURE_SIZE);
  glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  _drawBlockToFBO(color);

  glBindFramebuffer(GL_FRAMEBUFFER, last_fbo);
  glViewport(last_viewport[0], last_viewport[1], last_viewport[2],
             last_viewport[3]);
  glBindTexture(GL_TEXTURE_2D, 0);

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

void Renderer::CreateQuadMesh() {
  float quadVertices[] = {-0.5f, -0.5f, 0.0f,  1.0f,  1.0f, 1.0f, 1.0f, 0.0f,
                          0.0f,  0.5f,  -0.5f, 0.0f,  1.0f, 1.0f, 1.0f, 1.0f,
                          1.0f,  0.0f,  0.5f,  0.5f,  0.0f, 1.0f, 1.0f, 1.0f,
                          1.0f,  1.0f,  1.0f,  -0.5f, 0.5f, 0.0f, 1.0f, 1.0f,
                          1.0f,  1.0f,  0.0f,  1.0f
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
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), nullptr);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 9 * sizeof(float),
                        (void *)(3 * sizeof(float)));
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 9 * sizeof(float),
                        (void *)(7 * sizeof(float)));
  glEnableVertexAttribArray(2);
  glBindVertexArray(0);
}

void Renderer::CreateScreenQuadMesh() {
  static constexpr float screenQuadVertices[] = {
      -1.0f, -1.0f, 0.0f, 0.0f,
       1.0f, -1.0f, 1.0f, 0.0f,
      -1.0f,  1.0f, 0.0f, 1.0f,
       1.0f,  1.0f, 1.0f, 1.0f,
  };
  glGenVertexArrays(1, &m_data->screenQuadVAO);
  glGenBuffers(1, &m_data->screenQuadVBO);
  glBindVertexArray(m_data->screenQuadVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->screenQuadVBO);
  glBufferData(GL_ARRAY_BUFFER, sizeof(screenQuadVertices), screenQuadVertices,
               GL_STATIC_DRAW);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                        (void *)(2 * sizeof(float)));
  glEnableVertexAttribArray(1);
  glBindVertexArray(0);
}

void Renderer::CreateBatchMesh() {
  glGenVertexArrays(1, &m_data->batchVAO);
  glGenBuffers(1, &m_data->batchVBO);
  glBindVertexArray(m_data->batchVAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_data->batchVBO);
  glBindVertexArray(0);
}

bool Renderer::CreateShaders() {
  m_data->basicShader = std::make_unique<Shader>();
  if (!m_data->basicShader->LoadFromSource(basicVertexShader,
      basicFragmentShader)) {
    SDL_Log("Failed to create Basic shader");
    return false;
  }
  m_data->batchShader = std::make_unique<Shader>();
  if (!m_data->batchShader->LoadFromSource(batchVertexShaderSrc,
      batchFragmentShaderSrc)) {
    SDL_Log("Failed to create Batch shader");
    return false;
  }
  m_data->uiShapeShader = std::make_unique<Shader>();
  if (!m_data->uiShapeShader->LoadFromSource(uiShapeVertexShader,
      uiShapeFragmentShader)) {
    SDL_Log("Failed to create UI Shape shader");
    return false;
  }
  m_data->backdropShader = std::make_unique<Shader>();
  if (!m_data->backdropShader->LoadFromSource(fullscreenVertexShader,
      backdropFragmentShader)) {
    return false;
  }
  m_data->fboShader = std::make_unique<Shader>();
  if (!m_data->fboShader->LoadFromSource(fboVertexShaderSrc,
                                         fboFragmentShaderSrc)) {
    SDL_Log("Failed to create FBO shader");
    return false;
  }
  m_data->simpleColorShader = std::make_unique<Shader>();
  if (!m_data->simpleColorShader->LoadFromSource(
        simpleColorVertexShaderSrc, simpleColorFragmentShaderSrc)) {
    SDL_Log("Failed to create Simple Color shader");
    return false;
  }
  return true;
}

bool Renderer::CreateBloomShaders() {
  std::error_code error;
  if (!std::filesystem::exists(Paths::Asset("shaders/screen_quad.vert"),
                               error)) {
    return false;
  }
  m_data->bloomExtractShader = std::make_unique<Shader>();
  if (!m_data->bloomExtractShader->LoadFromFiles(
          "shaders/screen_quad.vert", "shaders/bloom_extract.frag")) {
    m_data->bloomExtractShader.reset();
    return false;
  }
  m_data->blurShader = std::make_unique<Shader>();
  if (!m_data->blurShader->LoadFromFiles("shaders/screen_quad.vert",
                                         "shaders/blur.frag")) {
    m_data->bloomExtractShader.reset();
    m_data->blurShader.reset();
    return false;
  }
  m_data->bloomCombineShader = std::make_unique<Shader>();
  if (!m_data->bloomCombineShader->LoadFromFiles(
          "shaders/screen_quad.vert", "shaders/bloom_combine.frag")) {
    m_data->bloomExtractShader.reset();
    m_data->blurShader.reset();
    m_data->bloomCombineShader.reset();
    return false;
  }
  return true;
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
  const glm::vec3 p0 = transform * glm::vec4(-0.5f, -0.5f, 0.0f, 1.0f);
  const glm::vec3 p1 = transform * glm::vec4(0.5f, -0.5f, 0.0f, 1.0f);
  const glm::vec3 p2 = transform * glm::vec4(0.5f, 0.5f, 0.0f, 1.0f);
  const glm::vec3 p3 = transform * glm::vec4(-0.5f, 0.5f, 0.0f, 1.0f);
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
  m_data->batchShader->Use();
  m_data->batchShader->SetMat4("uProjection", m_data->projectionMatrix);
  m_data->batchShader->SetMat4("uView", m_data->viewMatrix);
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
