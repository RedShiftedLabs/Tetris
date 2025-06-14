#pragma once

#include "Renderer.h"
#include "TetrisGame.h"
#include "TextRenderer.h"
#include <array>
#include <memory>
#include <utility>

struct UITheme {
  glm::vec4 backgroundColor{0.15f, 0.15f, 0.2f, 0.85f};
  glm::vec4 panelColor{0.12f, 0.12f, 0.18f, 0.9f};
  glm::vec4 borderColor{0.3f, 0.3f, 0.4f, 1.0f};
  glm::vec4 primaryText{0.95f, 0.95f, 0.98f, 1.0f};
  glm::vec4 secondaryText{0.7f, 0.7f, 0.8f, 1.0f};
  glm::vec4 accentColor{0.4f, 0.6f, 1.0f, 1.0f};
  glm::vec4 successColor{0.4f, 0.8f, 0.4f, 1.0f};
  glm::vec4 warningColor{1.0f, 0.8f, 0.2f, 1.0f};
  glm::vec4 dangerColor{1.0f, 0.4f, 0.4f, 1.0f};

  float cornerRadius = 8.0f;
  float padding = 16.0f;
  float margin = 12.0f;
  float borderWidth = 2.0f;
};

struct UIPanel {
  glm::vec2 position;
  glm::vec2 size;
  glm::vec4 color;
  float cornerRadius;
  bool visible = true;
  float alpha = 1.0f;

  UIPanel(const glm::vec2 &pos, const glm::vec2 &sz, const glm::vec4 &col,
          float radius = 8.0f)
      : position(pos), size(sz), color(col), cornerRadius(radius) {}
};

class UI {
public:
  UI();
  ~UI();

  // Delete copy operations
  UI(const UI &) = delete;
  UI &operator=(const UI &) = delete;

  static bool Initialize(TextRenderer *textRenderer);
  void Update(float deltaTime, const TetrisGame &game);
  void Render(Renderer *renderer, TextRenderer *textRenderer,
              const TetrisGame &game, const glm::mat4 &projection,
              float framebufferWidth, float framebufferHeight);
  void OnResize(float newWidth, float newHeight);

  void Reset();

private:
  UITheme m_theme;

  struct AnimationState {
    float scoreAnimTime = 0.0f;
    float levelAnimTime = 0.0f;
    float lineClearAnimTime = 0.0f;
    float gameOverAnimTime = 0.0f;
    float pulseTime = 0.0f;

    int lastScore = 0;
    int lastLevel = 0;
    int lastLines = 0;
    bool wasGameOver = false;
  } m_anim;

  struct Layout {
    UIPanel statsPanel;
    UIPanel nextPiecePanel;
    UIPanel gameOverPanel;
    UIPanel controlsPanel;

    // Track last dimensions to avoid unnecessary updates
    float lastWidth = 0.0f;
    float lastHeight = 0.0f;

    Layout(float screenWidth, float screenHeight);
    void Update(float screenWidth, float screenHeight);
  };
  std::unique_ptr<Layout> m_layout;

  // Helper structs for better code organization
  struct StatProperties {
    glm::vec4 color;
    float scale;
  };

  struct PieceBounds {
    float minX, maxX, minY, maxY;
    float width = 0.0f;
    float height = 0.0f;
  };

  // Animation state management
  void UpdateAnimationStates(const TetrisGame &game);

  // Rendering methods
  void RenderPanel(Renderer *renderer, const UIPanel &panel,
                   const glm::mat4 &projection) const;
  void RenderStatsPanel(Renderer *renderer, TextRenderer *textRenderer,
                        const TetrisGame &game, const glm::mat4 &projection);
  void RenderNextPiecePanel(Renderer *renderer, TextRenderer *textRenderer,
                            const TetrisGame &game,
                            const glm::mat4 &projection);
  void RenderGameOverPanel(Renderer *renderer, TextRenderer *textRenderer,
                           const TetrisGame &game, const glm::mat4 &projection);
  void RenderControlsPanel(Renderer *renderer, TextRenderer *textRenderer,
                           const glm::mat4 &projection);

  // Stats panel helpers
  void RenderStatLine(TextRenderer *textRenderer, const glm::mat4 &projection,
                      const char *icon, const std::string &text, float iconX,
                      float textX, float y, const StatProperties &props) const;
  void RenderLevelProgressBar(Renderer *renderer, const TetrisGame &game,
                              float x, float y, const glm::mat4 &projection);
  StatProperties GetAnimatedScoreProperties() const;
  StatProperties GetAnimatedLevelProperties() const;
  StatProperties GetAnimatedLinesProperties() const;

  // Next piece panel helpers
  void RenderNextPiecePreview(Renderer *renderer, const TetrisGame &game,
                              const glm::mat4 &projection);
  static PieceBounds CalculatePieceBounds(
      const std::array<Position, Tetromino::BLOCKS_PER_PIECE> &positions);
  static void RenderPreviewBlock(Renderer *renderer, const Position &localPos,
                                 const PieceBounds &bounds,
                                 float centeringOriginX, float centeringOriginY,
                                 float blockSize, const glm::vec4 &color,
                                 const glm::mat4 &projection);
  static void RenderBlockHighlight(Renderer *renderer, const glm::vec2 &drawPos,
                                   float mainSize, const glm::vec4 &color,
                                   const glm::mat4 &projection);

  // Game over panel helpers
  std::pair<float, float> GetGameOverAnimationValues() const;
  void RenderGameOverText(TextRenderer *textRenderer, const UIPanel &panel,
                          float alpha, float scale,
                          const glm::mat4 &projection) const;
  void RenderFinalScore(TextRenderer *textRenderer, const TetrisGame &game,
                        const UIPanel &panel, float alpha,
                        const glm::mat4 &projection) const;
  void RenderRestartInstruction(TextRenderer *textRenderer,
                                const UIPanel &panel, float alpha,
                                const glm::mat4 &projection) const;

  // Animation helpers
  void TriggerScoreAnimation();
  void TriggerLevelUpAnimation();
  void TriggerLineClearAnimation(int linesCleared);

  // Easing functions
  static float EaseOutElastic(float t);
  static float EaseOutBounce(float t);
  static float EaseInOutCubic(float t);
  static glm::vec4 LerpColor(const glm::vec4 &a, const glm::vec4 &b, float t);

  // Utility functions
  static void RenderProgressBar(Renderer *renderer, const glm::vec2 &pos,
                                const glm::vec2 &size, float progress,
                                const glm::vec4 &color,
                                const glm::vec4 &borderColor,
                                const glm::mat4 &projection);
};