// MainMenuState.cpp

#include "MainMenuState.h"
#include "Application.h"
#include "GameStateManager.h"
#include "GameplayState.h"

#include "RenderUtils.h"
#include "Renderer.h"
#include "SettingsState.h"
#include "TextRenderer.h"
#include <print>

void MainMenuState::OnEnter(Application *app) {
  m_app = app;
  auto dims = app->GetFramebufferDimensions();
  RecalculateLayout(dims.x, dims.y);
}

void MainMenuState::OnExit() { std::println("Exiting Main Menu State"); }

void MainMenuState::HandleInput(Application *app) {
  auto dims = app->GetFramebufferDimensions();
  auto winDims = app->GetWindowDimensions();
  app->GetInputManager()->HandleMenuNavigation(m_buttons, m_selectedButton,
                                               winDims, dims);
}

void MainMenuState::Update([[maybe_unused]] Application *app, float deltaTime) {
  m_titlePulse += deltaTime * 2.5f;
}

void MainMenuState::Render(Application *app, Renderer *renderer) {
  auto fbSize = app->GetFramebufferDimensions();
  glm::mat4 projection = RenderUtils::CreateUIProjection(fbSize);
  TextRenderer *textRenderer = app->GetTextRenderer();

  float titleScale = 1.0f + (0.05f * sin(m_titlePulse));
  std::string title = "TETRIS";
  glm::vec2 textSize = textRenderer->MeasureText("Title", title, titleScale);
  glm::vec2 textPos = {(fbSize.x - textSize.x) / 2.0f, fbSize.y * 0.75f};
  textRenderer->RenderText("Title", projection, title, textPos.x, textPos.y,
                           titleScale, glm::vec4(1.0f));

  for (size_t i = 0; i < m_buttons.size(); ++i) {
    bool isSelected = (static_cast<int>(i) == m_selectedButton);
    m_buttons[i].Render(renderer, textRenderer, projection, isSelected);
  }
}

void MainMenuState::OnResize(int newWidth, int newHeight) {
  RecalculateLayout(static_cast<float>(newWidth),
                    static_cast<float>(newHeight));
}

void MainMenuState::RecalculateLayout(float screenWidth, float screenHeight) {
  float centerX = screenWidth / 2.0f;
  float buttonWidth = 200.0f;
  float buttonHeight = 50.0f;
  float buttonSpacing = 10.0f;
  float buttonStartX = centerX - (buttonWidth / 2.0f);
  float startY = screenHeight * 0.45f;

  m_buttons.clear();
  m_buttons.emplace_back("Play Game", glm::vec2(buttonStartX, startY),
                         glm::vec2(buttonWidth, buttonHeight), [this]() {
                           m_app->GetStateManager()->ChangeState(
                               std::make_unique<GameplayState>());
                         });

  m_buttons.emplace_back(
      "Settings",
      glm::vec2(buttonStartX, startY - buttonHeight - buttonSpacing),
      glm::vec2(buttonWidth, buttonHeight), [this]() {
        m_app->GetStateManager()->PushState(std::make_unique<SettingsState>());
      });

  m_buttons.emplace_back(
      "Exit",
      glm::vec2(buttonStartX, startY - (2 * (buttonHeight + buttonSpacing))),
      glm::vec2(buttonWidth, buttonHeight),
      [this]() { m_app->ToggleExitPrompt(); });

  if (m_selectedButton >= static_cast<int>(m_buttons.size())) {
    m_selectedButton = 0;
  }
}