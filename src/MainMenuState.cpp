// MainMenuState.cpp

#include "MainMenuState.h"
#include "Application.h"
#include "GameStateManager.h"
#include "GameplayState.h"
#include "Renderer.h"
#include "TextRenderer.h"
#include <iostream>

void MainMenuState::OnEnter(Application *app) {
  m_app = app;
  TextRenderer *textRenderer = app->GetTextRenderer();

  if (!textRenderer->HasFont("Title")) {
    textRenderer->LoadFont("Title", "data/fonts/JetBrainsMono-SemiBold.ttf",
                           FontType::REGULAR, 64);
  }
  if (!textRenderer->HasFont("Default")) {
    textRenderer->LoadFont("Default", "data/fonts/JetBrainsMono-SemiBold.ttf",
                           FontType::REGULAR, 20);
  }

  auto dims = app->GetFramebufferDimensions();
  RecalculateLayout(dims.x, dims.y);
}

void MainMenuState::OnExit() {
  std::cout << "Exiting Main Menu State" << std::endl;
}

void MainMenuState::HandleInput(Application *app) {
  if (app->IsKeyJustPressed(GLFW_KEY_DOWN) ||
      app->IsKeyJustPressed(GLFW_KEY_S)) {
    if (!m_buttons.empty()) {
      m_selectedButton = (m_selectedButton + 1) % m_buttons.size();
    }
  }
  if (app->IsKeyJustPressed(GLFW_KEY_UP) || app->IsKeyJustPressed(GLFW_KEY_W)) {
    if (!m_buttons.empty()) {
      m_selectedButton =
          (m_selectedButton - 1 + m_buttons.size()) % m_buttons.size();
    }
  }

  if (app->IsKeyJustPressed(GLFW_KEY_ENTER) ||
      app->IsKeyJustPressed(GLFW_KEY_SPACE)) {
    if (m_selectedButton >= 0 &&
        static_cast<size_t>(m_selectedButton) < m_buttons.size()) {
      m_buttons[m_selectedButton].onClick();
      return;
    }
  }

  glm::vec2 mousePos = app->GetMousePosition();
  glm::vec2 windowSize = app->GetWindowDimensions();
  glm::vec2 fbSize = app->GetFramebufferDimensions();

  if (windowSize.x > 0.0f) {
    mousePos.x *= (fbSize.x / windowSize.x);
  }
  if (windowSize.y > 0.0f) {
    mousePos.y *= (fbSize.y / windowSize.y);
  }
  mousePos.y = fbSize.y - mousePos.y;

  for (size_t i = 0; i < m_buttons.size(); ++i) {
    const auto &button = m_buttons[i];
    if (mousePos.x >= button.position.x &&
        mousePos.x <= button.position.x + button.size.x &&
        mousePos.y >= button.position.y &&
        mousePos.y <= button.position.y + button.size.y) {

      m_selectedButton = static_cast<int>(i);

      if (app->IsMouseButtonJustPressed(GLFW_MOUSE_BUTTON_LEFT)) {
        button.onClick();
        break;
      }
    }
  }
}

void MainMenuState::Update([[maybe_unused]] Application *app, float deltaTime) {
  m_titlePulse += deltaTime * 2.5f;
}

void MainMenuState::Render(Application *app, Renderer *renderer) {
  auto fbSize = app->GetFramebufferDimensions();
  glm::mat4 projection = glm::ortho(0.0f, fbSize.x, 0.0f, fbSize.y);
  TextRenderer *textRenderer = app->GetTextRenderer();

  float titleScale = 1.0f + (0.05f * sin(m_titlePulse));
  std::string title = "T E T R I S";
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
      glm::vec2(buttonWidth, buttonHeight),
      []() { std::cout << "Settings clicked! (State not implemented)\n"; });

  m_buttons.emplace_back(
      "Exit",
      glm::vec2(buttonStartX, startY - (2 * (buttonHeight + buttonSpacing))),
      glm::vec2(buttonWidth, buttonHeight), [this]() { m_app->Quit(); });

  if (m_selectedButton >= static_cast<int>(m_buttons.size())) {
    m_selectedButton = 0;
  }
}