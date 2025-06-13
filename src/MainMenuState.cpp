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
  m_titleRenderer = std::make_unique<TextRenderer>();
  if (!m_titleRenderer->LoadFont("Title",
                                 "data/fonts/JetBrainsMono-SemiBold.ttf",
                                 FontType::REGULAR, 64)) {
    std::cerr << "Failed to load title font!\n";
  }

  auto dims = app->GetFramebufferDimensions();
  RecalculateLayout(dims.x, dims.y);
}

void MainMenuState::OnExit() {
  std::cout << "Exiting Main Menu State" << std::endl;
}

void MainMenuState::HandleInput([[maybe_unused]] Application *app) {}

void MainMenuState::Update(Application *app, float deltaTime) {
  m_titlePulse += deltaTime * 2.5f;

  if (app->IsKeyJustPressed(GLFW_KEY_DOWN)) {
    if (!m_buttons.empty()) {
      m_selectedButton = (m_selectedButton + 1) % m_buttons.size();
    }
  }
  if (app->IsKeyJustPressed(GLFW_KEY_UP)) {
    if (!m_buttons.empty()) {
      m_selectedButton =
          (m_selectedButton - 1 + m_buttons.size()) % m_buttons.size();
    }
  }

  double mouseX;
  double mouseY;
  glfwGetCursorPos(app->GetWindow(), &mouseX, &mouseY);

  glm::vec2 windowSize = app->GetWindowDimensions();
  glm::vec2 fbSize = app->GetFramebufferDimensions();
  if (windowSize.x > 0.0f && windowSize.y > 0.0f) {
    mouseX *= (fbSize.x / windowSize.x);
    mouseY *= (fbSize.y / windowSize.y);
  }
  mouseY = fbSize.y - mouseY;

  static bool wasMousePressed = false;
  bool isMousePressed =
      glfwGetMouseButton(app->GetWindow(), GLFW_MOUSE_BUTTON_LEFT) ==
      GLFW_PRESS;
  bool isFreshClick = isMousePressed && !wasMousePressed;
  wasMousePressed = isMousePressed;

  for (size_t i = 0; i < m_buttons.size(); ++i) {
    const auto &button = m_buttons[i];
    if (mouseX >= button.position.x &&
        mouseX <= button.position.x + button.size.x &&
        mouseY >= button.position.y &&
        mouseY <= button.position.y + button.size.y) {
      m_selectedButton = static_cast<int>(i);

      if (isFreshClick) {
        button.onClick();
        break;
      }
    }
  }

  if (app->IsKeyJustPressed(GLFW_KEY_ENTER)) {
    if (m_selectedButton >= 0 &&
        static_cast<size_t>(m_selectedButton) < m_buttons.size()) {
      m_buttons[m_selectedButton].onClick();
    }
  }
}

void MainMenuState::Render(Application *app, Renderer *renderer) {
  auto fbSize = app->GetFramebufferDimensions();
  glm::mat4 projection = glm::ortho(0.0f, fbSize.x, 0.0f, fbSize.y);

  float titleScale = 1.0f + (0.05f * sin(m_titlePulse));
  std::string title = "T E T R I S";
  glm::vec2 textSize = m_titleRenderer->MeasureText("Title", title, titleScale);
  glm::vec2 textPos = {(fbSize.x - textSize.x) / 2.0f, fbSize.y * 0.75f};
  m_titleRenderer->RenderText("Title", projection, title, textPos.x, textPos.y,
                              titleScale, glm::vec4(1.0f));

  for (size_t i = 0; i < m_buttons.size(); ++i) {
    bool isSelected = (static_cast<int>(i) == m_selectedButton);
    m_buttons[i].Render(renderer, app->GetTextRenderer(), projection,
                        isSelected);
  }
}

void MainMenuState::OnResize(int newWidth, int newHeight) {
  RecalculateLayout(static_cast<float>(newWidth),
                    static_cast<float>(newHeight));
}

void MainMenuState::RecalculateLayout(float screenWidth, float screenHeight) {
  float centerX = screenWidth / 2.0f;
  float buttonStartX = centerX - 100.0f;
  float startY = screenHeight * 0.4f;

  m_buttons.clear();
  m_buttons.emplace_back("Play Game", glm::vec2(buttonStartX, startY),
                         glm::vec2(200, 50), [this]() {
                           m_app->GetStateManager()->ChangeState(
                               std::make_unique<GameplayState>());
                         });

  m_buttons.emplace_back(
      "Settings", glm::vec2(buttonStartX, startY - 60.0f), glm::vec2(200, 50),
      []() { std::cout << "Settings clicked! (State not implemented)\n"; });

  m_buttons.emplace_back("Exit", glm::vec2(buttonStartX, startY - 120.0f),
                         glm::vec2(200, 50), [this]() { m_app->Quit(); });
}