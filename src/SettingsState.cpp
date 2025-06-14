#include "SettingsState.h"
#include "Application.h"
#include "GameStateManager.h"
#include "Renderer.h"
#include "TextRenderer.h"
#include <iostream>

void SettingsState::OnEnter(Application *app) {
  m_app = app;
  auto dims = app->GetFramebufferDimensions();
  RecalculateLayout(dims.x, dims.y);
  std::cout << "Entered Settings State" << std::endl;
}

void SettingsState::OnExit() {
  std::cout << "Exiting Settings State" << std::endl;
}

void SettingsState::HandleInput(Application *app) {
  // Keyboard navigation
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

  // Mouse navigation
  glm::vec2 mousePos = app->GetMousePosition();
  glm::vec2 windowSize = app->GetWindowDimensions();
  glm::vec2 fbSize = app->GetFramebufferDimensions();

  if (windowSize.x > 0.0f) {
    mousePos.x *= (fbSize.x / windowSize.x);
  }
  if (windowSize.y > 0.0f) {
    mousePos.y *= (fbSize.y / windowSize.y);
  }
  mousePos.y = fbSize.y - mousePos.y; // Invert Y for UI space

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

void SettingsState::Update([[maybe_unused]] Application *app,
                           [[maybe_unused]] float deltaTime) {
  // Nothing to update for now
}

void SettingsState::Render(Application *app, Renderer *renderer) {
  auto fbSize = app->GetFramebufferDimensions();
  glm::mat4 projection = glm::ortho(0.0f, fbSize.x, 0.0f, fbSize.y);
  TextRenderer *textRenderer = app->GetTextRenderer();

  // Use the new "Heading" font (RussoOne-Regular.ttf)
  std::string title = "SETTINGS";
  glm::vec2 textSize = textRenderer->MeasureText("Heading", title, 1.0f);
  glm::vec2 textPos = {(fbSize.x - textSize.x) / 2.0f, fbSize.y * 0.75f};
  textRenderer->RenderText("Heading", projection, title, textPos.x, textPos.y,
                           1.0f, glm::vec4(1.0f));

  for (size_t i = 0; i < m_buttons.size(); ++i) {
    bool isSelected = (static_cast<int>(i) == m_selectedButton);
    m_buttons[i].Render(renderer, textRenderer, projection, isSelected);
  }
}

void SettingsState::OnResize(int newWidth, int newHeight) {
  RecalculateLayout(static_cast<float>(newWidth),
                    static_cast<float>(newHeight));
}

void SettingsState::RecalculateLayout(float screenWidth, float screenHeight) {
  float centerX = screenWidth / 2.0f;
  float buttonWidth = 240.0f;
  float buttonHeight = 50.0f;
  float buttonSpacing = 10.0f;
  float buttonStartX = centerX - (buttonWidth / 2.0f);
  float startY = screenHeight * 0.45f;

  m_buttons.clear();

  // VSync Toggle Button
  bool vsyncEnabled = m_app->IsVSyncEnabled();
  std::string vsyncText = "VSync: ";
  vsyncText += (vsyncEnabled ? "ON" : "OFF");
  m_buttons.emplace_back(vsyncText, glm::vec2(buttonStartX, startY),
                         glm::vec2(buttonWidth, buttonHeight), [this]() {
                           bool currentVSync = m_app->IsVSyncEnabled();
                           m_app->SetVSync(!currentVSync);
                           // Rebuild UI to reflect the change
                           auto dims = m_app->GetFramebufferDimensions();
                           RecalculateLayout(dims.x, dims.y);
                         });

  // Back Button
  m_buttons.emplace_back(
      "Back", glm::vec2(buttonStartX, startY - (buttonHeight + buttonSpacing)),
      glm::vec2(buttonWidth, buttonHeight),
      [this]() { m_app->GetStateManager()->PopState(); });

  if (m_selectedButton >= static_cast<int>(m_buttons.size())) {
    m_selectedButton = 0;
  }
}