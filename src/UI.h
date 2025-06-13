// UI.h - Updated Header
#pragma once

#include "Renderer.h"
#include "TetrisGame.h"
#include "TextRenderer.h"
#include <memory>
#include <string>

struct UITheme {
  // Colors
  glm::vec4 backgroundColor{0.15f, 0.15f, 0.2f, 0.85f};
  glm::vec4 panelColor{0.12f, 0.12f, 0.18f, 0.9f};
  glm::vec4 borderColor{0.3f, 0.3f, 0.4f, 1.0f};
  glm::vec4 primaryText{0.95f, 0.95f, 0.98f, 1.0f};
  glm::vec4 secondaryText{0.7f, 0.7f, 0.8f, 1.0f};
  glm::vec4 accentColor{0.4f, 0.6f, 1.0f, 1.0f};
  glm::vec4 successColor{0.4f, 0.8f, 0.4f, 1.0f};
  glm::vec4 warningColor{1.0f, 0.8f, 0.2f, 1.0f};
  glm::vec4 dangerColor{1.0f, 0.4f, 0.4f, 1.0f};

  // Sizes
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

  bool Initialize();
  void Update(float deltaTime);
  void Render(Renderer *renderer, const TetrisGame &game,
              const glm::mat4 &projection, float framebufferWidth,
              float framebufferHeight);

  void Reset();

  // Animation triggers
  void TriggerScoreAnimation();
  void TriggerLevelUpAnimation();
  void TriggerLineClearAnimation(int linesCleared);

  // Getters for theme customization
  UITheme &GetTheme() { return m_theme; }
  const UITheme &GetTheme() const { return m_theme; }

private:
  std::unique_ptr<TextRenderer> m_textRenderer;
  std::unique_ptr<TextRenderer> m_iconRenderer;
  std::unique_ptr<TextRenderer> m_titleRenderer;

  UITheme m_theme;

  // Animation state
  struct AnimationState {
    float scoreAnimTime = 0.0f;
    float levelAnimTime = 0.0f;
    float lineClearAnimTime = 0.0f;
    float gameOverAnimTime = 0.0f;
    float pulseTime = 0.0f;

    // Previous values for change detection
    int lastScore = 0;
    int lastLevel = 0;
    int lastLines = 0;
    bool wasGameOver = false;
  } m_anim;

  // UI Layout
  struct Layout {
    UIPanel statsPanel;
    UIPanel nextPiecePanel;
    UIPanel gameOverPanel;
    UIPanel controlsPanel;

    Layout(float screenWidth, float screenHeight);
    void Update(float screenWidth, float screenHeight);
  };
  std::unique_ptr<Layout> m_layout;

  // Rendering methods
  void RenderPanel(Renderer *renderer, const UIPanel &panel,
                   const glm::mat4 &projection) const;
  void RenderStatsPanel(Renderer *renderer, const TetrisGame &game,
                        const glm::mat4 &projection);
  void RenderNextPiecePanel(Renderer *renderer, const TetrisGame &game,
                            const glm::mat4 &projection);
  void RenderGameOverPanel(Renderer *renderer, const TetrisGame &game,
                           const glm::mat4 &projection);
  void RenderControlsPanel(Renderer *renderer, const glm::mat4 &projection);

  // Utility rendering
  static void RenderProgressBar(Renderer *renderer, const glm::vec2 &pos,
                                const glm::vec2 &size, float progress,
                                const glm::vec4 &color,
                                const glm::vec4 &borderColor,
                                const glm::mat4 &projection);

  // Animation helpers
  static float EaseOutElastic(float t);
  static float EaseOutBounce(float t);
  static float EaseInOutCubic(float t);
  static glm::vec4 LerpColor(const glm::vec4 &a, const glm::vec4 &b, float t);

  // Utility methods
  glm::vec2 MeasureText(TextRenderer *renderer, const std::string &text,
                        float scale);
  void DrawRoundedRect(Renderer *renderer, const glm::vec2 &pos,
                       const glm::vec2 &size, const glm::vec4 &color,
                       float cornerRadius, const glm::mat4 &projection);
};