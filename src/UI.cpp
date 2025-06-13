#include "UI.h"
#include "Icons.h"
#include "Tetromino.h"
#include <algorithm>
#include <cmath>
#include <string>

UI::UI() = default;
UI::~UI() = default;

bool UI::Initialize(TextRenderer *textRenderer) {
  bool success = true;
  if (!textRenderer->HasFont("Default")) {
    success &= textRenderer->LoadFont("Default",
                                      "data/fonts/JetBrainsMono-SemiBold.ttf",
                                      FontType::REGULAR, 20);
  }
  if (!textRenderer->HasFont("FontAwesome")) {
    success &= textRenderer->LoadFont("FontAwesome",
                                      "data/fonts/fontawesome/fa-solid-900.ttf",
                                      FontType::ICON, 18);
  }
  if (!textRenderer->HasFont("Title")) {
    success &=
        textRenderer->LoadFont("Title", "data/fonts/JetBrainsMono-SemiBold.ttf",
                               FontType::REGULAR, 32);
  }

  if (success) {
    textRenderer->BuildAtlas();
  }

  return success;
}

void UI::Update(float deltaTime) {
  m_anim.pulseTime += deltaTime * 2.0f;
  if (m_anim.scoreAnimTime > 0.0f) {
    m_anim.scoreAnimTime -= deltaTime * 1.5f;
    m_anim.scoreAnimTime = std::max(m_anim.scoreAnimTime, 0.0f);
  }
  if (m_anim.levelAnimTime > 0.0f) {
    m_anim.levelAnimTime -= deltaTime * 1.5f;
    m_anim.levelAnimTime = std::max(m_anim.levelAnimTime, 0.0f);
  }
  if (m_anim.lineClearAnimTime > 0.0f) {
    m_anim.lineClearAnimTime -= deltaTime * 2.0f;
    m_anim.lineClearAnimTime = std::max(m_anim.lineClearAnimTime, 0.0f);
  }
  if (m_anim.gameOverAnimTime > 0.0f) {
    m_anim.gameOverAnimTime -= deltaTime;
    m_anim.gameOverAnimTime = std::max(m_anim.gameOverAnimTime, 0.0f);
  }
}

void UI::Render(Renderer *renderer, TextRenderer *textRenderer,
                const TetrisGame &game, const glm::mat4 &projection,
                float framebufferWidth, float framebufferHeight) {
  if (renderer == nullptr || textRenderer == nullptr) {
    return;
  }

  if (!m_layout) {
    OnResize(framebufferWidth, framebufferHeight);
  }

  if (game.GetScore() > m_anim.lastScore) {
    TriggerScoreAnimation();
  }
  if (game.GetLevel() > m_anim.lastLevel) {
    TriggerLevelUpAnimation();
  }
  if (game.GetLinesCleared() > m_anim.lastLines) {
    TriggerLineClearAnimation(game.GetLinesCleared() - m_anim.lastLines);
  }
  if (game.IsGameOver() && !m_anim.wasGameOver) {
    m_anim.gameOverAnimTime = 1.0f;
  }

  m_anim.lastScore = game.GetScore();
  m_anim.lastLevel = game.GetLevel();
  m_anim.lastLines = game.GetLinesCleared();
  m_anim.wasGameOver = game.IsGameOver();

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

void UI::RenderStatsPanel(Renderer *renderer, TextRenderer *textRenderer,
                          const TetrisGame &game, const glm::mat4 &projection) {
  RenderPanel(renderer, m_layout->statsPanel, projection);

  const float padding = m_theme.padding;
  const float lineHeight = 32.0f;
  float iconX = m_layout->statsPanel.position.x + padding;
  float textX = m_layout->statsPanel.position.x + m_theme.padding + 32.0f;
  float currentY = m_layout->statsPanel.position.y +
                   m_layout->statsPanel.size.y - m_theme.padding - 24.0f;

  glm::vec4 scoreColor = m_theme.primaryText;
  float scoreScale = 1.0f;
  if (m_anim.scoreAnimTime > 0.0f) {
    float t = 1.0f - (m_anim.scoreAnimTime / 0.5f);
    scoreScale = 1.0f + EaseOutElastic(t) * 0.3f;
    scoreColor = LerpColor(m_theme.accentColor, m_theme.primaryText, t);
  }
  textRenderer->RenderIcon(projection, ICON_FA_TROPHY, iconX, currentY, 1.0f,
                           m_theme.accentColor);
  std::string scoreText = std::to_string(game.GetScore());
  textRenderer->RenderText("Default", projection, scoreText, textX, currentY,
                           scoreScale, scoreColor);
  currentY -= lineHeight;

  glm::vec4 levelColor = m_theme.primaryText;
  float levelScale = 1.0f;
  if (m_anim.levelAnimTime > 0.0f) {
    float t = 1.0f - (m_anim.levelAnimTime / 0.5f);
    levelScale = 1.0f + EaseOutBounce(t) * 0.2f;
    levelColor = LerpColor(m_theme.successColor, m_theme.primaryText, t);
  }
  textRenderer->RenderIcon(projection, ICON_FA_LAYER_GROUP, iconX, currentY,
                           1.0f, m_theme.accentColor);
  std::string levelText = std::to_string(game.GetLevel());
  textRenderer->RenderText("Default", projection, levelText, textX, currentY,
                           levelScale, levelColor);
  currentY -= lineHeight;

  glm::vec4 linesColor = m_theme.primaryText;
  if (m_anim.lineClearAnimTime > 0.0f) {
    float t = m_anim.lineClearAnimTime / 0.3f;
    linesColor = LerpColor(m_theme.primaryText, m_theme.warningColor, t);
  }
  textRenderer->RenderIcon(projection, ICON_FA_BARS, iconX, currentY, 1.0f,
                           m_theme.accentColor);
  std::string linesText = std::to_string(game.GetLinesCleared());
  textRenderer->RenderText("Default", projection, linesText, textX, currentY,
                           1.0f, linesColor);
  currentY -= lineHeight;

  float progress = (game.GetLinesCleared() % 10) / 10.0f;
  glm::vec2 progressPos(iconX, currentY - 8.0f);
  glm::vec2 progressSize(m_layout->statsPanel.size.x - (2 * padding), 6.0f);
  RenderProgressBar(renderer, progressPos, progressSize, progress,
                    m_theme.accentColor, m_theme.borderColor, projection);
}

void UI::RenderNextPiecePanel(Renderer *renderer, TextRenderer *textRenderer,
                              const TetrisGame &game,
                              const glm::mat4 &projection) {
  RenderPanel(renderer, m_layout->nextPiecePanel, projection);

  float titleX = m_layout->nextPiecePanel.position.x + m_theme.padding;
  float titleY = m_layout->nextPiecePanel.position.y +
                 m_layout->nextPiecePanel.size.y - m_theme.padding - 20.0f;

  textRenderer->RenderText("Default", projection, "NEXT", titleX, titleY, 1.0f,
                           m_theme.secondaryText);

  Tetromino nextPiece = game.GetNextPiece();
  auto color = TetrisCell::GetColor(nextPiece.GetColor());
  const float blockSize = game.GetCell().GetSize() * 0.8f;

  Tetromino previewPiece(nextPiece.GetType(), 0, 0);
  std::array<Position, Tetromino::BLOCKS_PER_PIECE> localPositions;
  previewPiece.FillBlockPositions(localPositions);

  float minX = 5;
  float maxX = -5;
  float minY = 5;
  float maxY = -5;
  for (const auto &pos : localPositions) {
    minX = std::min(minX, (float)pos.x);
    maxX = std::max(maxX, (float)pos.x);
    minY = std::min(minY, (float)pos.y);
    maxY = std::max(maxY, (float)pos.y);
  }
  float pieceWidthInBlocks = maxX - minX + 1;
  float pieceHeightInBlocks = maxY - minY + 1;

  glm::vec2 panelCenter =
      m_layout->nextPiecePanel.position + m_layout->nextPiecePanel.size * 0.5f;

  panelCenter.y -= 25.0f;

  float centeringOriginX =
      panelCenter.x - (pieceWidthInBlocks * blockSize / 2.0f);
  float centeringOriginY =
      panelCenter.y + (pieceHeightInBlocks * blockSize / 2.0f);

  for (const auto &localPos : localPositions) {
    float mainSize = blockSize * 0.9f;
    glm::vec2 drawPos = {
        centeringOriginX + (((float)localPos.x - minX) * blockSize),
        centeringOriginY - (((float)localPos.y - minY) * blockSize) -
            (mainSize * 0.5f)};

    renderer->DrawQuad(drawPos, {mainSize, mainSize}, color, projection);

    float highlightSize = mainSize / 7.0f;
    float alpha = color.a * 2.0f;
    glm::vec4 highlightColor = glm::vec4(1.0f, 1.0f, 1.0f, alpha);
    glm::vec2 blockCenter = drawPos + glm::vec2(mainSize * 0.5f);

    renderer->DrawQuad(blockCenter - glm::vec2(highlightSize * 3.5f),
                       {highlightSize, highlightSize}, highlightColor,
                       projection);
    renderer->DrawQuad(
        blockCenter - glm::vec2(highlightSize * 2.5f, highlightSize * 2.5f),
        {highlightSize, highlightSize}, highlightColor, projection);
    renderer->DrawQuad(
        blockCenter - glm::vec2(highlightSize * 2.5f, highlightSize * 1.5f),
        {highlightSize, highlightSize}, highlightColor, projection);
    renderer->DrawQuad(
        blockCenter - glm::vec2(highlightSize * 1.5f, highlightSize * 2.5f),
        {highlightSize, highlightSize}, highlightColor, projection);
  }
}

void UI::RenderControlsPanel(Renderer *renderer, TextRenderer *textRenderer,
                             const glm::mat4 &projection) {
  RenderPanel(renderer, m_layout->controlsPanel, projection);
  const float padding = m_theme.padding;
  const float lineHeight = 22.0f;
  float currentY = m_layout->controlsPanel.position.y +
                   m_layout->controlsPanel.size.y - padding - 18.0f;
  float textX = m_layout->controlsPanel.position.x + padding;

  textRenderer->RenderText("Default", projection, "CONTROLS", textX, currentY,
                           0.9f, m_theme.secondaryText);
  currentY -= lineHeight + 4.0f;

  struct Control {
    std::string key, action;
  };
  std::vector<Control> controls = {{"A/D", "Move"},
                                   {"S", "Soft Drop"},
                                   {"W/Q", "Rotate"},
                                   {"SPACE", "Hard Drop"},
                                   {"R", "Restart"}};
  for (const auto &control : controls) {
    textRenderer->RenderText("Default", projection, control.key, textX,
                             currentY, 0.7f, m_theme.accentColor);
    textRenderer->RenderText("Default", projection, control.action,
                             textX + 65.0f, currentY, 0.7f,
                             m_theme.secondaryText);
    currentY -= lineHeight;
  }
}

void UI::RenderGameOverPanel(Renderer *renderer, TextRenderer *textRenderer,
                             const TetrisGame &game,
                             const glm::mat4 &projection) {
  float alpha = 1.0f;
  float scale = 1.0f;
  if (m_anim.gameOverAnimTime > 0.0f) {
    float t = 1.0f - m_anim.gameOverAnimTime;
    alpha = EaseInOutCubic(t);
    scale = 0.8f + EaseOutBounce(t) * 0.2f;
  }
  UIPanel gameOverPanel = m_layout->gameOverPanel;

  glm::vec4 scrimColor = {0.0f, 0.0f, 0.0f, 0.5f * alpha};
  renderer->DrawQuad({0, 0}, {800, 1200}, scrimColor, projection);

  gameOverPanel.color.a *= alpha;
  RenderPanel(renderer, gameOverPanel, projection);

  std::string gameOverText = "GAME OVER";
  glm::vec2 textSize = textRenderer->MeasureText("Title", gameOverText, 1.5f);
  glm::vec2 textPos =
      gameOverPanel.position + (gameOverPanel.size - textSize) * 0.5f;
  textPos.y += 40.0f;
  glm::vec4 gameOverColor = m_theme.dangerColor;
  gameOverColor.a *= alpha;
  textRenderer->RenderText("Title", projection, gameOverText, textPos.x,
                           textPos.y, 1.5f * scale, gameOverColor);

  std::string finalScoreText =
      "Final Score: " + std::to_string(game.GetScore());
  glm::vec2 scoreSize =
      textRenderer->MeasureText("Default", finalScoreText, 1.0f);
  glm::vec2 scorePos =
      gameOverPanel.position + (gameOverPanel.size - scoreSize) * 0.5f;
  scorePos.y -= 10.0f;
  glm::vec4 finalScoreColor = m_theme.primaryText;
  finalScoreColor.a *= alpha;
  textRenderer->RenderText("Default", projection, finalScoreText, scorePos.x,
                           scorePos.y, 1.0f, finalScoreColor);

  std::string restartText = "Press 'R' to Restart";
  glm::vec2 restartSize =
      textRenderer->MeasureText("Default", restartText, 0.8f);
  glm::vec2 restartPos =
      gameOverPanel.position + (gameOverPanel.size - restartSize) * 0.5f;
  restartPos.y -= 50.0f;
  glm::vec4 restartColor = m_theme.secondaryText;
  restartColor.a *= alpha * (0.8f + 0.2f * std::sin(m_anim.pulseTime * 3.0f));
  textRenderer->RenderText("Default", projection, restartText, restartPos.x,
                           restartPos.y, 0.8f, restartColor);
}

void UI::TriggerScoreAnimation() { m_anim.scoreAnimTime = 0.5f; }
void UI::TriggerLevelUpAnimation() { m_anim.levelAnimTime = 0.5f; }
void UI::TriggerLineClearAnimation(int /*linesCleared*/) {
  m_anim.lineClearAnimTime = 0.3f;
}

float UI::EaseOutElastic(float t) {
  if (t == 0.0f || t == 1.0f) {
    return t;
  }
  return (pow(2.0f, -10.0f * t) *
          sin((t * 10.0f - 0.75f) * (2.0f * M_PI) / 3.0f)) +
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
                  : 1.0f - (pow((-2.0f * t) + 2.0f, 3.0f) / 2.0f);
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
                    {0.12f, 0.12f, 0.18f, 0.85f}) {}

void UI::Layout::Update(float screenWidth, float screenHeight) {
  statsPanel.position = {20.0f, screenHeight - 200.0f};
  nextPiecePanel.position = {screenWidth - 160.0f, screenHeight - 170.0f};
  gameOverPanel.position = {(screenWidth * 0.5f) - 200.0f,
                            (screenHeight * 0.5f) - 100.0f};
  controlsPanel.position = {20.0f, 20.0f};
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
  progress = std::max(0.0f, std::min(progress, 1.0f));
  const float cornerRadius = size.y / 2.0f;
  glm::vec4 bgColor = color * 0.3f;
  bgColor.a = color.a;
  renderer->DrawRoundedPanel(pos, size, bgColor, cornerRadius, 1.0f,
                             borderColor, projection);

  if (progress > 0.0f) {
    glm::vec2 fillSize = {size.x * progress, size.y};
    renderer->DrawRoundedPanel(pos, fillSize, color,
                               std::min(cornerRadius, fillSize.x / 2.f), 0.0f,
                               {0, 0, 0, 0}, projection);
  }
}