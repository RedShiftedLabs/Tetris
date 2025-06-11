// src/UI.cpp

#include "UI.h"
#include "Icons.h" // For icon definitions like ICON_FA_TROPHY

// Constructor and Destructor can be empty, as unique_ptr handles cleanup
UI::UI() = default;
UI::~UI() = default;

// Move the font loading from Application::Initialize to here
bool UI::Initialize() {
  m_textRenderer = std::make_unique<TextRenderer>();
  if (!m_textRenderer->LoadFont("data/fonts/JetBrainsMono-SemiBold.ttf", 24)) {
    return false;
  }

  m_iconRenderer = std::make_unique<TextRenderer>();
  return m_iconRenderer->LoadFont("data/fonts/fontawesome/fa-solid-900.ttf",
                                  22);
}

// Move the entire contents of Application::RenderUI to here
void UI::Render(Renderer *renderer, const TetrisGame &game,
                const glm::mat4 &projection, float framebufferWidth,
                float framebufferHeight) {
  if ((renderer == nullptr) || !m_textRenderer || !m_iconRenderer) {
    return;
  }

  const float margin = 20.0f;
  const float yPosStep = 35.0f;
  const float scale = 1.0f;
  const glm::vec4 textColor(0.9f, 0.9f, 0.9f, 1.0f);
  const glm::vec4 iconColor(0.6f, 0.6f, 0.9f, 1.0f);

  float currentY = framebufferHeight - 40.0f;

  // SCORE
  m_iconRenderer->RenderText(projection, ICON_FA_TROPHY, margin, currentY,
                             scale, iconColor);
  std::string scoreText = " " + std::to_string(game.GetScore());
  m_textRenderer->RenderText(projection, scoreText, margin + 25, currentY,
                             scale, textColor);

  currentY -= yPosStep;

  // LEVEL
  m_iconRenderer->RenderText(projection, ICON_FA_LAYER_GROUP, margin, currentY,
                             scale, iconColor);
  std::string levelText = " " + std::to_string(game.GetLevel());
  m_textRenderer->RenderText(projection, levelText, margin + 25, currentY,
                             scale, textColor);

  currentY -= yPosStep;

  // LINES
  m_iconRenderer->RenderText(projection, ICON_FA_BARS, margin, currentY, scale,
                             iconColor);
  std::string linesText = " " + std::to_string(game.GetLinesCleared());
  m_textRenderer->RenderText(projection, linesText, margin + 25, currentY,
                             scale, textColor);

  // NEXT PIECE PREVIEW
  float previewBoxX = framebufferWidth - 160.0f;
  float previewBoxY = framebufferHeight - 40.0f;
  m_textRenderer->RenderText(projection, "Next", previewBoxX, previewBoxY,
                             scale, textColor);

  Tetromino nextPiece = game.GetNextPiece();
  const TetrisCell &cell = game.GetCell();
  auto color = TetrisCell::GetColor(nextPiece.GetColor());

  std::array<Position, Tetromino::BLOCKS_PER_PIECE> positions;
  nextPiece.FillBlockPositions(positions);

  for (const auto &localPos : positions) {
    float drawX = previewBoxX + 60.0f + (localPos.x * cell.GetSize());
    float drawY = previewBoxY - 80.0f -
                  (localPos.y * cell.GetSize()); // Adjust Y for Y-up
    TetrisCell::DrawAtPixel(renderer, drawX, drawY, cell.GetSize(), color);
  }

  // GAME OVER DISPLAY
  if (game.IsGameOver()) {
    const char *gameOverText = "GAME OVER";
    const char *restartText = "Press 'R' to Restart";

    float textWidth = 220; // A simple estimate
    float xPos = (framebufferWidth - textWidth) / 2.0f;
    float yPos = framebufferHeight / 2.0f;

    m_textRenderer->RenderText(projection, gameOverText, xPos, yPos + 10, 1.2f,
                               {1.0, 0.3, 0.3, 1.0});
    m_textRenderer->RenderText(projection, restartText, xPos + 10, yPos - 30,
                               0.8f, textColor);
  }
}