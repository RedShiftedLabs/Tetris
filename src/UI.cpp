#include "UI.h"
#include "Icons.h"
#include "Tetromino.h"
#include <algorithm>
#include <cmath>
#include <string>

UI::UI() = default;
UI::~UI() = default;

bool UI::Initialize(TextRenderer *textRenderer) {
  if (textRenderer == nullptr) {
    return false;
  }

  bool success = true;

  struct FontConfig {
    const char *name;
    const char *path;
    FontType type;
    int size;
  };

  const FontConfig fonts[] = {
      {"Default", "data/fonts/JetBrainsMono-SemiBold.ttf", FontType::REGULAR,
       20},
      {"FontAwesome", "data/fonts/fontawesome/fa-solid-900.ttf", FontType::ICON,
       18},
      {"Title", "data/fonts/JetBrainsMono-SemiBold.ttf", FontType::REGULAR,
       32}};

  for (const auto &font : fonts) {
    if (!textRenderer->HasFont(font.name)) {
      success &=
          textRenderer->LoadFont(font.name, font.path, font.type, font.size);
    }
  }

  if (success) {
    textRenderer->BuildAtlas();
  }

  return success;
}

void UI::Update(float deltaTime, const TetrisGame &game) {
  constexpr float ANIM_SPEED = 1.5f;
  constexpr float LINE_CLEAR_SPEED = 2.0f;
  constexpr float GAME_OVER_SPEED = 1.0f;

  deltaTime = std::clamp(deltaTime, 0.0f, 0.1f);
  m_anim.pulseTime += deltaTime;
  if (m_anim.pulseTime > 100.0f) {
    m_anim.pulseTime =
        std::fmod(m_anim.pulseTime, static_cast<float>(2.0 * M_PI));
  }

  auto updateAnimation = [&](float &animTime, float speed) {
    if (animTime > 0.0f) {
      animTime -= deltaTime * speed;
      animTime = std::max(0.0f, animTime);
    }
  };

  UpdateAnimationStates(game);

  updateAnimation(m_anim.scoreAnimTime, ANIM_SPEED);
  updateAnimation(m_anim.levelAnimTime, ANIM_SPEED);
  updateAnimation(m_anim.lineClearAnimTime, LINE_CLEAR_SPEED);
  updateAnimation(m_anim.gameOverAnimTime, GAME_OVER_SPEED);
}

void UI::Render(Renderer *renderer, TextRenderer *textRenderer,
                const TetrisGame &game, const glm::mat4 &projection,
                float framebufferWidth, float framebufferHeight) {
  if ((renderer == nullptr) || (textRenderer == nullptr)) {
    return;
  }

  constexpr float RESIZE_EPSILON = 1.0f;
  if (!m_layout ||
      std::abs(m_layout->lastWidth - framebufferWidth) > RESIZE_EPSILON ||
      std::abs(m_layout->lastHeight - framebufferHeight) > RESIZE_EPSILON) {
    OnResize(framebufferWidth, framebufferHeight);
  }

  // Render UI components
  RenderStatsPanel(renderer, textRenderer, game, projection);
  RenderNextPiecePanel(renderer, textRenderer, game, projection);
  RenderControlsPanel(renderer, textRenderer, projection);

  if (game.IsGameOver()) {
    RenderGameOverPanel(renderer, textRenderer, game, projection);
  }
}

void UI::OnResize(float newWidth, float newHeight) {
  if (!m_layout) {
    m_layout = std::make_unique<Layout>(newWidth, newHeight);
  } else {
    m_layout->Update(newWidth, newHeight);
  }
}

void UI::Reset() { m_anim = AnimationState{}; }

void UI::UpdateAnimationStates(const TetrisGame &game) {
  // Check for score increase
  if (game.GetScore() > m_anim.lastScore) {
    TriggerScoreAnimation();
  }

  // Check for level increase
  if (game.GetLevel() > m_anim.lastLevel) {
    TriggerLevelUpAnimation();
  }

  // Check for lines cleared
  if (game.GetLinesCleared() > m_anim.lastLines) {
    TriggerLineClearAnimation(game.GetLinesCleared() - m_anim.lastLines);
  }

  // Check for game over state
  if (game.IsGameOver() && !m_anim.wasGameOver) {
    m_anim.gameOverAnimTime = 1.0f;
  }

  // Update last known states
  m_anim.lastScore = game.GetScore();
  m_anim.lastLevel = game.GetLevel();
  m_anim.lastLines = game.GetLinesCleared();
  m_anim.wasGameOver = game.IsGameOver();
}

void UI::RenderStatsPanel(Renderer *renderer, TextRenderer *textRenderer,
                          const TetrisGame &game, const glm::mat4 &projection) {
  RenderPanel(renderer, m_layout->statsPanel, projection);

  const float padding = m_theme.padding;
  const float lineHeight = 32.0f;
  const float iconSize = 24.0f;
  const float iconX = m_layout->statsPanel.position.x + padding;
  const float textX = iconX + iconSize + 8.0f;
  float currentY = m_layout->statsPanel.position.y +
                   m_layout->statsPanel.size.y - padding - iconSize;

  // Score display with animation
  RenderStatLine(textRenderer, projection, ICON_FA_TROPHY,
                 std::to_string(game.GetScore()), iconX, textX, currentY,
                 GetAnimatedScoreProperties());
  currentY -= lineHeight;

  // Level display with animation
  RenderStatLine(textRenderer, projection, ICON_FA_LAYER_GROUP,
                 std::to_string(game.GetLevel()), iconX, textX, currentY,
                 GetAnimatedLevelProperties());
  currentY -= lineHeight;

  // Lines cleared display
  RenderStatLine(textRenderer, projection, ICON_FA_BARS,
                 std::to_string(game.GetLinesCleared()), iconX, textX, currentY,
                 GetAnimatedLinesProperties());
  currentY -= lineHeight;

  // Progress bar for next level
  RenderLevelProgressBar(renderer, game, iconX, currentY - 8.0f, projection);
}

void UI::RenderStatLine(TextRenderer *textRenderer, const glm::mat4 &projection,
                        const char *icon, const std::string &text, float iconX,
                        float textX, float y,
                        const StatProperties &props) const {
  textRenderer->RenderIcon(projection, icon, iconX, y, 1.0f,
                           m_theme.accentColor);
  textRenderer->RenderText("Default", projection, text, textX, y, props.scale,
                           props.color);
}

UI::StatProperties UI::GetAnimatedScoreProperties() const {
  StatProperties props{m_theme.primaryText, 1.0f};

  if (m_anim.scoreAnimTime > 0.0f) {
    const float t = 1.0f - (m_anim.scoreAnimTime / 0.5f);
    props.scale = 1.0f + EaseOutElastic(t) * 0.3f;
    props.color = LerpColor(m_theme.accentColor, m_theme.primaryText, t);
  }

  return props;
}

UI::StatProperties UI::GetAnimatedLevelProperties() const {
  StatProperties props{m_theme.primaryText, 1.0f};

  if (m_anim.levelAnimTime > 0.0f) {
    const float t = 1.0f - (m_anim.levelAnimTime / 0.5f);
    props.scale = 1.0f + EaseOutBounce(t) * 0.2f;
    props.color = LerpColor(m_theme.successColor, m_theme.primaryText, t);
  }

  return props;
}

UI::StatProperties UI::GetAnimatedLinesProperties() const {
  StatProperties props{m_theme.primaryText, 1.0f};

  if (m_anim.lineClearAnimTime > 0.0f) {
    const float t = m_anim.lineClearAnimTime / 0.3f;
    props.color = LerpColor(m_theme.primaryText, m_theme.warningColor, t);
  }

  return props;
}

void UI::RenderLevelProgressBar(Renderer *renderer, const TetrisGame &game,
                                float x, float y, const glm::mat4 &projection) {
  const int linesForLevel = std::max(0, game.GetLinesCleared() % 10);
  const float progress = static_cast<float>(linesForLevel) / 10.0f;
  const float clampedProgress = std::clamp(progress, 0.0f, 1.0f);

  const glm::vec2 progressPos(x, y);
  const glm::vec2 progressSize(
      m_layout->statsPanel.size.x - (2 * m_theme.padding), 6.0f);

  RenderProgressBar(renderer, progressPos, progressSize, clampedProgress,
                    m_theme.accentColor, m_theme.borderColor, projection);
}

void UI::RenderNextPiecePanel(Renderer *renderer, TextRenderer *textRenderer,
                              const TetrisGame &game,
                              const glm::mat4 &projection) {
  RenderPanel(renderer, m_layout->nextPiecePanel, projection);

  const float titleX = m_layout->nextPiecePanel.position.x + m_theme.padding;
  const float titleY = m_layout->nextPiecePanel.position.y +
                       m_layout->nextPiecePanel.size.y - m_theme.padding -
                       20.0f;

  textRenderer->RenderText("Default", projection, "NEXT", titleX, titleY, 1.0f,
                           m_theme.secondaryText);

  RenderNextPiecePreview(renderer, game, projection);
}

void UI::RenderNextPiecePreview(Renderer *renderer, const TetrisGame &game,
                                const glm::mat4 &projection) {
  const Tetromino nextPiece = game.GetNextPiece();
  const auto color = TetrisCell::GetColor(nextPiece.GetColor());
  const float blockSize = game.GetCell().GetSize() * 0.8f;

  const Tetromino previewPiece(nextPiece.GetType(), 0, 0);
  std::array<Position, Tetromino::BLOCKS_PER_PIECE> localPositions;
  previewPiece.FillBlockPositions(localPositions);
  const auto bounds = CalculatePieceBounds(localPositions);

  const glm::vec2 panelCenter =
      m_layout->nextPiecePanel.position + m_layout->nextPiecePanel.size * 0.5f;
  const glm::vec2 adjustedCenter = {panelCenter.x, panelCenter.y - 25.0f};

  const float centeringOriginX =
      adjustedCenter.x - (bounds.width * blockSize / 2.0f);
  const float centeringOriginY =
      adjustedCenter.y + (bounds.height * blockSize / 2.0f);

  for (const auto &localPos : localPositions) {
    RenderPreviewBlock(renderer, localPos, bounds, centeringOriginX,
                       centeringOriginY, blockSize, color, projection);
  }
}

UI::PieceBounds UI::CalculatePieceBounds(
    const std::array<Position, Tetromino::BLOCKS_PER_PIECE> &positions) {
  if (positions.empty()) {
    return PieceBounds{0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f};
  }

  PieceBounds bounds{
      static_cast<float>(positions[0].x), static_cast<float>(positions[0].x),
      static_cast<float>(positions[0].y), static_cast<float>(positions[0].y)};

  for (size_t i = 1; i < positions.size(); ++i) {
    const auto &pos = positions[i];
    bounds.minX = std::min(bounds.minX, static_cast<float>(pos.x));
    bounds.maxX = std::max(bounds.maxX, static_cast<float>(pos.x));
    bounds.minY = std::min(bounds.minY, static_cast<float>(pos.y));
    bounds.maxY = std::max(bounds.maxY, static_cast<float>(pos.y));
  }

  bounds.width = bounds.maxX - bounds.minX + 1.0f;
  bounds.height = bounds.maxY - bounds.minY + 1.0f;

  return bounds;
}

void UI::RenderPreviewBlock(Renderer *renderer, const Position &localPos,
                            const PieceBounds &bounds, float centeringOriginX,
                            float centeringOriginY, float blockSize,
                            const glm::vec4 &color,
                            const glm::mat4 &projection) {
  const float mainSize = blockSize * 0.9f;
  const glm::vec2 drawPos = {
      centeringOriginX +
          ((static_cast<float>(localPos.x) - bounds.minX) * blockSize),
      centeringOriginY -
          ((static_cast<float>(localPos.y) - bounds.minY) * blockSize) -
          (mainSize * 0.5f)};

  renderer->DrawQuad(drawPos, {mainSize, mainSize}, color, projection);

  RenderBlockHighlight(renderer, drawPos, mainSize, color, projection);
}

void UI::RenderBlockHighlight(Renderer *renderer, const glm::vec2 &drawPos,
                              float mainSize, const glm::vec4 &color,
                              const glm::mat4 &projection) {
  const float highlightSize = mainSize / 7.0f;
  const float alpha = std::min(color.a * 2.0f, 1.0f);
  const glm::vec4 highlightColor = {1.0f, 1.0f, 1.0f, alpha};
  const glm::vec2 blockCenter = drawPos + glm::vec2(mainSize * 0.5f);

  const std::array<glm::vec2, 4> highlightOffsets = {
      {{-highlightSize * 3.5f, 0.0f},
       {-highlightSize * 2.5f, -highlightSize},
       {-highlightSize * 2.5f, -highlightSize * 0.5f},
       {-highlightSize * 1.5f, -highlightSize * 1.5f}}};

  for (const auto &offset : highlightOffsets) {
    renderer->DrawQuad(blockCenter + offset, {highlightSize, highlightSize},
                       highlightColor, projection);
  }
}

void UI::RenderControlsPanel(Renderer *renderer, TextRenderer *textRenderer,
                             const glm::mat4 &projection) {
  RenderPanel(renderer, m_layout->controlsPanel, projection);

  const float padding = m_theme.padding;
  const float lineHeight = 22.0f;
  float currentY = m_layout->controlsPanel.position.y +
                   m_layout->controlsPanel.size.y - padding - 18.0f;
  const float textX = m_layout->controlsPanel.position.x + padding;

  textRenderer->RenderText("Default", projection, "CONTROLS", textX, currentY,
                           0.9f, m_theme.secondaryText);
  currentY -= lineHeight + 4.0f;

  const std::array<std::pair<std::string, std::string>, 5> controls = {
      {{"A/D", "Move"},
       {"S", "Soft Drop"},
       {"W/Q", "Rotate"},
       {"SPACE", "Hard Drop"},
       {"R", "Restart"}}};

  for (const auto &[key, action] : controls) {
    textRenderer->RenderText("Default", projection, key, textX, currentY, 0.7f,
                             m_theme.accentColor);
    textRenderer->RenderText("Default", projection, action, textX + 65.0f,
                             currentY, 0.7f, m_theme.secondaryText);
    currentY -= lineHeight;
  }
}

void UI::RenderGameOverPanel(Renderer *renderer, TextRenderer *textRenderer,
                             const TetrisGame &game,
                             const glm::mat4 &projection) {
  const auto [alpha, scale] = GetGameOverAnimationValues();

  const glm::vec4 scrimColor = {0.0f, 0.0f, 0.0f, 0.5f * alpha};
  renderer->DrawQuad({0, 0}, {800, 1200}, scrimColor, projection);

  UIPanel gameOverPanel = m_layout->gameOverPanel;
  glm::vec4 adjustedColor = gameOverPanel.color;
  adjustedColor.a = std::clamp(adjustedColor.a * alpha, 0.0f, 1.0f);
  gameOverPanel.color = adjustedColor;
  RenderPanel(renderer, gameOverPanel, projection);

  RenderGameOverText(textRenderer, gameOverPanel, alpha, scale * 0.5,
                     projection);

  RenderFinalScore(textRenderer, game, gameOverPanel, alpha, projection);

  RenderRestartInstruction(textRenderer, gameOverPanel, alpha, projection);
}

std::pair<float, float> UI::GetGameOverAnimationValues() const {
  float alpha = 1.0f;
  float scale = 1.0f;

  if (m_anim.gameOverAnimTime > 0.0f) {
    const float validAnimTime = std::clamp(m_anim.gameOverAnimTime, 0.0f, 1.0f);
    const float t = std::clamp(1.0f - validAnimTime, 0.0f, 1.0f);

    alpha = EaseInOutCubic(t);
    scale = 0.8f + EaseOutBounce(t) * 0.2f;

    alpha = std::clamp(alpha, 0.0f, 1.0f);
    scale = std::clamp(scale, 0.1f, 2.0f);
  }

  return {alpha, scale};
}

void UI::RenderGameOverText(TextRenderer *textRenderer, const UIPanel &panel,
                            float alpha, float scale,
                            const glm::mat4 &projection) const {
  const std::string gameOverText = "GAME OVER";

  if (alpha < 0.05f || scale < 0.05f) {
    return;
  }

  const float clampedScale = std::clamp(scale, 0.1f, 3.0f);
  const float finalScale = 1.5f * clampedScale;

  if (!std::isfinite(finalScale) || finalScale <= 0.0f) {
    return;
  }

  const glm::vec2 textSize =
      textRenderer->MeasureText("Title", gameOverText, finalScale);

  if (!std::isfinite(textSize.x) || !std::isfinite(textSize.y) ||
      textSize.x <= 0.0f || textSize.y <= 0.0f) {
    return;
  }

  const glm::vec2 panelCenter = panel.position + panel.size * 0.5f;
  const glm::vec2 textPos = {panelCenter.x - (textSize.x * 0.5f),
                             panelCenter.y - (textSize.y * 0.5f) + 40.0f};

  if (!std::isfinite(textPos.x) || !std::isfinite(textPos.y)) {
    return;
  }

  const float clampedAlpha = std::clamp(alpha, 0.0f, 1.0f);

  glm::vec4 gameOverColor = m_theme.dangerColor;
  gameOverColor.a = std::clamp(gameOverColor.a * clampedAlpha, 0.05f, 1.0f);

  for (int i = 0; i < 4; ++i) {
    if (!std::isfinite(gameOverColor[i]) || gameOverColor[i] < 0.0f) {
      gameOverColor[i] = (i == 0 || i == 3) ? 1.0f : 0.0f;
    }
    if (i < 3) {
      gameOverColor[i] = std::clamp(gameOverColor[i], 0.0f, 1.0f);
    }
  }
  gameOverColor.a = std::clamp(gameOverColor.a, 0.05f, 1.0f);

  if (gameOverColor.a > 0.05f && finalScale > 0.1f) {
    textRenderer->RenderText("Title", projection, gameOverText, textPos.x,
                             textPos.y, finalScale, gameOverColor);
  }
}

void UI::RenderFinalScore(TextRenderer *textRenderer, const TetrisGame &game,
                          const UIPanel &panel, float alpha,
                          const glm::mat4 &projection) const {
  const std::string finalScoreText =
      "Final Score: " + std::to_string(game.GetScore());
  const glm::vec2 scoreSize =
      textRenderer->MeasureText("Default", finalScoreText, 1.0f);
  const glm::vec2 scorePos =
      panel.position + (panel.size - scoreSize) * 0.5f - glm::vec2(0.0f, 10.0f);

  glm::vec4 finalScoreColor = m_theme.primaryText;
  finalScoreColor.a *= alpha;

  textRenderer->RenderText("Default", projection, finalScoreText, scorePos.x,
                           scorePos.y, 1.0f, finalScoreColor);
}

void UI::RenderRestartInstruction(TextRenderer *textRenderer,
                                  const UIPanel &panel, float alpha,
                                  const glm::mat4 &projection) const {
  const std::string restartText = "Press 'R' to Restart";
  const glm::vec2 restartSize =
      textRenderer->MeasureText("Default", restartText, 0.8f);
  const glm::vec2 restartPos = panel.position +
                               (panel.size - restartSize) * 0.5f -
                               glm::vec2(0.0f, 50.0f);

  const float validPulseTime =
      std::isfinite(m_anim.pulseTime) ? m_anim.pulseTime : 0.0f;
  const float pulseAlpha = 0.8f + (0.2f * std::sin(validPulseTime * 3.0f));

  glm::vec4 restartColor = m_theme.secondaryText;
  restartColor.a = std::clamp(restartColor.a * alpha * pulseAlpha, 0.0f, 1.0f);

  textRenderer->RenderText("Default", projection, restartText, restartPos.x,
                           restartPos.y, 0.8f, restartColor);
}

void UI::TriggerScoreAnimation() { m_anim.scoreAnimTime = 0.5f; }

void UI::TriggerLevelUpAnimation() { m_anim.levelAnimTime = 0.5f; }

void UI::TriggerLineClearAnimation(int /*linesCleared*/) {
  m_anim.lineClearAnimTime = 0.3f;
}

float UI::EaseOutElastic(float t) {
  t = std::clamp(t, 0.0f, 1.0f);

  if (t == 0.0f) {
    return 0.0f;
  }
  if (t == 1.0f) {
    return 1.0f;
  }

  constexpr float c4 = (2.0f * static_cast<float>(M_PI)) / 3.0f;
  return (std::pow(2.0f, -10.0f * t) * std::sin((t * 10.0f - 0.75f) * c4)) +
         1.0f;
}

float UI::EaseOutBounce(float t) {
  constexpr float n1 = 7.5625f;
  constexpr float d1 = 2.75f;

  if (t < 1.0f / d1) {
    return n1 * t * t;
  }
  if (t < 2.0f / d1) {
    t -= 1.5f / d1;
    return (n1 * t * t) + 0.75f;
  }
  if (t < 2.5f / d1) {
    t -= 2.25f / d1;
    return (n1 * t * t) + 0.9375f;
  }
  t -= 2.625f / d1;
  return (n1 * t * t) + 0.984375f;
}

float UI::EaseInOutCubic(float t) {
  return t < 0.5f ? 4.0f * t * t * t
                  : 1.0f - (std::pow((-2.0f * t) + 2.0f, 3.0f) / 2.0f);
}

glm::vec4 UI::LerpColor(const glm::vec4 &a, const glm::vec4 &b, float t) {
  return a + t * (b - a);
}

UI::Layout::Layout(float screenWidth, float screenHeight)
    : statsPanel({20.0f, screenHeight - 200.0f}, {180.0f, 180.0f},
                 {0.12f, 0.12f, 0.18f, 0.9f}),
      nextPiecePanel({screenWidth - 160.0f, screenHeight - 170.0f},
                     {140.0f, 150.0f}, {0.12f, 0.12f, 0.18f, 0.9f}),
      gameOverPanel(
          {(screenWidth * 0.5f) - 200.0f, (screenHeight * 0.5f) - 100.0f},
          {400.0f, 200.0f}, {0.1f, 0.1f, 0.15f, 0.95f}),
      controlsPanel({20.0f, 20.0f}, {180.0f, 160.0f},
                    {0.12f, 0.12f, 0.18f, 0.85f}),
      lastWidth(screenWidth), lastHeight(screenHeight) {}

void UI::Layout::Update(float screenWidth, float screenHeight) {
  statsPanel.position = {20.0f, screenHeight - 200.0f};
  nextPiecePanel.position = {screenWidth - 160.0f, screenHeight - 170.0f};
  gameOverPanel.position = {(screenWidth * 0.5f) - 200.0f,
                            (screenHeight * 0.5f) - 100.0f};
  controlsPanel.position = {20.0f, 20.0f};

  lastWidth = screenWidth;
  lastHeight = screenHeight;
}

void UI::RenderPanel(Renderer *renderer, const UIPanel &panel,
                     const glm::mat4 &projection) const {
  if (!panel.visible) {
    return;
  }

  renderer->DrawRoundedPanel(panel.position, panel.size, m_theme.panelColor,
                             m_theme.cornerRadius, m_theme.borderWidth,
                             m_theme.borderColor, projection);
}

void UI::RenderProgressBar(Renderer *renderer, const glm::vec2 &pos,
                           const glm::vec2 &size, float progress,
                           const glm::vec4 &color, const glm::vec4 &borderColor,
                           const glm::mat4 &projection) {
  progress = std::clamp(progress, 0.0f, 1.0f);
  const float cornerRadius = size.y / 2.0f;

  glm::vec4 bgColor = color * 0.3f;
  bgColor.a = color.a;
  renderer->DrawRoundedPanel(pos, size, bgColor, cornerRadius, 1.0f,
                             borderColor, projection);

  if (progress > 0.0f) {
    const glm::vec2 fillSize = {size.x * progress, size.y};
    const float fillCornerRadius = std::min(cornerRadius, fillSize.x / 2.0f);
    renderer->DrawRoundedPanel(pos, fillSize, color, fillCornerRadius, 0.0f,
                               {0, 0, 0, 0}, projection);
  }
}