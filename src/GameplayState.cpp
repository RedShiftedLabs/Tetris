#include "GameplayState.h"
#include "Application.h"
#include "GameStateManager.h"
#include "Icons.h"
#include "MainMenuState.h"
#include "Random.h"
#include "Renderer.h"
#include "SettingsState.h"
#include "TetrisGame.h"
#include <algorithm>
#include <cmath>
#include <iostream>

void GameplayState::OnEnter(Application *app) {
  m_app = app;
  m_tetrisGame = std::make_unique<TetrisGame>(app);
  m_ui = std::make_unique<UI>();
  m_particleSystem = std::make_unique<ParticleSystem>();

  ResetGame();

  m_app->GetAudioManager()->Play(Music_ID::GameBGM);

  std::cout << "Entered Gameplay State" << std::endl;
}

void GameplayState::OnExit() {
  m_app->GetAudioManager()->StopMusic();
  std::cout << "Exiting Gameplay State" << std::endl;
  if (m_app != nullptr) {
    if (auto *renderer = m_app->GetRenderer()) {
      renderer->ClearBlockTextureCache();
    }
  }
}

void GameplayState::HandleInput(Application *app) {
  HandleHudInput(app); // HUD buttons are always active

  switch (m_currentPhase) {
  case GamePhase::Playing:
    HandlePlayingInput(app);
    break;
  case GamePhase::Paused:
    if (app->IsKeyJustPressed(GLFW_KEY_P)) {
      ResumeGame();
      return;
    }
    HandleMenuInput(app, m_pauseButtons, m_selectedPauseButton);
    break;
  case GamePhase::GameOver:
    HandleMenuInput(app, m_gameOverButtons, m_selectedGameOverButton);
    break;
  case GamePhase::GetReady:
    // No input during get ready
    break;
  }
}

void GameplayState::HandlePlayingInput(Application *app) {
  if (app->IsKeyJustPressed(GLFW_KEY_P)) {
    PauseGame();
    return;
  }
  if (app->IsKeyJustPressed(GLFW_KEY_R)) {
    ResetGame();
    return;
  }
  if (app->IsKeyJustPressed(GLFW_KEY_A) ||
      app->IsKeyJustPressed(GLFW_KEY_LEFT)) {
    m_tetrisGame->MoveLeft();
    m_horizontalMoveTimer = m_moveRepeatDelay;
  }
  if (app->IsKeyJustPressed(GLFW_KEY_D) ||
      app->IsKeyJustPressed(GLFW_KEY_RIGHT)) {
    m_tetrisGame->MoveRight();
    m_horizontalMoveTimer = m_moveRepeatDelay;
  }
  if (app->IsKeyJustPressed(GLFW_KEY_S) ||
      app->IsKeyJustPressed(GLFW_KEY_DOWN)) {
    TriggerTetrisEffect(m_tetrisGame->MoveDown());
    m_verticalMoveTimer = m_moveRepeatDelay;
  }
  if (app->IsKeyJustPressed(GLFW_KEY_W) || app->IsKeyJustPressed(GLFW_KEY_UP)) {
    m_tetrisGame->Rotate();
  }
  if (app->IsKeyJustPressed(GLFW_KEY_SPACE)) {
    TriggerTetrisEffect(m_tetrisGame->Drop());
  }
  if (app->IsKeyJustPressed(GLFW_KEY_C)) {
    m_tetrisGame->HoldPiece();
  }
}

void GameplayState::HandleMenuInput(Application *app,
                                    std::vector<Button> &buttons,
                                    int &selectedButton) {
  if (app->IsKeyJustPressed(GLFW_KEY_DOWN) ||
      app->IsKeyJustPressed(GLFW_KEY_S)) {
    if (!buttons.empty()) {
      selectedButton = (selectedButton + 1) % buttons.size();
    }
  }
  if (app->IsKeyJustPressed(GLFW_KEY_UP) || app->IsKeyJustPressed(GLFW_KEY_W)) {
    if (!buttons.empty()) {
      selectedButton = (selectedButton - 1 + buttons.size()) % buttons.size();
    }
  }
  if (app->IsKeyJustPressed(GLFW_KEY_ENTER) ||
      app->IsKeyJustPressed(GLFW_KEY_SPACE)) {
    if (selectedButton >= 0 &&
        static_cast<size_t>(selectedButton) < buttons.size()) {
      buttons[selectedButton].onClick();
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

  for (size_t i = 0; i < buttons.size(); ++i) {
    const auto &button = buttons[i];
    if (mousePos.x >= button.position.x &&
        mousePos.x <= button.position.x + button.size.x &&
        mousePos.y >= button.position.y &&
        mousePos.y <= button.position.y + button.size.y) {
      selectedButton = static_cast<int>(i);
      if (app->IsMouseButtonJustPressed(GLFW_MOUSE_BUTTON_LEFT)) {
        button.onClick();
        break;
      }
    }
  }
}

void GameplayState::HandleHudInput(Application *app) {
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

  m_selectedHudButton = -1; // Reset selection
  for (size_t i = 0; i < m_hudButtons.size(); ++i) {
    const auto &button = m_hudButtons[i];
    if (mousePos.x >= button.position.x &&
        mousePos.x <= button.position.x + button.size.x &&
        mousePos.y >= button.position.y &&
        mousePos.y <= button.position.y + button.size.y) {
      m_selectedHudButton = static_cast<int>(i);
      if (app->IsMouseButtonJustPressed(GLFW_MOUSE_BUTTON_LEFT)) {
        button.onClick();
        break;
      }
    }
  }
}

void GameplayState::Update(Application *app, float deltaTime) {
  m_particleSystem->Update(deltaTime);
  m_ui->Update(deltaTime, *m_tetrisGame);

  switch (m_currentPhase) {
  case GamePhase::GetReady:
    m_getReadyTimer -= deltaTime;
    // Play sound on number change
    if (m_getReadyTimer > 0.5f &&
        static_cast<int>(ceil(m_getReadyTimer - 0.5f)) !=
            static_cast<int>(ceil(m_getReadyTimer - 0.5f - deltaTime))) {
      app->GetAudioManager()->Play(SFX_ID::Countdown);
    }
    // ** THE FIX IS HERE: Transition to Playing phase when timer is up **
    if (m_getReadyTimer <= 0.0f) {
      m_currentPhase = GamePhase::Playing;
    }
    break;
  case GamePhase::Playing:
    if (m_tetrisGame->IsGameOver()) {
      m_currentPhase = GamePhase::GameOver;
      app->GetAudioManager()->StopMusic();
      app->GetAudioManager()->Play(SFX_ID::GameOver);
    }
    TriggerTetrisEffect(m_tetrisGame->Update(deltaTime));
    ProcessSustainedInput(app, deltaTime);
    UpdateScreenShake(deltaTime);
    break;
  case GamePhase::Paused:
  case GamePhase::GameOver:
    // Game logic is paused, but UI animations can still update
    break;
  }
}

void GameplayState::Render(Application *app, Renderer *renderer) {
  glm::vec2 fbSize = app->GetFramebufferDimensions();
  glm::mat4 gameProjection =
      glm::ortho(0.0f, fbSize.x, fbSize.y, 0.0f, -1.0f, 1.0f);

  if (m_screenShakeTimer > 0.0f) {
    float xOffset =
        Random::Float(-m_screenShakeIntensity, m_screenShakeIntensity);
    float yOffset =
        Random::Float(-m_screenShakeIntensity, m_screenShakeIntensity);
    gameProjection =
        glm::translate(gameProjection, glm::vec3(xOffset, yOffset, 0.0f));
  }

  renderer->BeginFrame(gameProjection);
  if (m_tetrisGame) {
    m_tetrisGame->Render(renderer);
  }
  if (m_particleSystem) {
    m_particleSystem->Render(renderer);
  }
  renderer->EndFrame();

  glm::mat4 uiProjection =
      glm::ortho(0.0f, fbSize.x, 0.0f, fbSize.y, -1.0f, 1.0f);
  renderer->BeginFrame(uiProjection);
  if (m_ui && m_tetrisGame) {
    m_ui->Render(renderer, app->GetTextRenderer(), *m_tetrisGame, uiProjection,
                 fbSize.x, fbSize.y);
  }

  // Render HUD buttons on top of everything except overlays
  RenderHudButtons(renderer, app->GetTextRenderer(), uiProjection);

  switch (m_currentPhase) {
  case GamePhase::GetReady:
    RenderGetReadyOverlay(app->GetTextRenderer(), uiProjection);
    break;
  case GamePhase::Paused:
    RenderPauseOverlay(renderer, app->GetTextRenderer(), uiProjection);
    break;
  case GamePhase::GameOver:
    RenderGameOverButtons(renderer, app->GetTextRenderer(), uiProjection);
    break;
  case GamePhase::Playing:
    break;
  }
  renderer->EndFrame();
}

void GameplayState::ProcessSustainedInput(Application *app, float deltaTime) {
  bool leftPressed =
      app->GetKeysPressed()[GLFW_KEY_A] || app->GetKeysPressed()[GLFW_KEY_LEFT];
  bool rightPressed = app->GetKeysPressed()[GLFW_KEY_D] ||
                      app->GetKeysPressed()[GLFW_KEY_RIGHT];
  bool downPressed =
      app->GetKeysPressed()[GLFW_KEY_S] || app->GetKeysPressed()[GLFW_KEY_DOWN];

  if (!leftPressed && !rightPressed) {
    m_horizontalMoveTimer = 0.0;
  }
  if (!downPressed) {
    m_verticalMoveTimer = 0.0;
  }

  if (m_horizontalMoveTimer > 0) {
    m_horizontalMoveTimer -= deltaTime;
    if (m_horizontalMoveTimer <= 0) {
      if (leftPressed && !rightPressed) {
        m_tetrisGame->MoveLeft();
        m_horizontalMoveTimer = m_moveRepeatRate;
      } else if (rightPressed && !leftPressed) {
        m_tetrisGame->MoveRight();
        m_horizontalMoveTimer = m_moveRepeatRate;
      }
    }
  }

  if (downPressed && m_verticalMoveTimer > 0) {
    m_verticalMoveTimer -= deltaTime;
    if (m_verticalMoveTimer <= 0) {
      TriggerTetrisEffect(m_tetrisGame->MoveDown());
      m_verticalMoveTimer = m_moveRepeatRate;
    }
  }
}

void GameplayState::UpdateScreenShake(float deltaTime) {
  if (m_screenShakeTimer > 0.0f) {
    m_screenShakeTimer -= deltaTime;
    m_screenShakeIntensity =
        std::max(0.0f, 10.0f * (m_screenShakeTimer / 0.3f));
  } else {
    m_screenShakeTimer = 0.0f;
    m_screenShakeIntensity = 0.0f;
  }
}

void GameplayState::TriggerTetrisEffect(const PlaceResult &result) {
  if (result.linesCleared == 0) {
    return;
  }
  EmitLineClearParticles(result);
  if (result.linesCleared >= 4) { // Tetris!
    m_screenShakeTimer = 0.3f;
    m_screenShakeIntensity = 10.0f;
  }
}

void GameplayState::EmitLineClearParticles(const PlaceResult &result) {
  if (result.linesCleared == 0 || !m_tetrisGame || !m_particleSystem) {
    return;
  }

  const auto &cell = m_tetrisGame->GetCell();
  const float cellSize = cell.GetSize();
  const glm::vec2 gridOffset = cell.GetGridOffsets();

  for (int lineIndex : result.clearedLineIndices) {
    float screenY = gridOffset.y +
                    ((lineIndex - Grid::BUFFER_ZONE) * cellSize) +
                    (cellSize / 2.0f);
    int numParticlesPerLine = 40;
    for (int i = 0; i < numParticlesPerLine; ++i) {
      Particle props;
      float screenX =
          gridOffset.x + Random::Float(0.0f, Grid::WIDTH * cellSize);
      props.position = {screenX, screenY};
      props.velocity = {Random::Float(-40.0f, 40.0f),
                        Random::Float(-80.0f, -20.0f)};
      props.color = {Random::Float(0.8f, 1.0f), Random::Float(0.8f, 1.0f),
                     Random::Float(0.8f, 1.0f), 1.0f};
      props.size = Random::Float(2.0f, 5.0f);
      props.life = Random::Float(0.5f, 1.2f);
      props.angularVelocity = Random::Float(-270.0f, 270.0f);
      m_particleSystem->Emit(props);
    }
  }
}

void GameplayState::OnResize(int newWidth, int newHeight) {
  if (m_tetrisGame && (m_app != nullptr)) {
    m_tetrisGame->SetCenterPosition(static_cast<float>(newWidth),
                                    static_cast<float>(newHeight),
                                    m_app->GetRenderer());
  }
  if (m_ui) {
    m_ui->OnResize(static_cast<float>(newWidth), static_cast<float>(newHeight));
  }
  SetupPauseUI();
  SetupGameOverUI();
  SetupHudUI();
}

void GameplayState::ResetGame() {
  m_tetrisGame->Reset();
  if (m_ui) {
    m_ui->Reset();
  }

  m_currentPhase = GamePhase::GetReady;
  m_getReadyTimer = 3.5f;

  auto dims = m_app->GetFramebufferDimensions();
  m_tetrisGame->SetCenterPosition(dims.x, dims.y, m_app->GetRenderer());
  if (m_ui) {
    m_ui->OnResize(dims.x, dims.y);
  }

  SetupPauseUI();
  SetupGameOverUI();
  SetupHudUI();
  std::cout << "Game Reset!" << std::endl;
}

void GameplayState::PauseGame() {
  if (m_currentPhase == GamePhase::Playing) {
    m_currentPhase = GamePhase::Paused;
    m_selectedPauseButton = 0;
    m_app->GetAudioManager()->Play(SFX_ID::Pause);
    std::cout << "Game Paused" << std::endl;
  }
}

void GameplayState::ResumeGame() {
  if (m_currentPhase == GamePhase::Paused) {
    m_currentPhase = GamePhase::Playing;
    m_app->GetAudioManager()->Play(SFX_ID::Resume);
    std::cout << "Game Resumed" << std::endl;
  }
}
void GameplayState::SetupPauseUI() {
  glm::vec2 fbSize = m_app->GetFramebufferDimensions();
  float centerX = fbSize.x / 2.0f;
  float centerY = fbSize.y / 2.0f;
  float buttonWidth = 200.0f;
  float buttonHeight = 50.0f;
  float buttonSpacing = 15.0f;
  float startX = centerX - (buttonWidth / 2.0f);
  float startY = centerY + 30.0f;

  m_pauseButtons.clear();
  m_pauseButtons.emplace_back("Resume", glm::vec2(startX, startY),
                              glm::vec2(buttonWidth, buttonHeight), [this]() {
                                m_app->GetAudioManager()->Play(
                                    SFX_ID::MenuClick);
                                ResumeGame();
                              });
  m_pauseButtons.emplace_back(
      "Restart", glm::vec2(startX, startY - buttonHeight - buttonSpacing),
      glm::vec2(buttonWidth, buttonHeight), [this]() {
        m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
        ResetGame();
      });
  m_pauseButtons.emplace_back(
      "Main Menu",
      glm::vec2(startX, startY - (2 * (buttonHeight + buttonSpacing))),
      glm::vec2(buttonWidth, buttonHeight), [this]() {
        m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
        m_app->GetStateManager()->ChangeState(
            std::make_unique<MainMenuState>());
      });
}

void GameplayState::SetupGameOverUI() {
  auto gameOverPanel = m_ui->GetGameOverPanelLayout();

  float buttonWidth = 140.0f;
  float buttonHeight = 40.0f;
  float buttonSpacing = 20.0f;

  float totalButtonsWidth = (buttonWidth * 2) + buttonSpacing;
  float startX = gameOverPanel.position.x +
                 ((gameOverPanel.size.x - totalButtonsWidth) / 2.0f);
  float startY = gameOverPanel.position.y + 25.0f;

  m_gameOverButtons.clear();
  m_gameOverButtons.emplace_back(
      "Restart", glm::vec2(startX, startY),
      glm::vec2(buttonWidth, buttonHeight), [this]() {
        m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
        ResetGame();
      });
  m_gameOverButtons.emplace_back(
      "Main Menu", glm::vec2(startX + buttonWidth + buttonSpacing, startY),
      glm::vec2(buttonWidth, buttonHeight), [this]() {
        m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
        m_app->GetStateManager()->ChangeState(
            std::make_unique<MainMenuState>());
      });
}

void GameplayState::SetupHudUI() {
  UIPanel holdPanel =
      m_ui->GetHoldPiecePanelLayout(); // Get layout info from UI

  float buttonSize = 45.0f; // Made buttons slightly larger
  float margin = 10.0f;

  ButtonStyle iconStyle;
  iconStyle.normalColor = {0.2f, 0.2f, 0.25f, 0.8f};
  iconStyle.selectedColor = {0.3f, 0.3f, 0.35f, 1.0f};
  iconStyle.borderColor = {0.5f, 0.5f, 0.6f, 1.0f};
  iconStyle.iconSize = 1.4f; // Made icons slightly larger

  m_hudButtons.clear();

  glm::vec2 buttonDimensions = {buttonSize, buttonSize};

  // The base Y position is the bottom of the hold panel.
  float baseY = holdPanel.position.y - margin;

  // Settings Button
  glm::vec2 settingsPos = {holdPanel.position.x + holdPanel.size.x - buttonSize,
                           baseY - buttonSize};
  m_hudButtons.emplace_back(
      ICON_FA_COG, settingsPos, buttonDimensions,
      [this]() {
        m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
        PauseGame();
        m_app->GetStateManager()->PushState(std::make_unique<SettingsState>());
      },
      iconStyle, true);

  // Pause Button
  glm::vec2 pausePos = {holdPanel.position.x, baseY - buttonSize};
  m_hudButtons.emplace_back(
      ICON_FA_PAUSE, pausePos, buttonDimensions,
      [this]() {
        if (m_currentPhase == GamePhase::Playing) {
          PauseGame();
        } else if (m_currentPhase == GamePhase::Paused) {
          ResumeGame();
        }
      },
      iconStyle, true);
}

void GameplayState::RenderGetReadyOverlay(TextRenderer *textRenderer,
                                          const glm::mat4 &projection) {
  glm::vec2 fbSize = m_app->GetFramebufferDimensions();
  int count = static_cast<int>(ceil(m_getReadyTimer - 0.5f));
  std::string text;
  if (count > 0) {
    text = std::to_string(count);
  } else {
    text = "GO!";
  }

  float t = fmod(m_getReadyTimer, 1.0f);
  float scale = 1.0f + ((1.0f - t) * 1.5f);
  float alpha = t < 0.8f ? 1.0f : (1.0f - t) / 0.2f;

  // Use the "Arcade" font for the countdown
  glm::vec2 textSize = textRenderer->MeasureText("Arcade", text, scale);
  glm::vec2 textPos = (fbSize - textSize) * 0.5f;

  textRenderer->RenderText("Arcade", projection, text, textPos.x, textPos.y,
                           scale, {1.0f, 1.0f, 1.0f, alpha});
}

void GameplayState::RenderPauseOverlay(Renderer *renderer,
                                       TextRenderer *textRenderer,
                                       const glm::mat4 &projection) {
  glm::vec2 fbSize = m_app->GetFramebufferDimensions();
  renderer->DrawQuad({0, 0, 0}, fbSize, {0.0f, 0.0f, 0.0f, 0.6f});

  // Use the "Heading" font for the paused title
  std::string title = "PAUSED";
  glm::vec2 textSize = textRenderer->MeasureText("Heading", title, 1.0f);
  glm::vec2 textPos = {(fbSize.x - textSize.x) / 2.0f, fbSize.y * 0.7f};
  textRenderer->RenderText("Heading", projection, title, textPos.x, textPos.y,
                           1.0f, {1.0f, 1.0f, 1.0f, 1.0f});

  for (size_t i = 0; i < m_pauseButtons.size(); ++i) {
    bool isSelected = (static_cast<int>(i) == m_selectedPauseButton);
    m_pauseButtons[i].Render(renderer, textRenderer, projection, isSelected);
  }
}

void GameplayState::RenderGameOverButtons(Renderer *renderer,
                                          TextRenderer *textRenderer,
                                          const glm::mat4 &projection) {
  for (size_t i = 0; i < m_gameOverButtons.size(); ++i) {
    bool isSelected = (static_cast<int>(i) == m_selectedGameOverButton);
    m_gameOverButtons[i].Render(renderer, textRenderer, projection, isSelected);
  }
}

void GameplayState::RenderHudButtons(Renderer *renderer,
                                     TextRenderer *textRenderer,
                                     const glm::mat4 &projection) {
  for (size_t i = 0; i < m_hudButtons.size(); ++i) {
    bool isSelected = (static_cast<int>(i) == m_selectedHudButton);
    m_hudButtons[i].Render(renderer, textRenderer, projection, isSelected);
  }
}