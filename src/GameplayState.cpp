#include "GameplayState.h"
#include "Application.h"
#include "Random.h"
#include "Renderer.h"
#include <algorithm>
#include <iostream>

void GameplayState::OnEnter(Application *app) {
  m_app = app;
  m_tetrisGame = std::make_unique<TetrisGame>();
  m_ui = std::make_unique<UI>();
  m_particleSystem = std::make_unique<ParticleSystem>();

  if (!UI::Initialize(app->GetTextRenderer())) {
    std::cerr << "Failed to initialize Gameplay UI" << std::endl;
  }

  auto dims = m_app->GetFramebufferDimensions();
  m_tetrisGame->SetCenterPosition(dims.x, dims.y, app->GetRenderer());
  if (m_ui) {
    m_ui->OnResize(dims.x, dims.y);
  }

  std::cout << "Entered Gameplay State" << std::endl;
}

void GameplayState::OnExit() {
  std::cout << "Exiting Gameplay State" << std::endl;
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

  ProcessGameplayInput(app, glfwGetTime());
}

void GameplayState::Update([[maybe_unused]] Application *app, float deltaTime) {
  if (m_tetrisGame && !m_tetrisGame->IsGameOver()) {
    PlaceResult result = m_tetrisGame->Update(deltaTime);
    TriggerTetrisEffect(result);
  }

  if (m_ui) {
    m_ui->Update(deltaTime, *m_tetrisGame); // FIX: Dereference the unique_ptr
  }

  m_particleSystem->Update(deltaTime);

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
    m_ui->Render(renderer, app->GetTextRenderer(), *m_tetrisGame, uiProjection,
                 fbSize.x, fbSize.y);
  }
}

void GameplayState::ProcessGameplayInput(Application *app, double currentTime) {
  if (app->IsKeyJustPressed(GLFW_KEY_W) || app->IsKeyJustPressed(GLFW_KEY_UP)) {
    m_tetrisGame->Rotate();
  }
  if (app->IsKeyJustPressed(GLFW_KEY_SPACE)) {
    TriggerTetrisEffect(m_tetrisGame->Drop());
  }
  bool leftPressed =
      app->GetKeysPressed()[GLFW_KEY_A] || app->GetKeysPressed()[GLFW_KEY_LEFT];
  bool rightPressed = app->GetKeysPressed()[GLFW_KEY_D] ||
                      app->GetKeysPressed()[GLFW_KEY_RIGHT];

  if (app->IsKeyJustPressed(GLFW_KEY_A) ||
      app->IsKeyJustPressed(GLFW_KEY_LEFT)) {
    m_tetrisGame->MoveLeft();
    m_lastHorizontalMoveTime = currentTime + m_moveRepeatDelay;
  } else if (app->IsKeyJustPressed(GLFW_KEY_D) ||
             app->IsKeyJustPressed(GLFW_KEY_RIGHT)) {
    m_tetrisGame->MoveRight();
    m_lastHorizontalMoveTime = currentTime + m_moveRepeatDelay;
  }
  if (currentTime > m_lastHorizontalMoveTime) {
    if (leftPressed && !rightPressed) {
      m_tetrisGame->MoveLeft();
      m_lastHorizontalMoveTime = currentTime + m_moveRepeatRate;
    } else if (rightPressed && !leftPressed) {
      m_tetrisGame->MoveRight();
      m_lastHorizontalMoveTime = currentTime + m_moveRepeatRate;
    }
  }
  bool downPressed =
      app->GetKeysPressed()[GLFW_KEY_S] || app->GetKeysPressed()[GLFW_KEY_DOWN];

  if (app->IsKeyJustPressed(GLFW_KEY_S) ||
      app->IsKeyJustPressed(GLFW_KEY_DOWN)) {
    PlaceResult result = m_tetrisGame->MoveDown();
    TriggerTetrisEffect(result);
    m_lastVerticalMoveTime = currentTime + m_moveRepeatDelay;
  }

  if (downPressed && currentTime > m_lastVerticalMoveTime) {
    PlaceResult result = m_tetrisGame->MoveDown();
    TriggerTetrisEffect(result);
    m_lastVerticalMoveTime = currentTime + m_moveRepeatRate;
  }
}

void GameplayState::TriggerTetrisEffect(const PlaceResult &result) {
  if (result.linesCleared == 0) {
    return;
  }
  EmitLineClearParticles(result);
  if (result.linesCleared >= 4) {
    m_screenShakeTimer = 0.3f;
    m_screenShakeIntensity = 10.0f;
  }
}

void GameplayState::EmitLineClearParticles(const PlaceResult &result) {
  if (result.linesCleared == 0) {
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