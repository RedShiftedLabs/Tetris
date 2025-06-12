#include "UI.h"
#include "Icons.h"
#include <algorithm>
#include <cmath>

UI::UI() = default;
UI::~UI() = default;

bool UI::Initialize() {
  m_textRenderer = std::make_unique<TextRenderer>();
  if (!m_textRenderer->LoadFont("data/fonts/JetBrainsMono-SemiBold.ttf", 20)) {
    return false;
  }

  m_iconRenderer = std::make_unique<TextRenderer>();
  if (!m_iconRenderer->LoadFont("data/fonts/fontawesome/fa-solid-900.ttf",
                                18)) {
    return false;
  }

  m_titleRenderer = std::make_unique<TextRenderer>();
  return m_titleRenderer->LoadFont("data/fonts/JetBrainsMono-SemiBold.ttf", 32);
}

void UI::Update(float deltaTime) {
  m_anim.pulseTime += deltaTime * 2.0f;

  // Update animations
  if (m_anim.scoreAnimTime > 0.0f) {
    m_anim.scoreAnimTime -= deltaTime;
    m_anim.scoreAnimTime = std::max(m_anim.scoreAnimTime, 0.0f);
  }

  if (m_anim.levelAnimTime > 0.0f) {
    m_anim.levelAnimTime -= deltaTime;
    m_anim.levelAnimTime = std::max(m_anim.levelAnimTime, 0.0f);
  }

  if (m_anim.lineClearAnimTime > 0.0f) {
    m_anim.lineClearAnimTime -= deltaTime;
    m_anim.lineClearAnimTime = std::max(m_anim.lineClearAnimTime, 0.0f);
  }

  if (m_anim.gameOverAnimTime > 0.0f) {
    m_anim.gameOverAnimTime -= deltaTime;
    m_anim.gameOverAnimTime = std::max(m_anim.gameOverAnimTime, 0.0f);
  }
}

void UI::Render(Renderer *renderer, const TetrisGame &game,
                const glm::mat4 &projection, float framebufferWidth,
                float framebufferHeight) {
  if ((renderer == nullptr) || !m_textRenderer || !m_iconRenderer ||
      !m_titleRenderer) {
    return;
  }

  // Update layout if needed
  if (!m_layout) {
    m_layout = std::make_unique<Layout>(framebufferWidth, framebufferHeight);
  } else {
    m_layout->Update(framebufferWidth, framebufferHeight);
  }

  // Detect changes for animations
  int currentScore = game.GetScore();
  int currentLevel = game.GetLevel();
  int currentLines = game.GetLinesCleared();
  bool currentGameOver = game.IsGameOver();

  if (currentScore != m_anim.lastScore) {
    TriggerScoreAnimation();
    m_anim.lastScore = currentScore;
  }

  if (currentLevel != m_anim.lastLevel) {
    TriggerLevelUpAnimation();
    m_anim.lastLevel = currentLevel;
  }

  if (currentLines != m_anim.lastLines) {
    TriggerLineClearAnimation(currentLines - m_anim.lastLines);
    m_anim.lastLines = currentLines;
  }

  if (currentGameOver && !m_anim.wasGameOver) {
    m_anim.gameOverAnimTime = 1.0f;
    m_anim.wasGameOver = currentGameOver;
  } else if (!currentGameOver) {
    m_anim.wasGameOver = false;
  }

  // Render UI panels
  RenderStatsPanel(renderer, game, projection);
  RenderNextPiecePanel(renderer, game, projection);
  RenderControlsPanel(renderer, projection);

  if (game.IsGameOver()) {
    RenderGameOverPanel(renderer, game, projection);
  }
}

void UI::RenderStatsPanel(Renderer *renderer, const TetrisGame &game,
                          const glm::mat4 &projection) {
  // Render panel background
  RenderPanel(renderer, m_layout->statsPanel, projection);

  const float padding = m_theme.padding;
  const float lineHeight = 32.0f;
  float currentY = m_layout->statsPanel.position.y +
                   m_layout->statsPanel.size.y - padding - 24.0f;
  float iconX = m_layout->statsPanel.position.x + padding;
  float textX = iconX + 32.0f;

  // Score with animation
  glm::vec4 scoreColor = m_theme.primaryText;
  float scoreScale = 1.0f;
  if (m_anim.scoreAnimTime > 0.0f) {
    float t = 1.0f - (m_anim.scoreAnimTime / 0.5f);
    scoreScale = 1.0f + EaseOutElastic(t) * 0.3f;
    scoreColor = LerpColor(m_theme.accentColor, m_theme.primaryText, t);
  }

  m_iconRenderer->RenderText(projection, ICON_FA_TROPHY, iconX, currentY, 1.0f,
                             m_theme.accentColor);
  std::string scoreText = std::to_string(game.GetScore());
  m_textRenderer->RenderText(projection, scoreText, textX, currentY, scoreScale,
                             scoreColor);

  currentY -= lineHeight;

  // Level with animation
  glm::vec4 levelColor = m_theme.primaryText;
  float levelScale = 1.0f;
  if (m_anim.levelAnimTime > 0.0f) {
    float t = 1.0f - (m_anim.levelAnimTime / 0.5f);
    levelScale = 1.0f + EaseOutBounce(t) * 0.2f;
    levelColor = LerpColor(m_theme.successColor, m_theme.primaryText, t);
  }

  m_iconRenderer->RenderText(projection, ICON_FA_LAYER_GROUP, iconX, currentY,
                             1.0f, m_theme.accentColor);
  std::string levelText = std::to_string(game.GetLevel());
  m_textRenderer->RenderText(projection, levelText, textX, currentY, levelScale,
                             levelColor);

  currentY -= lineHeight;

  // Lines with animation
  glm::vec4 linesColor = m_theme.primaryText;
  if (m_anim.lineClearAnimTime > 0.0f) {
    float t = m_anim.lineClearAnimTime / 0.3f;
    linesColor = LerpColor(m_theme.primaryText, m_theme.warningColor, t);
  }

  m_iconRenderer->RenderText(projection, ICON_FA_BARS, iconX, currentY, 1.0f,
                             m_theme.accentColor);
  std::string linesText = std::to_string(game.GetLinesCleared());
  m_textRenderer->RenderText(projection, linesText, textX, currentY, 1.0f,
                             linesColor);

  currentY -= lineHeight;

  // Level progress bar
  int linesForNextLevel = (game.GetLevel() + 1) * 10;
  int currentLevelLines = game.GetLinesCleared() % 10;
  float progress = static_cast<float>(currentLevelLines) / 10.0f;

  glm::vec2 progressPos(iconX, currentY - 8.0f);
  glm::vec2 progressSize(m_layout->statsPanel.size.x - (2 * padding), 6.0f);
  RenderProgressBar(renderer, progressPos, progressSize, progress,
                    m_theme.accentColor, projection);
}

void UI::RenderNextPiecePanel(Renderer *renderer, const TetrisGame &game,
                              const glm::mat4 &projection) {
  RenderPanel(renderer, m_layout->nextPiecePanel, projection);

  const float padding = m_theme.padding;
  float titleY = m_layout->nextPiecePanel.position.y +
                 m_layout->nextPiecePanel.size.y - padding - 20.0f;

  // Title
  m_textRenderer->RenderText(projection, "NEXT",
                             m_layout->nextPiecePanel.position.x + padding,
                             titleY, 1.0f, m_theme.secondaryText);

  // Next piece preview
  Tetromino nextPiece = game.GetNextPiece();
  const TetrisCell &cell = game.GetCell();
  auto color = TetrisCell::GetColor(nextPiece.GetColor());

  std::array<Position, Tetromino::BLOCKS_PER_PIECE> positions;
  nextPiece.FillBlockPositions(positions);

  // Center the piece in the panel
  glm::vec2 panelCenter =
      m_layout->nextPiecePanel.position + m_layout->nextPiecePanel.size * 0.5f;
  panelCenter.y -= 10.0f; // Offset down a bit

  const float blockSize = cell.GetSize() * 0.8f; // Slightly smaller blocks

  for (const auto &localPos : positions) {
    float drawX = panelCenter.x + (localPos.x * blockSize) - blockSize;
    float drawY = panelCenter.y - (localPos.y * blockSize);
    TetrisCell::DrawAtPixel(renderer, drawX, drawY, blockSize, color);
  }
}

void UI::RenderGameOverPanel(Renderer *renderer, const TetrisGame &game,
                             const glm::mat4 &projection) {
  // Animate panel appearance
  float alpha = 1.0f;
  float scale = 1.0f;
  if (m_anim.gameOverAnimTime > 0.0f) {
    float t = 1.0f - m_anim.gameOverAnimTime;
    alpha = EaseInOutCubic(t);
    scale = 0.8f + EaseOutBounce(t) * 0.2f;
  }

  UIPanel gameOverPanel = m_layout->gameOverPanel;
  gameOverPanel.color.a *= alpha;

  RenderPanel(renderer, gameOverPanel, projection);

  // Game Over text
  std::string gameOverText = "GAME OVER";
  glm::vec2 textSize = MeasureText(gameOverText, 1.5f);
  glm::vec2 textPos =
      gameOverPanel.position + (gameOverPanel.size - textSize) * 0.5f;
  textPos.y += 20.0f;

  glm::vec4 gameOverColor = m_theme.dangerColor;
  gameOverColor.a *= alpha;

  m_titleRenderer->RenderText(projection, gameOverText, textPos.x, textPos.y,
                              1.5f * scale, gameOverColor);

  // Restart instruction
  std::string restartText = "Press 'R' to Restart";
  glm::vec2 restartSize = MeasureText(restartText, 0.8f);
  glm::vec2 restartPos =
      gameOverPanel.position + (gameOverPanel.size - restartSize) * 0.5f;
  restartPos.y -= 30.0f;

  glm::vec4 restartColor = m_theme.secondaryText;
  restartColor.a *= alpha;

  // Add pulsing effect
  float pulse = 0.8f + (0.2f * std::sin(m_anim.pulseTime * 3.0f));
  restartColor.a *= pulse;

  m_textRenderer->RenderText(projection, restartText, restartPos.x,
                             restartPos.y, 0.8f, restartColor);

  // Final score
  std::string finalScoreText =
      "Final Score: " + std::to_string(game.GetScore());
  glm::vec2 scoreSize = MeasureText(finalScoreText, 1.0f);
  glm::vec2 scorePos =
      gameOverPanel.position + (gameOverPanel.size - scoreSize) * 0.5f;
  scorePos.y -= 60.0f;

  glm::vec4 finalScoreColor = m_theme.primaryText;
  finalScoreColor.a *= alpha;

  m_textRenderer->RenderText(projection, finalScoreText, scorePos.x, scorePos.y,
                             1.0f, finalScoreColor);
}

void UI::RenderControlsPanel(Renderer *renderer, const glm::mat4 &projection) {
  RenderPanel(renderer, m_layout->controlsPanel, projection);

  const float padding = m_theme.padding;
  const float lineHeight = 22.0f;
  float currentY = m_layout->controlsPanel.position.y +
                   m_layout->controlsPanel.size.y - padding - 18.0f;
  float textX = m_layout->controlsPanel.position.x + padding;

  // Controls title
  m_textRenderer->RenderText(projection, "CONTROLS", textX, currentY, 0.9f,
                             m_theme.secondaryText);
  currentY -= lineHeight + 4.0f;

  // Control instructions
  struct Control {
    std::string key;
    std::string action;
  };

  std::vector<Control> controls = {{"A/D", "Move"},
                                   {"S", "Soft Drop"},
                                   {"W/Q", "Rotate"},
                                   {"SPACE", "Hard Drop"},
                                   {"R", "Restart"}};

  for (const auto &control : controls) {
    m_textRenderer->RenderText(projection, control.key, textX, currentY, 0.7f,
                               m_theme.accentColor);
    m_textRenderer->RenderText(projection, control.action, textX + 60.0f,
                               currentY, 0.7f, m_theme.secondaryText);
    currentY -= lineHeight;
  }
}

// Animation and utility methods...
void UI::TriggerScoreAnimation() { m_anim.scoreAnimTime = 0.5f; }

void UI::TriggerLevelUpAnimation() { m_anim.levelAnimTime = 0.5f; }

void UI::TriggerLineClearAnimation(int linesCleared) {
  m_anim.lineClearAnimTime = 0.3f;
}

float UI::EaseOutElastic(float t) {
  if (t == 0.0f || t == 1.0f) {
    return t;
  }
  return (std::pow(2.0f, -10.0f * t) *
          std::sin((t - 0.075f) * (2.0f * M_PI) / 0.3f)) +
         1.0f;
}

float UI::EaseOutBounce(float t) {
  if (t < 1.0f / 2.75f) {
    return 7.5625f * t * t;
  }
  if (t < 2.0f / 2.75f) {
    t -= 1.5f / 2.75f;
    return (7.5625f * t * t) + 0.75f;
  }
  if (t < 2.5f / 2.75f) {
    t -= 2.25f / 2.75f;
    return (7.5625f * t * t) + 0.9375f;
  }
  t -= 2.625f / 2.75f;
  return (7.5625f * t * t) + 0.984375f;
}

float UI::EaseInOutCubic(float t) {
  return t < 0.5f ? 4.0f * t * t * t
                  : 1.0f - (std::pow((-2.0f * t) + 2.0f, 3.0f) / 2.0f);
}

glm::vec4 UI::LerpColor(const glm::vec4 &a, const glm::vec4 &b, float t) {
  return a + t * (b - a);
}

// Layout implementation
UI::Layout::Layout(float screenWidth, float screenHeight)
    : statsPanel({20.0f, screenHeight - 200.0f}, {180.0f, 180.0f},
                 {0.12f, 0.12f, 0.18f, 0.9f}),
      nextPiecePanel({screenWidth - 160.0f, screenHeight - 140.0f},
                     {140.0f, 120.0f}, {0.12f, 0.12f, 0.18f, 0.9f}),
      gameOverPanel(
          {(screenWidth * 0.5f) - 200.0f, (screenHeight * 0.5f) - 100.0f},
          {400.0f, 200.0f}, {0.1f, 0.1f, 0.15f, 0.95f}),
      controlsPanel({20.0f, 20.0f}, {180.0f, 160.0f},
                    {0.12f, 0.12f, 0.18f, 0.85f}) {}

void UI::Layout::Update(float screenWidth, float screenHeight) {
  statsPanel.position = {20.0f, screenHeight - 200.0f};
  nextPiecePanel.position = {screenWidth - 160.0f, screenHeight - 140.0f};
  gameOverPanel.position = {(screenWidth * 0.5f) - 200.0f,
                            (screenHeight * 0.5f) - 100.0f};
  controlsPanel.position = {20.0f, 20.0f};
}

void UI::RenderPanel(Renderer *renderer, const UIPanel &panel,
                     const glm::mat4 &projection) {
  if (!panel.visible) {
    return;
  }

  renderer->DrawRoundedPanel(panel.position, panel.size, m_theme.panelColor,
                             m_theme.cornerRadius, m_theme.borderWidth,
                             m_theme.borderColor, projection);
}

// In UI.cpp

void UI::RenderProgressBar(Renderer *renderer, const glm::vec2 &pos,
                           const glm::vec2 &size, float progress,
                           const glm::vec4 &color,
                           const glm::mat4 &projection) {
  progress = std::max(progress, 0.0f);
  progress = std::min(progress, 1.0f);

  const float cornerRadius = size.y / 2.0f;
  const float borderWidth = 1.0f;
  const glm::vec4 borderColor = m_theme.borderColor;

  glm::vec4 bgColor = color * 0.3f;
  bgColor.a = color.a;
  renderer->DrawRoundedPanel(pos, size, bgColor, cornerRadius, borderWidth,
                             borderColor, projection);

  if (progress > 0.0f) {
    glm::vec2 fillSize = {size.x * progress, size.y};
    float fillCornerRadius = std::min(cornerRadius, fillSize.x / 2.0f);
    renderer->DrawRoundedPanel(pos, fillSize, color, fillCornerRadius, 0.0f,
                               {0, 0, 0, 0}, projection);
  }
}

glm::vec2 UI::MeasureText(const std::string &text, float scale) {
  // Simple estimation - you'd want to implement proper text measurement
  return glm::vec2(text.length() * 12.0f * scale, 20.0f * scale);
}