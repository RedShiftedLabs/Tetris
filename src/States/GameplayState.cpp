#include "GameplayState.h"
#include "Application.h"
#include "GameStateManager.h"
#include "GuideState.h"
#include "HighScoreManager.h"
#include "Icons.h"
#include "Keys.h"
#include "MainMenuState.h"
#include "Paths.h"
#include "Random.h"
#include "RenderUtils.h"
#include "Renderer.h"
#include "SettingsState.h"
#include "TetrisGame.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace {
int ReadyCount(float remaining) {
  return std::max(0, static_cast<int>(std::ceil(remaining - .5f)));
}

std::string FormatDecimal(double v) {
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(1) << v;
  return oss.str();
}
} // namespace

GameplayState::GameplayState(GameMode mode)
    : m_config{mode, 1, 40, std::nullopt, true}, m_mode(mode) {}

GameplayState::GameplayState(RunConfig config)
    : m_config(std::move(config)), m_mode(config.mode) {}

GameplayState::GameplayState(ReplayData replay)
    : m_config{replay.mode, replay.startLevel, replay.targetLines, replay.seed,
               false},
      m_mode(replay.mode), m_isReplay(true), m_recordReplay(false),
      m_replay(std::move(replay)) {}

GameplayState::GameplayState(std::shared_ptr<TetrisGame> run)
    : m_tetrisGame(std::move(run)),
      m_config{m_tetrisGame->Mode(), m_tetrisGame->StartLevel(),
               m_tetrisGame->GoalLines(), m_tetrisGame->Seed(), false},
      m_mode(m_tetrisGame->Mode()), m_resumed(true), m_recordReplay(false) {}

void GameplayState::OnEnter(Application *app) {
  m_app = app;
  m_ui = std::make_unique<UI>();

  if (!m_tetrisGame) {
    m_tetrisGame = std::make_shared<TetrisGame>(
        m_config.mode, app->GetAudioManager(), m_config.seed, false,
        m_config.startLevel, m_config.targetLines);
  }
  PrepareRun();
}

void GameplayState::OnExit() {
  if (!m_isReplay && !m_saved && m_tetrisGame && !m_tetrisGame->IsGameOver())
    Checkpoint();
  m_app->GetAudioManager()->StopMusic();
  if (m_app != nullptr) {
    if (auto *renderer = m_app->GetRenderer()) {
      renderer->ClearBlockTextureCache();
    }
  }
}

HighScoreManager *GameplayState::Scores() const {
  return m_app->GetHighScoreManager(m_mode, m_tetrisGame->Seed(),
                                    m_tetrisGame->GoalLines());
}

bool GameplayState::Back() {
  if (m_editingTag) {
    m_editingTag = false;
    return true;
  }
  if (m_currentPhase == GamePhase::Paused ||
      m_currentPhase == GamePhase::ConfirmRestart) {
    ResumeGame();
  } else if (m_currentPhase == GamePhase::GameOver) {
    MainMenu();
  } else {
    PauseGame();
  }
  return true;
}

void GameplayState::TextInput(const char *text) {
  if (!m_editingTag || m_currentPhase != GamePhase::GameOver) {
    return;
  }
  for (; *text && m_tagDraft.size() < 8; ++text) {
    const unsigned char ch = static_cast<unsigned char>(*text);
    if (std::isalnum(ch) || ch == '_' || ch == '-') {
      m_tagDraft.push_back(static_cast<char>(std::toupper(ch)));
    }
  }
}

void GameplayState::HandleInput(Application *app) {
  const auto *input = app->GetInputManager();
  if (m_editingTag && m_currentPhase == GamePhase::GameOver) {
    if (input->IsKeyJustPressed(SDL_SCANCODE_BACKSPACE) && !m_tagDraft.empty()) {
      m_tagDraft.pop_back();
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_RETURN) ||
        input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_SOUTH)) {
      const std::string clean = HighScoreManager::SanitizeTag(m_tagDraft);
      app->profile.settings.playerName = clean;
      app->profile.Save();
      if (m_isNewHighScore && m_highScorePosition > 0) {
        Scores()->RenameEntry(m_highScorePosition, clean);
        Scores()->Save();
      }
      if (!m_lastReplay.Empty()) {
        m_lastReplay.playerName = clean;
        const auto savesDir = Paths::HighScores().parent_path();
        if (!savesDir.empty()) {
          (void)m_lastReplay.Save(ReplayData::LastPath(savesDir));
          if (m_personalBest) {
            (void)m_lastReplay.Save(ReplayData::BestPath(
                savesDir, m_mode, m_tetrisGame->GoalLines()));
          }
        }
      }
      m_editingTag = false;
      app->GetAudioManager()->Play(SFX_ID::MenuSelect);
      SetupGameOverUI();
    }
    return;
  }

  auto controls =
      Controls::Read(*app->GetInputManager(), app->profile.settings);
  if (m_currentPhase == GamePhase::GameOver) {
    app->HandleMenuNavigation(m_gameOverButtons, m_selectedGameOverButton);
  } else if (m_currentPhase == GamePhase::ConfirmRestart) {
    if (controls.Pressed(Action::Restart)) {
      ResetGame();
      return;
    }
    if (controls.Pressed(Action::Pause) ||
        input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_EAST)) {
      ResumeGame();
      return;
    }
    app->HandleMenuNavigation(m_confirmButtons, m_selectedConfirmButton);
  } else if (controls.Pressed(Action::Pause)) {
    Back();
  } else if (m_currentPhase == GamePhase::Paused) {
    app->HandleMenuNavigation(m_pauseButtons, m_selectedPauseButton);
  } else if (controls.Pressed(Action::Restart)) {
    if (m_isReplay || m_tetrisGame->Pieces() == 0) {
      ResetGame();
    } else {
      OpenRestartPrompt();
    }
  } else if (m_currentPhase == GamePhase::Playing) {
    if (m_isReplay) {
      const int speedDir =
          int(input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
              input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) -
          int(input->IsKeyJustPressed(SDL_SCANCODE_LEFT) ||
              input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
      if (speedDir != 0) {
        constexpr std::array speeds{1, 2, 4};
        int idx = m_replaySpeed == 4 ? 2 : (m_replaySpeed == 2 ? 1 : 0);
        idx = std::clamp(idx + speedDir, 0, 2);
        m_replaySpeed = speeds[idx];
        app->GetAudioManager()->Play(SFX_ID::MenuClick);
      }
    }
    HandleHudInput(app);
    if (m_currentPhase == GamePhase::Playing && !m_isReplay) {
      m_controls = controls;
    }
  }
}

void GameplayState::HandleHudInput(Application *app) {
  glm::vec2 windowSize = app->GetWindowDimensions();
  glm::vec2 fbSize = app->GetFramebufferDimensions();

  glm::vec2 convertedMousePos =
      app->GetInputManager()->GetMousePositionInFramebuffer(windowSize, fbSize);

  m_selectedHudButton = -1;
  for (size_t i = 0; i < m_hudButtons.size(); ++i) {
    auto &button = m_hudButtons[i];
    if (button.IsHovered(convertedMousePos)) {
      m_selectedHudButton = static_cast<int>(i);
      if (app->GetInputManager()->IsMouseButtonJustPressed(
              MouseButtons::LEFT)) {
        button.onClick();
        break;
      }
    }
  }
}

void GameplayState::Update(Application *app, float deltaTime) {
  m_particleSystem->Update(deltaTime);
  m_ui->Update(deltaTime, *m_tetrisGame);

  UpdateFloatingTexts(deltaTime);

  switch (m_currentPhase) {
  case GamePhase::GetReady:
    UpdateGetReadyPhase(app, deltaTime);
    break;
  case GamePhase::Playing:
    UpdatePlayingPhase(app, deltaTime);
    break;
  case GamePhase::Paused:
    UpdateButtons(m_pauseButtons, m_selectedPauseButton, deltaTime);
    break;
  case GamePhase::ConfirmRestart:
    UpdateButtons(m_confirmButtons, m_selectedConfirmButton, deltaTime);
    break;
  case GamePhase::GameOver:
    UpdateButtons(m_gameOverButtons, m_selectedGameOverButton, deltaTime);
    if (m_rewardDelay > 0) {
      m_rewardDelay -= deltaTime;
      if (m_rewardDelay <= 0)
        app->GetAudioManager()->Play(m_unlocks.empty() ? SFX_ID::PersonalBest
                                                       : SFX_ID::Unlock);
    }
    break;
  }
}

void GameplayState::Render(Application *app, Renderer *renderer) {
  glm::vec2 fbSize = app->GetFramebufferDimensions();
  glm::mat4 gameProjection =
      glm::ortho(0.0f, fbSize.x, fbSize.y, 0.0f, -1.0f, 1.0f);

  if (!Theme::ReducedMotion && m_screenShakeTimer > 0.0f) {
    float xOffset =
        Random::Float(-m_screenShakeIntensity, m_screenShakeIntensity);
    float yOffset =
        Random::Float(-m_screenShakeIntensity, m_screenShakeIntensity);
    gameProjection =
        glm::translate(gameProjection, glm::vec3(xOffset, yOffset, 0.0f));
  }

  using namespace Theme;
  const Canvas ui{*renderer, *app->GetTextRenderer(),
                  RenderUtils::CreateUIProjection(fbSize)};
  renderer->BeginFrame(gameProjection);
  ui.Background(fbSize);
  m_ui->RenderBoard({*renderer, ui.fonts, gameProjection},
                    m_isReplay ? 0.f : m_tetrisGame->DangerLevel());
  if (app->profile.settings.showGrid) {
    m_tetrisGame->GetGrid().RenderStaticGrid(Alpha(Edge, .65f));
  }
  m_tetrisGame->Render(renderer, ReducedMotion,
                       app->profile.settings.showGhost);
  if (!ReducedMotion)
    m_particleSystem->Render(renderer);
  renderer->EndFrame();

  renderer->BeginFrame(ui.projection);
  const auto &scores = Scores()->GetScores();
  const int pbMs = m_pbGhostReplay ? m_pbGhostReplay->elapsedMs : 0;
  m_ui->Render(ui, *m_tetrisGame, scores.empty() ? 0 : scores.front().score,
               app->profile.settings.players[0], app->GetInputManager(),
               m_isReplay, m_replaySpeed, m_pbGhostGame.get(), pbMs);
  DrawButtons(ui, m_hudButtons, m_selectedHudButton);
  const float s = m_ui->Scale();
  const auto center = m_ui->BoardCenter();
  const int combo = m_tetrisGame->GetComboCount();
  if (combo > 1) {
    auto multiplier = std::to_string(m_tetrisGame->ComboPercent());
    multiplier.insert(1, ".");
    ui.Label(std::to_string(combo) + " combo   " + multiplier + "x",
             center + glm::vec2(0, 375 * s),
             13 * s * (ReducedMotion ? 1 : m_comboDisplayScale),
             combo >= 4 ? Pink : Lime, "Title", 324 * s);
  }
  if (!ReducedMotion)
    for (const auto &floating : m_floatingTexts) {
      const auto point =
          glm::vec2(floating.position.x, fbSize.y - floating.position.y);
      ui.Label(floating.text, point - glm::vec2(0, 3 * s), 24 * s,
               Alpha(Ink, floating.alpha), "Title", 330 * s);
      ui.Label(floating.text, point, 24 * s,
               Alpha(combo > 1 ? Pink : Lime, floating.alpha), "Title",
               330 * s);
    }

  switch (m_currentPhase) {
  case GamePhase::GetReady: {
    int count = ReadyCount(m_getReadyTimer);
    const glm::vec4 colors[]{Lime, Pink, Tint(Blue, .42f), Tint(Cherry, .24f)};
    const float beat =
        count ? m_getReadyTimer - .5f - (count - 1) : 2 * m_getReadyTimer;
    const float height =
        (78 + (ReducedMotion ? 0 : 26 * std::pow(beat, 5.f))) * s;
    const auto text = count > 0 ? std::to_string(count) : "GO!";
    ui.Label(text, center - glm::vec2(0, 7 * s), height, Ink);
    ui.Label(text, center, height, colors[count]);
    break;
  }
  case GamePhase::Paused:
    RenderPauseOverlay(ui);
    break;
  case GamePhase::ConfirmRestart:
    RenderConfirmOverlay(ui);
    break;
  case GamePhase::GameOver:
    RenderGameOver(ui);
    break;
  case GamePhase::Playing:
    break;
  }
  renderer->EndFrame();
}

void GameplayState::UpdateScreenShake(float deltaTime) {
  if (!Theme::ReducedMotion && m_screenShakeTimer > 0.0f) {
    m_screenShakeTimer -= deltaTime;
    m_screenShakeIntensity =
        std::max(0.0f, 10.0f * (m_screenShakeTimer / 0.3f));
  } else {
    m_screenShakeTimer = 0.0f;
    m_screenShakeIntensity = 0.0f;
  }
}

void GameplayState::EmitHardDropParticles(const Tetromino &piece) {
  if (!m_tetrisGame) {
    return;
  }

  const auto &cell = m_tetrisGame->GetCell();
  const float cellSize = cell.GetSize();
  const glm::vec2 gridOffset = cell.GetGridOffsets();

  for (const auto &block : piece.GetBlocks()) {
    int x = piece.GetX() + block.x;
    int y = piece.GetY() + block.y - Grid::BUFFER_ZONE;

    float posX = gridOffset.x + (x * cellSize) + (cellSize / 2.0f);
    float posY = gridOffset.y + (y * cellSize) + (cellSize / 2.0f);

    for (int i = 0; i < 5; ++i) {
      Particle p;
      p.position = {posX, posY};
      float angle = Random::Float(0.0f, 6.28f);
      float speed = Random::Float(50.0f, 150.0f);
      p.velocity = {std::cos(angle) * speed,
                    (std::sin(angle) * speed) - 100.0f};
      p.color = TetrisCell::PieceColor(piece.GetColor());
      p.life = Random::Float(0.15f, 0.32f);
      p.size = Random::Float(3.0f, 6.0f);
      m_particleSystem->Emit(p);
    }
  }

  m_screenShakeTimer = 0.2f;
}

void GameplayState::TriggerTetrisEffect(const PlaceResult &result) {
  if (result.linesCleared == 0) {
    if (result.tSpin || result.tSpinMini) {
      m_app->TriggerBloom(0.16f);
      if (!Theme::ReducedMotion) {
        auto center = m_ui->BoardCenter();
        center.y = m_app->GetFramebufferDimensions().y - center.y;
        const std::string tag = result.tSpinMini ? "T-SPIN MINI +" : "T-SPIN +";
        m_floatingTexts.push_back(
            {center, tag + std::to_string(result.points), 1.5f, 1.f});
      }
    }
    return;
  }
  m_app->TriggerBloom(
      result.perfect || result.tSpin || result.tSpinMini ||
              result.linesCleared >= 4
          ? 0.22f
          : 0.12f);
  if (!Theme::ReducedMotion)
    EmitLineClearParticles(result);

  if (!Theme::ReducedMotion && result.linesCleared > 0) {
    const auto &cell = m_tetrisGame->GetCell();
    const float cellSize = cell.GetSize();
    const glm::vec2 gridOffset = cell.GetGridOffsets();

    float avgLineY = 0.0f;
    for (int lineIndex : result.clearedLineIndices) {
      avgLineY += gridOffset.y + ((lineIndex - Grid::BUFFER_ZONE) * cellSize);
    }
    avgLineY /= result.clearedLineIndices.size();

    FloatingText ft;
    ft.position = {gridOffset.x + ((Grid::WIDTH * cellSize) / 2.0f), avgLineY};
    ft.text = "+" + std::to_string(result.points);

    if (result.perfect)
      ft.text += " PERFECT!";
    else if (result.tSpin) {
      constexpr std::array spinTags{" T-SPIN!", " T-SPIN SINGLE!",
                                    " T-SPIN DOUBLE!", " T-SPIN TRIPLE!"};
      ft.text += spinTags[std::min(result.linesCleared, 3)];
    } else if (result.tSpinMini)
      ft.text += " T-SPIN MINI!";
    else if (result.linesCleared == 4)
      ft.text += " TETRIS!";
    if (result.backToBack)
      ft.text += " B2B";
    ft.lifeTime = 1.5f;
    ft.alpha = 1.0f;
    m_floatingTexts.push_back(ft);
  }

  if (result.linesCleared >= 4) {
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

  int comboCount = m_tetrisGame->GetComboCount();
  float comboMultiplier = 1.0f + (std::min(comboCount - 1, 5) * 0.2f);

  for (int lineIndex : result.clearedLineIndices) {
    float screenY = gridOffset.y +
                    ((lineIndex - Grid::BUFFER_ZONE) * cellSize) +
                    (cellSize / 2.0f);
    int baseParticles = 40;
    int numParticlesPerLine = static_cast<int>(baseParticles * comboMultiplier);

    for (int i = 0; i < numParticlesPerLine; ++i) {
      Particle props;
      float screenX =
          gridOffset.x + Random::Float(0.0f, Grid::WIDTH * cellSize);
      props.position = {screenX, screenY};
      props.velocity = {Random::Float(-40.0f, 40.0f),
                        Random::Float(-80.0f, -20.0f)};
      props.color = TetrisCell::PieceColor(static_cast<TetrisCell::Color>(
          i % static_cast<int>(TetrisCell::Color::Count)));
      props.size = Random::Float(2.0f, 5.0f);
      props.life = Random::Float(0.5f, 1.2f);
      props.angularVelocity = Random::Float(-270.0f, 270.0f);
      m_particleSystem->Emit(props);
    }
  }
}

void GameplayState::OnResize(int newWidth, int newHeight) {
  m_ui->OnResize(glm::vec2(newWidth, newHeight), *m_tetrisGame,
                 m_app->GetRenderer());
  SetupPauseUI();
  SetupConfirmUI();
  SetupGameOverUI();
  SetupHudUI();
}

void GameplayState::Checkpoint() {
  if (m_isReplay) {
    return;
  }
  m_saved = m_app->runs.Save(*m_tetrisGame);
  m_sinceSave = 0;
  if (!m_saved)
    SDL_Log("Could not save %s run", ModeName(m_mode));
}

void GameplayState::ResetGame() {
  if (m_isReplay) {
    m_tetrisGame = std::make_shared<TetrisGame>(
        m_replay.mode, m_app->GetAudioManager(), m_replay.seed, false,
        m_replay.startLevel, m_replay.targetLines);
    PrepareRun();
    return;
  }
  if (!m_app->runs.Remove(m_mode))
    SDL_Log("Could not remove previous %s save", ModeName(m_mode));
  m_resumed = false;
  m_recordReplay = true;
  m_tetrisGame->Reset(m_config.seed);
  PrepareRun();
}

void GameplayState::PrepareRun() {
  m_saved = false;
  m_sinceSave = 0;
  m_personalBest = false;
  m_editingTag = false;
  m_tagDraft.clear();
  m_rewardDelay = 0;
  m_unlocks.clear();
  m_particleSystem = std::make_unique<ParticleSystem>();
  m_controls = {};
  m_player = {};
  m_simTime = 0.0f;
  m_ui->Reset();
  m_floatingTexts.clear();
  m_screenShakeTimer = m_screenShakeIntensity = 0;
  m_lastComboCount = 0;
  m_comboDisplayScale = 1;
  m_selectedGameOverButton = 0;
  m_selectedHudButton = -1;
  m_isNewHighScore = false;
  m_highScorePosition = 0;
  m_lastReplay = {};

  m_pbGhostReplay.reset();
  m_pbGhostGame.reset();
  m_pbGhostInput = {};

  if (m_isReplay) {
    m_replaySpeed = 1;
    m_replayReader.Reset(m_replay);
    m_currentPhase = GamePhase::Playing;
    m_getReadyTimer = 0.0f;
    m_app->GetAudioManager()->StartRun(0, AudioManager::TrackForMode(m_mode));
  } else {
    if (m_recordReplay) {
      const auto &cfg = m_app->profile.settings;
      m_recorder.Begin(*m_tetrisGame, cfg.delay, cfg.rate, cfg.sdf,
                       cfg.playerName);
    }
    if (m_mode == GameMode::Sprint && m_config.ghostRacer) {
      const auto savesDir = Paths::HighScores().parent_path();
      if (auto pb = ReplayData::Load(ReplayData::BestPath(
              savesDir, GameMode::Sprint, m_tetrisGame->GoalLines()))) {
        if (pb->targetLines == m_tetrisGame->GoalLines() && !pb->Empty()) {
          m_pbGhostReplay = std::move(pb);
          m_pbGhostGame = std::make_unique<TetrisGame>(
              GameMode::Sprint, nullptr, m_pbGhostReplay->seed, false,
              m_pbGhostReplay->startLevel, m_pbGhostReplay->targetLines);
          m_pbGhostReader.Reset(*m_pbGhostReplay);
        }
      }
    }
    m_currentPhase = GamePhase::GetReady;
    m_getReadyTimer = 3.5f;
    m_app->GetAudioManager()->StartRun(ReadyCount(m_getReadyTimer),
                                       AudioManager::TrackForMode(m_mode));
  }

  auto dims = m_app->GetFramebufferDimensions();
  OnResize(dims.x, dims.y);
}

void GameplayState::PauseGame() {
  if (m_currentPhase == GamePhase::Playing ||
      m_currentPhase == GamePhase::GetReady) {
    m_controls = {};
    Checkpoint();
    m_beforePause = m_currentPhase;
    m_currentPhase = GamePhase::Paused;
    m_selectedHudButton = -1;
    m_selectedPauseButton = 0;
    SetupPauseUI();
    m_app->GetAudioManager()->SetPaused(true);
  }
}

void GameplayState::OpenRestartPrompt() {
  m_controls = {};
  Checkpoint();
  m_beforePause = m_currentPhase;
  m_currentPhase = GamePhase::ConfirmRestart;
  m_selectedHudButton = -1;
  m_selectedConfirmButton = 0;
  SetupConfirmUI();
  m_app->GetAudioManager()->SetPaused(true);
}

void GameplayState::ResumeGame() {
  if (m_currentPhase == GamePhase::Paused ||
      m_currentPhase == GamePhase::ConfirmRestart) {
    m_currentPhase = m_beforePause;
    m_app->GetAudioManager()->SetPaused(false);
  }
}

void GameplayState::OpenSettings() {
  if (m_currentPhase == GamePhase::Paused)
    m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
  else
    PauseGame();
  m_app->GetStateManager()->PushState(std::make_unique<SettingsState>());
}

void GameplayState::OpenGuide() {
  m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
  m_app->GetStateManager()->PushState(std::make_unique<GuideState>());
}

void GameplayState::MainMenu() {
  m_rewardDelay = 0;
  m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
  m_app->GetStateManager()->ChangeState(std::make_unique<MainMenuState>());
}

void GameplayState::SetupPauseUI() {
  const auto screen = m_app->GetFramebufferDimensions();
  float s = Theme::Fit(screen, 464, 620);
  auto at = [&](float y) { return screen * .5f + glm::vec2(0, y * s); };
  auto size = glm::vec2(304, 50) * s;
  m_pauseButtons.clear();
  m_pauseButtons.emplace_back(
      "Resume", at(84), size, [this] { ResumeGame(); }, Theme::Lime,
      ICON_FA_PLAY);
  m_pauseButtons.emplace_back(
      m_isReplay ? "Restart replay" : "Restart", at(20), size,
      [this] { ResetGame(); }, Theme::Pink, ICON_FA_REDO);
  m_pauseButtons.emplace_back(
      "Scoring guide", at(-44), size, [this] { OpenGuide(); }, Theme::Blue);
  m_pauseButtons.emplace_back(
      "Settings", at(-108), size, [this] { OpenSettings(); }, Theme::Pink,
      ICON_FA_COG);
  m_pauseButtons.emplace_back(
      "Main menu", at(-172), size, [this] { MainMenu(); }, Theme::Cherry,
      ICON_FA_HOME);
}

void GameplayState::RenderPauseOverlay(const Theme::Canvas &ui) {
  const auto screen = m_app->GetFramebufferDimensions();
  float s = Theme::Fit(screen, 464, 620);
  ui.Dialog(screen, glm::vec2(396, 512) * s, s);
  ui.Icon(ICON_FA_PAUSE, screen * .5f + glm::vec2(-104, 192) * s, 32 * s,
          Theme::Pink);
  ui.Label(m_isReplay ? "Replay paused" : "Paused",
           screen * .5f + glm::vec2(24, 192) * s, 32 * s);
  ui.Label(m_isReplay ? "Left / right changes playback speed"
           : m_saved  ? std::string(ModeName(m_mode)) + "  /  Run saved"
                      : "Press Restart or Resume",
           screen * .5f + glm::vec2(0, 140) * s, 12 * s,
           m_isReplay || m_saved ? Theme::Lime : Theme::Tint(Theme::Cherry, .4f),
           "Default", 360 * s);
  DrawButtons(ui, m_pauseButtons, m_selectedPauseButton);
}

void GameplayState::SetupConfirmUI() {
  const auto screen = m_app->GetFramebufferDimensions();
  float s = Theme::Fit(screen, 480, 560);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y * s);
  };
  m_confirmButtons.clear();
  m_confirmButtons.emplace_back(
      "Keep playing", at(-98 * s, -54), glm::vec2(178, 50) * s,
      [this] { ResumeGame(); }, Theme::Lime, ICON_FA_PLAY);
  m_confirmButtons.emplace_back(
      "Restart", at(98 * s, -54), glm::vec2(178, 50) * s,
      [this] { ResetGame(); }, Theme::Cherry, ICON_FA_REDO);
}

void GameplayState::RenderConfirmOverlay(const Theme::Canvas &ui) {
  const auto screen = m_app->GetFramebufferDimensions();
  float s = Theme::Fit(screen, 480, 560);
  ui.Dialog(screen, glm::vec2(420, 240) * s, s);
  ui.Label("Restart run?", screen * .5f + glm::vec2(0, 62 * s), 28 * s,
           Theme::Paper);
  ui.Label("Progress in this run will be replaced (tap R twice)",
           screen * .5f + glm::vec2(0, 14 * s), 12 * s, Theme::Muted, "Default",
           380 * s);
  DrawButtons(ui, m_confirmButtons, m_selectedConfirmButton);
}

void GameplayState::SetupHudUI() {
  const float s = m_ui->Scale();
  const auto size = glm::vec2(91, 58) * s;
  auto center = m_ui->ActionCenter();
  m_hudButtons.clear();
  m_hudButtons.emplace_back(
      "", center - glm::vec2(54 * s, 0), size, [this] { PauseGame(); },
      Theme::Lime, ICON_FA_PAUSE);
  m_hudButtons.emplace_back(
      "", center + glm::vec2(54 * s, 0), size,
      [this] {
        if (m_isReplay) {
          m_replaySpeed = m_replaySpeed == 1 ? 2 : (m_replaySpeed == 2 ? 4 : 1);
          m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
        } else {
          OpenSettings();
        }
      },
      Theme::Pink, m_isReplay ? ICON_FA_PLAY : ICON_FA_COG);
}

namespace {
struct ResultsLayout {
  float scale;
  float height;
  glm::vec2 center;
  ResultsLayout(Application *app, size_t count, size_t unlocks, bool showTag) {
    const auto screen = app->GetFramebufferDimensions();

    height = 468 + count * 27 + (showTag ? 38 : 0) +
             (unlocks ? 32 + unlocks * 22 : 0);
    scale = Theme::Fit(screen, 534, std::max(740.f, height + 54));
    center = screen * .5f;
  }
  glm::vec2 At(float x, float fromTop) const {
    return center + glm::vec2(x, height * .5f - fromTop) * scale;
  }
};
} // namespace

void GameplayState::SetupGameOverUI() {
  const bool showTag = m_isNewHighScore && !m_isReplay;
  const ResultsLayout layout(m_app, Scores()->GetScores().size(),
                             m_unlocks.size(), showTag);
  const float s = layout.scale;
  m_gameOverButtons.clear();
  const float y = layout.height - 56;
  const bool canWatchReplay = !m_isReplay && !m_lastReplay.Empty();

  if (showTag) {
    const std::string tagBtn =
        m_editingTag
            ? ("Tag: " + (m_tagDraft.empty() ? "_" : m_tagDraft + "_") +
               "  [Enter]")
            : ("Initials: " + m_app->profile.settings.playerName + "  (Edit)");
    m_gameOverButtons.emplace_back(
        tagBtn.c_str(), layout.At(0, 134), glm::vec2(300, 34) * s,
        [this] {
          m_editingTag = !m_editingTag;
          m_tagDraft = m_app->profile.settings.playerName;
          m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
          SetupGameOverUI();
        },
        m_editingTag ? Theme::Lime : Theme::Blue);
  }

  if (canWatchReplay) {
    const auto size = glm::vec2(138, 50) * s;
    m_gameOverButtons.emplace_back(
        "Restart", layout.At(-150, y), size, [this] { ResetGame(); },
        Theme::Lime);
    m_gameOverButtons.emplace_back(
        "Watch", layout.At(0, y), size,
        [this] {
          m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
          m_app->GetStateManager()->ChangeState(
              std::make_unique<GameplayState>(m_lastReplay));
        },
        Theme::Blue);
    m_gameOverButtons.emplace_back(
        "Main menu", layout.At(150, y), size, [this] { MainMenu(); },
        Theme::Pink);
  } else {
    const auto size = glm::vec2(182, 52) * s;
    m_gameOverButtons.emplace_back(
        m_isReplay ? "Replay again" : "Restart", layout.At(-101, y), size,
        [this] { ResetGame(); }, Theme::Lime);
    m_gameOverButtons.emplace_back(
        "Main menu", layout.At(101, y), size, [this] { MainMenu(); },
        Theme::Pink);
  }
}

void GameplayState::RenderGameOver(const Theme::Canvas &ui) {
  using namespace Theme;
  const bool showTag = m_isNewHighScore && !m_isReplay;
  const ResultsLayout layout(m_app, Scores()->GetScores().size(),
                             m_unlocks.size(), showTag);
  const float s = layout.scale;
  ui.Dialog(m_app->GetFramebufferDimensions(),
            glm::vec2(480, layout.height) * s, s);
  bool sprint = m_mode == GameMode::Sprint;
  bool complete = m_tetrisGame->Completed();
  const std::string heading =
      m_isReplay ? "Replay finished"
                 : (complete ? (sprint ? "Finished!" : "Time up") : "Game over");
  ui.Label(heading, layout.At(0, 44), 34 * s,
           complete || m_isReplay ? Lime : Tint(Cherry, .32f));
  const std::string sub =
      m_isReplay ? ("Player: " + m_replay.playerName)
      : m_personalBest
          ? "New personal best"
          : (sprint ? (complete ? "Finish time" : "Incomplete") : "Final score");
  ui.Label(sub, layout.At(0, 82), 13 * s, m_personalBest ? Lime : Muted,
           "Default");
  ui.Label(sprint ? FormatTime(m_tetrisGame->ElapsedMs())
                  : PaddedNumber(m_tetrisGame->GetScore(), 6),
           layout.At(0, 108), 28 * s, Paper, "Title", 372 * s);

  const float boxTop = showTag ? 190.f : 156.f;
  const auto &game = *m_tetrisGame;
  constexpr std::array captions1{"Lines", "Pieces", "Best combo", "Time"};
  const std::array values1{
      sprint ? (std::to_string(game.GetLinesCleared()) + "/" +
                std::to_string(game.GoalLines()))
             : std::to_string(game.GetLinesCleared()),
      std::to_string(game.Pieces()), std::to_string(game.BestCombo()),
      FormatTime(game.ElapsedMs())};
  ui.Panel(layout.At(0, boxTop), glm::vec2(426, 56) * s, s, Raised, Edge);
  for (int i = 0; i < 4; i++) {
    float x = -159 + 106 * i;
    ui.Label(captions1[i], layout.At(x, boxTop - 13), 10.5f * s, Muted,
             "Default", 92 * s);
    ui.Label(values1[i], layout.At(x, boxTop + 12), 13.5f * s, Paper, "Default",
             92 * s);
    if (i < 3)
      ui.Rect(layout.At(x + 53, boxTop), glm::vec2(1, 28) * s, Edge);
  }

  constexpr std::array captions2{"PPS", "LPM / APM", "Quads / Spins", "Finesse"};
  const std::string rateStr =
      FormatDecimal(game.PiecesPerSec()) + "/s";
  const std::string paceStr =
      FormatDecimal(game.LinesPerMin()) + " / " +
      FormatDecimal(game.AttackPerMin());
  const std::string techStr = std::to_string(game.Quads()) + "Q  " +
                              std::to_string(game.Spins()) + "T" +
                              (game.PerfectClears() > 0
                                   ? ("  " + std::to_string(game.PerfectClears()) + "P")
                                   : "");
  const std::string finStr = std::to_string(game.FinesseFaults()) + " faults";
  const std::array values2{rateStr, paceStr, techStr, finStr};
  const float row2Y = boxTop + 62.f;
  ui.Panel(layout.At(0, row2Y), glm::vec2(426, 56) * s, s, Raised, Edge);
  for (int i = 0; i < 4; i++) {
    float x = -159 + 106 * i;
    ui.Label(captions2[i], layout.At(x, row2Y - 13), 10.5f * s, Muted,
             "Default", 92 * s);
    ui.Label(values2[i], layout.At(x, row2Y + 12), 12.5f * s,
             (i == 3 && game.FinesseFaults() == 0) ? Lime : Pink, "Default",
             98 * s);
    if (i < 3)
      ui.Rect(layout.At(x + 53, row2Y), glm::vec2(1, 28) * s, Edge);
  }

  float header = row2Y + 58.f;
  if (!m_unlocks.empty()) {
    ui.Icon(ICON_FA_STAR, layout.At(-186, header), 17 * s, Lime);
    ui.Label("Unlocked", layout.At(-160, header), 14 * s, Lime, "Title", 0, 0);
    for (auto goal : m_unlocks) {
      header += 22;
      ui.Label(goal, layout.At(-160, header), 12 * s, Paper, "Default", 340 * s,
               0);
    }
    header += 30;
  }
  ui.Icon(ICON_FA_TROPHY, layout.At(-186, header), 19 * s, Pink);
  ui.Label(std::string(ModeName(m_mode)) +
               (sprint ? (" " + std::to_string(game.GoalLines()) + "L") : "") +
               " records",
           layout.At(-160, header), 14 * s, Pink, "Title", 350 * s, 0);
  const auto &scores = Scores()->GetScores();
  for (size_t i = 0; i < std::min<size_t>(scores.size(), 10); ++i) {
    bool current = !m_isReplay && m_isNewHighScore &&
                   int(i + 1) == m_highScorePosition;
    glm::vec4 color = current ? Lime : Paper;
    float y = header + 32 + i * 27;
    if (current)
      ui.Rect(layout.At(0, y), glm::vec2(414, 25) * s, Alpha(Lime, .09f));
    ui.Label(PaddedNumber(int(i + 1), 2), layout.At(-192, y), 12.5f * s,
             current ? Lime : Muted, "Default", 0, 0);
    ui.Label(sprint ? FormatTime(scores[i].score)
                    : PaddedNumber(scores[i].score, 6),
             layout.At(-130, y), 12.5f * s, color, "Default", 125 * s, 0);
    ui.Label(scores[i].name, layout.At(38, y), 12.5f * s,
             current ? Lime : Pink, "Title", 94 * s);
    ui.Label(scores[i].date, layout.At(192, y), 11.5f * s,
             current ? Lime : Muted, "Default", 120 * s, 1);
  }
  DrawButtons(ui, m_gameOverButtons, m_selectedGameOverButton);
}

void GameplayState::UpdateFloatingTexts(float deltaTime) {
  for (auto &floatingText : m_floatingTexts) {
    floatingText.position.y -= 50.0f * m_ui->Scale() * deltaTime;
    floatingText.lifeTime -= deltaTime;
    floatingText.alpha = std::clamp(floatingText.lifeTime, 0.f, 1.f);
  }
  m_floatingTexts.erase(std::remove_if(m_floatingTexts.begin(),
                                       m_floatingTexts.end(),
                                       [](const FloatingText &ft) {
                                         return ft.lifeTime <= 0.0f;
                                       }),
                        m_floatingTexts.end());
}

void GameplayState::UpdateGetReadyPhase(Application *app, float deltaTime) {
  const int before = ReadyCount(m_getReadyTimer);
  m_getReadyTimer -= deltaTime;
  const int count = ReadyCount(m_getReadyTimer);
  if (count != before)
    app->GetAudioManager()->PlayCountdown(count);
  if (m_getReadyTimer <= 0.0f) {
    m_currentPhase = GamePhase::Playing;
  }
}

void GameplayState::FinishRun(Application *app) {
  m_currentPhase = GamePhase::GameOver;
  app->GetAudioManager()->StopMusic();
  app->GetAudioManager()->Play(m_tetrisGame->Completed() ? SFX_ID::Victory
                                                         : SFX_ID::GameOver);
  if (m_isReplay) {
    SetupGameOverUI();
    return;
  }

  auto &game = *m_tetrisGame;
  if (!m_app->runs.Remove(m_mode))
    SDL_Log("Could not remove completed %s save", ModeName(m_mode));

  const auto before = app->profile.stats.Unlocked();
  app->profile.Finish(game);
  const auto after = app->profile.stats.Unlocked();
  for (size_t i = 0; i < after.size(); i++)
    if (after[i] && !before[i])
      m_unlocks.push_back(AchievementGoals[i]);

  const auto savesDir = Paths::HighScores().parent_path();
  if (m_recordReplay) {
    m_lastReplay = m_recorder.Finish(game);
    if (!savesDir.empty()) {
      (void)m_lastReplay.Save(ReplayData::LastPath(savesDir));
    }
  }

  if (m_mode != GameMode::Sprint || game.Completed())
    CheckAndHandleHighScore(m_mode == GameMode::Sprint ? game.ElapsedMs()
                                                       : game.GetScore());

  if (m_personalBest && m_recordReplay && !savesDir.empty()) {
    (void)m_lastReplay.Save(
        ReplayData::BestPath(savesDir, m_mode, game.GoalLines()));
  }

  if (m_personalBest || !m_unlocks.empty())
    m_rewardDelay = 1.05f;
  SetupGameOverUI();
}

void GameplayState::UpdatePlayingPhase(Application *app, float deltaTime) {
  UpdateButtons(m_hudButtons, m_selectedHudButton, deltaTime);

  int currentCombo = m_tetrisGame ? m_tetrisGame->GetComboCount() : 0;
  if (currentCombo > m_lastComboCount) {
    m_comboDisplayScale = 1.5f;
  }
  m_lastComboCount = currentCombo;
  m_comboDisplayScale +=
      (1.0f - m_comboDisplayScale) * std::min(1.f, 8.0f * deltaTime);

  auto &game = *m_tetrisGame;
  m_saved = false;
  m_sinceSave += deltaTime;
  const auto &s = app->profile.settings;
  constexpr float FixedStep = 1.f / 60.f;

  m_simTime = std::min(0.2f, m_simTime + deltaTime);
  if (m_isReplay) {
    const float replayDt = FixedStep;
    while (m_simTime >= FixedStep) {
      for (int step = 0; step < m_replaySpeed && !game.IsGameOver(); ++step) {
        Controls frameCtrl;
        if (!m_replayReader.NextTick(frameCtrl)) {
          game.Update(replayDt);
          if (m_replayReader.Finished() && !game.IsGameOver()) {
            FinishRun(app);
            return;
          }
          break;
        }
        if (game.CanAct() && !Theme::ReducedMotion &&
            frameCtrl.Pressed(Action::Drop) && !frameCtrl.Pressed(Action::Hold))
          EmitHardDropParticles(game.GetGhostPiece());
        TriggerTetrisEffect(m_player.Apply(game, frameCtrl, replayDt,
                                           m_replay.delay, m_replay.rate,
                                           m_replay.sdf));
        TriggerTetrisEffect(game.Update(replayDt));
      }
      if (game.IsGameOver())
        break;
      m_simTime -= FixedStep;
    }
    UpdateScreenShake(deltaTime);
    if (game.IsGameOver()) {
      FinishRun(app);
      return;
    }
  } else {
    while (m_simTime >= FixedStep) {
      Controls frameCtrl = m_controls;
      m_controls.pressed = 0;
      if (game.CanAct() && !Theme::ReducedMotion &&
          frameCtrl.Pressed(Action::Drop) && !frameCtrl.Pressed(Action::Hold))
        EmitHardDropParticles(game.GetGhostPiece());
      if (m_recordReplay) {
        m_recorder.RecordTick(frameCtrl);
      }
      TriggerTetrisEffect(m_player.Apply(game, frameCtrl, FixedStep, s.delay,
                                         s.rate, s.sdf));
      TriggerTetrisEffect(game.Update(FixedStep));

      if (m_pbGhostGame && !m_pbGhostGame->IsGameOver()) {
        Controls gc;
        if (m_pbGhostReader.NextTick(gc)) {
          m_pbGhostInput.Apply(*m_pbGhostGame, gc, FixedStep,
                               m_pbGhostReplay->delay, m_pbGhostReplay->rate,
                               m_pbGhostReplay->sdf);
        }
        m_pbGhostGame->Update(FixedStep);
      }

      m_simTime -= FixedStep;
      if (game.IsGameOver())
        break;
    }
    UpdateScreenShake(deltaTime);
    if (game.IsGameOver()) {
      FinishRun(app);
      return;
    }
  }

  const float danger = m_isReplay ? 0.f : game.DangerLevel();
  if (danger >= 0.75f) {
    app->GetAudioManager()->Play(SFX_ID::Danger);
  }
  float musicPitch = 1.f;
  if (m_mode == GameMode::Marathon || m_mode == GameMode::Daily) {
    musicPitch += std::clamp((game.GetLevel() - 4) * 0.01f, 0.f, 0.06f);
  } else if (m_mode == GameMode::Ultra && game.ElapsedMs() >= 100000) {
    musicPitch +=
        0.05f * std::clamp((game.ElapsedMs() - 100000) / 20000.f, 0.f, 1.f);
  }
  if (danger >= 0.5f) {
    musicPitch += 0.06f * danger;
  }
  app->GetAudioManager()->SetMusicIntensity(musicPitch);
  if (!m_isReplay && m_sinceSave >= 15.f)
    Checkpoint();
}

void GameplayState::CheckAndHandleHighScore(int finalScore) {
  auto *scores = Scores();
  if (!scores->IsHighScore(finalScore))
    return;
  const auto &entries = scores->GetScores();
  m_personalBest = entries.empty() ? finalScore > 0
                   : m_mode == GameMode::Sprint
                       ? finalScore < entries.front().score
                       : finalScore > entries.front().score;
  scores->AddScore(finalScore, m_app->profile.settings.playerName);
  m_isNewHighScore = true;
  m_highScorePosition = scores->GetScorePosition(finalScore);
  scores->Save();
}
