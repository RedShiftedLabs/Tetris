#include "GameplayState.h"
#include "Application.h"
#include "Random.h"
#include "Renderer.h"
#include "TetrisGame.h"
#include <algorithm>
#include <iostream>

void GameplayState::OnEnter(Application *app) {
  m_app = app;
  m_tetrisGame = std::make_unique<TetrisGame>();
  m_ui = std::make_unique<UI>();
  m_particleSystem = std::make_unique<ParticleSystem>();

  // NOTE: UI initialization (font loading) is now handled globally in
  // Application::Initialize to prevent re-loading and re-building the font
  // atlas between states.

  auto dims = m_app->GetFramebufferDimensions();
  m_tetrisGame->SetCenterPosition(dims.x, dims.y, app->GetRenderer());
  if (m_ui) {
    m_ui->OnResize(dims.x, dims.y);
  }

  std::cout << "Entered Gameplay State" << std::endl;
}

void GameplayState::OnExit() {
  std::cout << "Exiting Gameplay State" << std::endl;
  if (m_app) {
    if (auto *renderer = m_app->GetRenderer()) {
      // Clear textures that were created specifically for this gameplay
      // session. This is crucial for preventing resource conflicts on state
      // transitions or shutdown.
      renderer->ClearBlockTextureCache();
    }
  }
}

void GameplayState::HandleInput(Application *app) {
  if (app->IsKeyJustPressed(GLFW_KEY_R)) {
    m_tetrisGame->Reset();
    if (m_ui) {
      m_ui->Reset();
    }
    std::cout << "Game Reset!" << std::endl;
    return;
  }

  if (m_tetrisGame->IsGameOver()) {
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
}

void GameplayState::Update(Application *app, float deltaTime) {
  if (!m_tetrisGame || m_tetrisGame->IsGameOver()) {
    if (m_ui && m_tetrisGame) {
      m_ui->Update(deltaTime, *m_tetrisGame);
    }
    return;
  }

  PlaceResult result = m_tetrisGame->Update(deltaTime);
  TriggerTetrisEffect(result);

  ProcessSustainedInput(app, deltaTime);

  UpdateScreenShake(deltaTime);
  m_particleSystem->Update(deltaTime);

  m_ui->Update(deltaTime, *m_tetrisGame);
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

  if (m_ui && m_tetrisGame) {
    glm::mat4 uiProjection =
        glm::ortho(0.0f, fbSize.x, 0.0f, fbSize.y, -1.0f, 1.0f);
    renderer->BeginFrame(uiProjection);
    m_ui->Render(renderer, app->GetTextRenderer(), *m_tetrisGame, uiProjection,
                 fbSize.x, fbSize.y);
    renderer->EndFrame();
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
}