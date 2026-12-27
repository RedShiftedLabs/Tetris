#include "GameplayState.h"
#include "Application.h"
#include "GameStateManager.h"
#include "GuideState.h"
#include "HighScoreManager.h"
#include "Icons.h"
#include "Keys.h"
#include "MainMenuState.h"
#include "OnlineClient.h"
#include "Paths.h"
#include "Random.h"
#include "RenderUtils.h"
#include "Renderer.h"
#include "Seasonal/WinterWorld.h"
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
    : m_config(config), m_mode(m_config.mode) {}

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

GameplayState::~GameplayState() {
  if (m_alive) {
    *m_alive = false;
  }
}

void GameplayState::OnEnter(Application *app) {
  m_app = app;
  if (!m_alive) {
    m_alive = std::make_shared<bool>(true);
  } else {
    *m_alive = true;
  }
  m_ui = std::make_unique<UI>();

  if (!m_tetrisGame) {
    m_tetrisGame = std::make_shared<TetrisGame>(
        m_config.mode, app->GetAudioManager(), m_config.seed, false,
        m_config.startLevel, m_config.targetLines);
  }
  PrepareRun();
}

void GameplayState::OnExit() {
  if (m_alive) {
    *m_alive = false;
  }
  StopTagEdit();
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
  const uint32_t seedKey =
      (m_mode == GameMode::Daily)
          ? (m_config.dailyDate ? m_config.dailyDate : DailySeed())
          : m_tetrisGame->Seed();
  return m_app->GetHighScoreManager(m_mode, seedKey,
                                    m_tetrisGame->GoalLines());
}

bool GameplayState::Back() {
  if (m_editingTag) {
    StopTagEdit();
    SetupGameOverUI();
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
  HighScoreManager::AppendTagInput(m_tagDraft, text);
}

void GameplayState::StopTagEdit() {
  if (m_editingTag) {
    m_editingTag = false;
    if (m_app && m_app->GetWindow()) {
      SDL_StopTextInput(m_app->GetWindow());
    }
  }
}

void GameplayState::CommitTagEdit() {
  if (!Profile::ValidNickname(m_tagDraft)) {
    StopTagEdit();
    m_app->GetAudioManager()->Play(SFX_ID::Error);
    SetupGameOverUI();
    return;
  }
  m_app->profile.settings.playerName = HighScoreManager::SanitizeTag(m_tagDraft);
  const std::string clean = m_app->PlayerNickname();
  m_app->profile.Save();
  if (auto *online = m_app->Online()) {
    online->Sync().NotifySettingsSaved(m_app->profile.settings, false);
  }
  if (m_isNewHighScore && m_highScorePosition > 0) {
    Scores()->RenameEntry(m_highScorePosition, clean);
    Scores()->Save();
    if (auto *online = m_app->Online()) {
      online->Sync().NotifyRecordsChanged(false, false);
    }
  }
  if (!m_lastReplay.Empty()) {
    m_lastReplay.playerName = clean;
    const auto savesDir = Paths::HighScores().parent_path();
    if (!savesDir.empty()) {
      (void)m_lastReplay.Save(ReplayData::LastPath(savesDir));
      if (m_personalBest) {
        const auto bestPath =
            ReplayData::BestPath(savesDir, m_mode, m_tetrisGame->GoalLines());
        if (m_lastReplay.Save(bestPath)) {
          if (auto *online = m_app->Online()) {
            online->Sync().NotifyBestReplayChanged(bestPath.stem().string(),
                                                   false);
          }
        }
      }
    }
  }
  if (auto *online = m_app->Online()) {
    if (online->IsConfigured() && online->IsAuthenticated()) {
      online->RequestSyncNow();
    }
  }
  StopTagEdit();
  m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
  SetupGameOverUI();
}

void GameplayState::HandleInput(Application *app) {
  const auto *input = app->GetInputManager();
  if (m_editingTag && m_currentPhase == GamePhase::GameOver) {
    if (input->IsKeyJustPressed(SDL_SCANCODE_BACKSPACE) && !m_tagDraft.empty()) {
      m_tagDraft.pop_back();
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_V) &&
        (SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
      if (auto *clipboard = SDL_GetClipboardText()) {
        TextInput(clipboard);
        SDL_free(clipboard);
      }
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_RETURN) ||
        input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_SOUTH)) {
      CommitTagEdit();
      return;
    }
    if (!input->IsMouseButtonJustPressed(MouseButtons::LEFT)) {
      return;
    }
    CommitTagEdit();
    if (!m_gameOverButtons.empty() &&
        m_gameOverButtons[0].IsHovered(input->GetMousePositionInFramebuffer(
            app->GetWindowDimensions(), app->GetFramebufferDimensions()))) {
      return;
    }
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
      if (!app->WinterConsumedMouse() &&
          app->GetInputManager()->IsMouseButtonJustPressed(
              MouseButtons::LEFT)) {
        button.onClick();
        break;
      }
    }
  }
}

void GameplayState::Update(Application *app, float deltaTime) {
  if (m_currentPhase != GamePhase::Paused &&
      m_currentPhase != GamePhase::ConfirmRestart) {
    m_particleSystem->Update(deltaTime);
    UpdateFloatingTexts(deltaTime);
    if (m_tetrisGame) {
      float targetInt = std::clamp(
          static_cast<float>(m_tetrisGame->GetLevel() - 1) / 19.f, 0.f, 1.f);
      if (m_tetrisGame->GetComboCount() >= 3) {
        targetInt = std::max(targetInt, 0.45f);
      }
      if (m_mode == GameMode::Ultra && m_tetrisGame->ElapsedMs() >= 90000) {
        targetInt = std::max(
            targetInt,
            std::clamp(
                static_cast<float>(m_tetrisGame->ElapsedMs() - 90000) /
                    30000.f,
                0.35f, 0.95f));
      }
      const float targetDanger =
          m_isReplay ? 0.f : m_tetrisGame->DangerLevel();
      m_arenaIntensity +=
          (targetInt - m_arenaIntensity) * std::min(1.f, deltaTime * 3.5f);
      m_arenaDanger +=
          (targetDanger - m_arenaDanger) * std::min(1.f, deltaTime * 6.f);
    }
    m_ui->Update(deltaTime, *m_tetrisGame);
  }

  switch (m_currentPhase) {
  case GamePhase::GetReady:
    UpdateGetReadyPhase(app, deltaTime);
    break;
  case GamePhase::Playing:
    UpdatePlayingPhase(app, deltaTime);
    break;
  case GamePhase::Paused:
    m_overlayAnim =
        Theme::ReducedMotion ? 1.f : std::min(1.f, m_overlayAnim + deltaTime / 0.18f);
    UpdateButtons(m_pauseButtons, m_selectedPauseButton, deltaTime);
    break;
  case GamePhase::ConfirmRestart:
    m_overlayAnim =
        Theme::ReducedMotion ? 1.f : std::min(1.f, m_overlayAnim + deltaTime / 0.18f);
    UpdateButtons(m_confirmButtons, m_selectedConfirmButton, deltaTime);
    break;
  case GamePhase::GameOver:
    m_overlayAnim =
        Theme::ReducedMotion ? 1.f : std::min(1.f, m_overlayAnim + deltaTime / 0.18f);
    UpdateButtons(m_gameOverButtons, m_selectedGameOverButton, deltaTime);
    if (m_rewardDelay > 0) {
      m_rewardDelay -= deltaTime;
      if (m_rewardDelay <= 0)
        app->GetAudioManager()->Play(SFX_ID::PersonalBest);
    }
    break;
  }
}

void GameplayState::Render(Application *app, Renderer *renderer) {
  glm::vec2 fbSize = app->GetFramebufferDimensions();
  glm::mat4 gameProjection =
      glm::ortho(0.0f, fbSize.x, fbSize.y, 0.0f, -1.0f, 1.0f);

  if (m_currentPhase == GamePhase::Playing && !Theme::ReducedMotion &&
      m_screenShakeTimer > 0.0f) {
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
  ui.Background(fbSize, false, m_arenaIntensity, m_arenaDanger);
  app->RenderWinterBackdrop(fbSize);
  m_ui->RenderBoard({*renderer, ui.fonts, gameProjection},
                    m_isReplay ? 0.f : m_tetrisGame->DangerLevel());
  if (app->profile.settings.showGrid) {
    m_tetrisGame->GetGrid().RenderStaticGrid(Alpha(BoardRim, .45f));
  }
  m_tetrisGame->Render(renderer, ReducedMotion,
                       app->profile.settings.showGhost,
                       app->profile.settings.showDropTrail);
  if (!ReducedMotion)
    m_particleSystem->Render(renderer);
  renderer->EndFrame();

  renderer->BeginFrame(ui.projection);
  const auto &scores = Scores()->GetScores();
  const int pbMs = m_pbGhostReplay ? m_pbGhostReplay->elapsedMs : 0;
  const int pbScore = m_pbGhostReplay ? m_pbGhostReplay->finalScore : 0;
  m_ui->Render(ui, *m_tetrisGame, scores.empty() ? 0 : scores.front().score,
               app->profile.settings.players[0], app->GetInputManager(),
               m_isReplay, m_replaySpeed, m_pbGhostGame.get(), pbMs,
               m_ghostLabel, pbScore);
  DrawButtons(ui, m_hudButtons, m_selectedHudButton);
  const float s = m_ui->Scale();
  const auto center = m_ui->BoardCenter();
  const int combo = m_tetrisGame->GetComboCount();
  if (combo > 1) {
    auto multiplier = std::to_string(m_tetrisGame->ComboPercent());
    multiplier.insert(1, ".");
    ui.Label(std::to_string(combo) + " combo   " + multiplier + "x",
             center + glm::vec2(0, 381 * s),
             13 * s * (ReducedMotion ? 1 : m_comboDisplayScale),
             combo >= 4 ? Pink : Lime, "Title", 324 * s);
  }
  if (!ReducedMotion)
    for (const auto &floating : m_floatingTexts) {
      const float age = std::clamp(1.5f - floating.lifeTime, 0.f, 1.5f);
      const float popT = std::min(1.f, age / 0.14f);
      const float u = popT - 1.f;
      const float popScale =
          0.55f + 0.45f * (1.f + 2.6f * u * u * u + 1.6f * u * u);
      const float fade = floating.alpha * std::min(1.f, age / 0.06f);
      const auto point =
          glm::vec2(floating.position.x, fbSize.y - floating.position.y);
      ui.Label(floating.text, point - glm::vec2(0, 3 * s),
               24 * s * popScale, Alpha(BoardWell, fade), "Title", 336 * s);
      ui.Label(floating.text, point, 24 * s * popScale,
               Alpha(combo > 1 ? Pink : Lime, fade), "Title", 336 * s);
    }

  app->RenderWinterForeground(ui);

  switch (m_currentPhase) {
  case GamePhase::GetReady: {
    int count = ReadyCount(m_getReadyTimer);
    const glm::vec4 colors[]{Lime, Pink, Tint(Blue, .42f), Tint(Cherry, .24f)};
    const float beat =
        count ? m_getReadyTimer - .5f - static_cast<float>(count - 1)
              : 2 * m_getReadyTimer;
    if (!ReducedMotion && beat > 0.02f) {
      const float expand = 1.f - beat;
      const float ringDim = (58.f + 86.f * expand) * s;
      renderer->DrawRoundedPanel(glm::round(center - glm::vec2(ringDim * 0.5f)),
                                 glm::round(glm::vec2(ringDim)), glm::vec4(0.f),
                                 ringDim * 0.5f,
                                 std::max(1.5f, 3.5f * beat * s),
                                 Alpha(colors[count], 0.72f * beat),
                                 ui.projection);
    }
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
  if (m_currentPhase == GamePhase::Playing && !Theme::ReducedMotion &&
      m_screenShakeTimer > 0.0f) {
    m_screenShakeTimer -= deltaTime;
    m_screenShakeIntensity =
        std::max(0.0f, 10.0f * (m_screenShakeTimer / 0.3f));
  } else {
    m_screenShakeTimer = 0.0f;
    m_screenShakeIntensity = 0.0f;
  }
}

void GameplayState::HandleHardDropVisual(const Tetromino &preDrop,
                                         const PlaceResult &res) {
  if (!res.locked || Theme::ReducedMotion || !m_tetrisGame || !m_particleSystem) {
    return;
  }
  const Tetromino &landed = m_tetrisGame->LastLockedPiece();
  const int dropDist = std::max(0, landed.GetY() - preDrop.GetY());
  m_particleSystem->EmitHardDropBurst(m_tetrisGame->GetCell(), landed, dropDist);
  if (m_app->IsWinterActive()) {
    m_particleSystem->EmitWinterLockBurst(m_tetrisGame->GetCell(), landed);
  }
  m_screenShakeTimer = std::max(m_screenShakeTimer, 0.14f);
}

void GameplayState::TriggerTetrisEffect(const PlaceResult &result) {
  if (result.linesCleared == 0) {
    if (result.tSpin || result.tSpinMini) {
      m_app->TriggerBloom(0.16f);
      if (!Theme::ReducedMotion && m_tetrisGame) {
        const auto &cell = m_tetrisGame->GetCell();
        const Tetromino &locked = m_tetrisGame->LastLockedPiece();
        if (m_particleSystem) {
          m_particleSystem->EmitTSpinBurst(cell, locked, result.tSpinMini, 0);
        }
        const float cellSize = cell.GetSize();
        const glm::vec2 offset = cell.GetGridOffsets();
        const float boardW = Grid::WIDTH * cellSize;
        const float clampedRow =
            std::clamp(static_cast<float>(locked.GetY() - Grid::BUFFER_ZONE),
                       2.0f, 17.5f);
        const std::string tag = result.tSpinMini ? "T-SPIN MINI +" : "T-SPIN +";
        m_floatingTexts.push_back(
            {{offset.x + boardW * 0.5f, offset.y + clampedRow * cellSize},
             tag + std::to_string(result.points),
             1.5f,
             1.f});
      }
    }
    return;
  }
  m_app->TriggerBloom(
      result.perfect || result.tSpin || result.tSpinMini ||
              result.linesCleared >= 4
          ? 0.22f
          : 0.12f);
  if (!Theme::ReducedMotion && m_tetrisGame && m_particleSystem) {
    if (result.tSpin || result.tSpinMini) {
      m_particleSystem->EmitTSpinBurst(m_tetrisGame->GetCell(),
                                       m_tetrisGame->LastLockedPiece(),
                                       result.tSpinMini, result.linesCleared);
    }
    m_particleSystem->EmitLineClearBurst(
        m_tetrisGame->GetCell(), result, m_tetrisGame->GetComboCount());
    if (m_app->IsWinterActive()) {
      m_particleSystem->EmitIceLineShatter(
          m_tetrisGame->GetCell(), result, m_tetrisGame->GetComboCount());
      if (result.linesCleared >= 4 || result.perfect) {
        const auto &c = m_tetrisGame->GetCell();
        const float cs = c.GetSize();
        const glm::vec2 off = c.GetGridOffsets();
        m_particleSystem->EmitWinterFirework(
            {off.x + Grid::WIDTH * cs * 0.5f,
             off.y + Grid::VISIBLE_HEIGHT * cs * 0.42f},
            cs / 30.0f);
        m_app->GetAudioManager()->TriggerDuck(0.38f, 0.35f);
      }
      m_app->GetAudioManager()->Play(SFX_ID::IceCrack);
      m_crystalClearedThisRun = true;
    }
  } else if (result.linesCleared > 0 && m_app->IsWinterActive()) {
    m_crystalClearedThisRun = true;
    m_app->GetAudioManager()->Play(SFX_ID::IceCrack);
  }

  if (!Theme::ReducedMotion && result.linesCleared > 0) {
    const auto &cell = m_tetrisGame->GetCell();
    const float cellSize = cell.GetSize();
    const glm::vec2 gridOffset = cell.GetGridOffsets();

    float avgLineY = 0.0f;
    for (int lineIndex : result.clearedLineIndices) {
      avgLineY +=
          gridOffset.y +
          (static_cast<float>(lineIndex - Grid::BUFFER_ZONE) * cellSize);
    }
    avgLineY /= static_cast<float>(result.clearedLineIndices.size());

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

  if (result.perfect || result.linesCleared >= 4 ||
      (result.tSpin && result.linesCleared >= 2)) {
    m_screenShakeTimer = 0.3f;
    m_screenShakeIntensity = 10.0f;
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
  if (!m_saved) {
    SDL_Log("Could not save %s run", ModeName(m_mode));
  } else if (m_app && m_app->Online()) {
    m_app->Online()->Sync().NotifyCheckpointChanged(m_mode, false);
  }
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
  m_crystalClearedThisRun = false;
  StopTagEdit();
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
  m_arenaIntensity = std::clamp(
      static_cast<float>(m_tetrisGame->GetLevel() - 1) / 19.f, 0.f, 1.f);
  m_arenaDanger = 0.0f;
  m_selectedGameOverButton = 0;
  m_selectedHudButton = -1;
  m_isNewHighScore = false;
  m_highScorePosition = 0;
  m_lastReplay = {};

  m_pbGhostReplay.reset();
  m_pbGhostGame.reset();
  m_pbGhostInput = {};
  m_ghostLabel =
      m_config.ghostLabel.empty() ? "PB GHOST" : m_config.ghostLabel;
  m_lbSubmitState = LbSubmitState::None;
  m_lbSubmitStatus.clear();
  ++m_lbSubmitToken;

  if (m_isReplay) {
    m_replaySpeed = 1;
    m_replayReader.Reset(m_replay);
    m_currentPhase = GamePhase::Playing;
    m_getReadyTimer = 0.0f;
    m_app->GetAudioManager()->StartRun(
        0, AudioManager::TrackForMode(m_mode, m_app->IsWinterActive(),
                                      m_app->profile.settings.musicMode));
  } else {
    m_app->ResetLiveAchievements();
    if (m_resumed && m_tetrisGame) {
      m_app->CheckLiveAchievements(*m_tetrisGame, {}, true);
    }
    m_startAchievements = m_app->profile.stats.Unlocked();
    if (m_recordReplay) {
      const auto &cfg = m_app->profile.settings;
      m_recorder.Begin(*m_tetrisGame, cfg.delay, cfg.rate, cfg.sdf,
                       m_app->PlayerNickname());
    }
    if (m_config.ghostReplay && !m_config.ghostReplay->Empty() &&
        m_mode != GameMode::Zen && !IsVersus(m_mode)) {
      m_pbGhostReplay = *m_config.ghostReplay;
      m_pbGhostGame = std::make_unique<TetrisGame>(
          m_pbGhostReplay->mode, nullptr, m_pbGhostReplay->seed, false,
          m_pbGhostReplay->startLevel, m_pbGhostReplay->targetLines);
      m_pbGhostReader.Reset(*m_pbGhostReplay);
    } else if (m_mode == GameMode::Sprint && m_config.ghostRacer) {
      const auto savesDir = Paths::HighScores().parent_path();
      if (auto pb = ReplayData::Load(ReplayData::BestPath(
              savesDir, GameMode::Sprint, m_tetrisGame->GoalLines()))) {
        if (pb->targetLines == m_tetrisGame->GoalLines() && !pb->Empty()) {
          m_pbGhostReplay = std::move(pb);
          m_pbGhostGame = std::make_unique<TetrisGame>(
              GameMode::Sprint, nullptr, m_pbGhostReplay->seed, false,
              m_pbGhostReplay->startLevel, m_pbGhostReplay->targetLines);
          m_pbGhostReader.Reset(*m_pbGhostReplay);
          m_ghostLabel = "PB GHOST";
        }
      }
    }
    m_currentPhase = GamePhase::GetReady;
    m_getReadyTimer = 3.5f;
    m_app->GetAudioManager()->StartRun(
        ReadyCount(m_getReadyTimer),
        AudioManager::TrackForMode(m_mode, m_app->IsWinterActive(),
                                   m_app->profile.settings.musicMode));
  }

  auto dims = m_app->GetFramebufferDimensions();
  OnResize(static_cast<int>(dims.x), static_cast<int>(dims.y));
}

void GameplayState::PauseGame() {
  if (m_currentPhase == GamePhase::Playing ||
      m_currentPhase == GamePhase::GetReady) {
    m_controls = {};
    Checkpoint();
    m_beforePause = m_currentPhase;
    m_currentPhase = GamePhase::Paused;
    m_overlayAnim = Theme::ReducedMotion ? 1.f : 0.f;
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
  m_overlayAnim = Theme::ReducedMotion ? 1.f : 0.f;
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

void GameplayState::RenderPauseOverlay(const Theme::Canvas &baseUi) {
  const auto screen = m_app->GetFramebufferDimensions();
  const float inv = 1.f - m_overlayAnim;
  const float ease = Theme::ReducedMotion ? 1.f : (1.f - inv * inv * inv);
  baseUi.Rect(screen * .5f, screen, Theme::Alpha(Theme::Ink, .84f * ease));
  const Theme::Canvas ui{
      baseUi.renderer, baseUi.fonts,
      Theme::ModalPopProjection(baseUi.projection, screen * .5f, m_overlayAnim)};
  float s = Theme::Fit(screen, 464, 620);
  ui.Dialog(screen, glm::vec2(396, 512) * s, s, 1.f, false);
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

void GameplayState::RenderConfirmOverlay(const Theme::Canvas &baseUi) {
  const auto screen = m_app->GetFramebufferDimensions();
  const float inv = 1.f - m_overlayAnim;
  const float ease = Theme::ReducedMotion ? 1.f : (1.f - inv * inv * inv);
  baseUi.Rect(screen * .5f, screen, Theme::Alpha(Theme::Ink, .84f * ease));
  const Theme::Canvas ui{
      baseUi.renderer, baseUi.fonts,
      Theme::ModalPopProjection(baseUi.projection, screen * .5f, m_overlayAnim)};
  float s = Theme::Fit(screen, 480, 560);
  ui.Dialog(screen, glm::vec2(420, 240) * s, s, 1.f, false);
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
  float scale = 1.f;
  float height = 0.f;
  float tagY = 0.f;
  float boxTop = 0.f;
  float row2Y = 0.f;
  float unlockY = 0.f;
  float headerY = 0.f;
  float buttonY = 0.f;
  glm::vec2 center{};
  ResultsLayout(Application *app, size_t count, size_t unlocks, bool showTag,
                bool hasStatus) {
    const auto screen = app->GetFramebufferDimensions();
    const size_t shown = std::min<size_t>(count, 10);

    const float statusExtra = hasStatus ? 24.f : 0.f;
    tagY = 148.f + statusExtra;
    boxTop = (showTag ? 204.f : 162.f) + statusExtra;
    row2Y = boxTop + 64.f;
    unlockY = row2Y + 56.f;
    headerY =
        unlockY + (unlocks ? (34.f + static_cast<float>(unlocks) * 22.f) : 0.f);
    const float listBottom =
        shown > 0 ? (headerY + 32.f + static_cast<float>(shown - 1) * 27.f +
                     14.f)
                  : (headerY + 18.f);
    buttonY = listBottom + 46.f;
    height = buttonY + 52.f;
    scale = Theme::Fit(screen, 534, std::max(740.f, height + 54.f));
    center = screen * .5f;
  }
  [[nodiscard]] glm::vec2 At(float x, float fromTop) const {
    return center + glm::vec2(x, height * .5f - fromTop) * scale;
  }
};
} // namespace

void GameplayState::SetupGameOverUI() {
  const bool showTag = m_isNewHighScore && !m_isReplay;
  const bool hasStatus = !m_isReplay && !m_lbSubmitStatus.empty();
  const ResultsLayout layout(
      m_app, Scores()->GetScores().size(),
      m_unlocks.size() > 4 ? 5 : m_unlocks.size(), showTag, hasStatus);
  const float s = layout.scale;
  m_gameOverButtons.clear();
  const float y = layout.buttonY;
  const bool canWatchReplay = !m_isReplay && !m_lastReplay.Empty();

  if (showTag) {
    const std::string tagBtn =
        m_editingTag
            ? ("Nickname: " + (m_tagDraft.empty() ? "_" : m_tagDraft + "_") +
               "  [Enter]")
            : ("Nickname: " + m_app->PlayerNickname() + "  (Edit)");
    m_gameOverButtons.emplace_back(
        tagBtn.c_str(), layout.At(0, layout.tagY), glm::vec2(360, 34) * s,
        [this] {
          if (m_editingTag) {
            CommitTagEdit();
          } else {
            m_editingTag = true;
            const auto &name = m_app->profile.settings.playerName;
            m_tagDraft = name == "YOU" ? "" : name;
            SDL_StartTextInput(m_app->GetWindow());
            m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
            SetupGameOverUI();
          }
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

void GameplayState::RenderGameOver(const Theme::Canvas &baseUi) {
  using namespace Theme;
  const auto screen = m_app->GetFramebufferDimensions();
  const float inv = 1.f - m_overlayAnim;
  const float ease = ReducedMotion ? 1.f : (1.f - inv * inv * inv);
  baseUi.Rect(screen * .5f, screen, Alpha(Ink, .84f * ease));
  const Canvas ui{
      baseUi.renderer, baseUi.fonts,
      ModalPopProjection(baseUi.projection, screen * .5f, m_overlayAnim)};
  const bool showTag = m_isNewHighScore && !m_isReplay;
  const bool hasStatus = !m_isReplay && !m_lbSubmitStatus.empty();
  const ResultsLayout layout(
      m_app, Scores()->GetScores().size(),
      m_unlocks.size() > 4 ? 5 : m_unlocks.size(), showTag, hasStatus);
  const float s = layout.scale;
  ui.Dialog(screen, glm::vec2(480, layout.height) * s, s, 1.f, false);
  bool sprint = m_mode == GameMode::Sprint;
  bool complete = m_tetrisGame->Completed();
  const std::string heading =
      m_isReplay ? "Replay finished"
                 : (complete ? (sprint ? "Finished!" : "Time up") : "Game over");
  ui.Label(heading, layout.At(0, 42), 34 * s,
           complete || m_isReplay ? Lime : Tint(Cherry, .32f));
  const std::string sub =
      m_isReplay ? ("Player: " + m_replay.playerName)
      : m_personalBest
          ? "New personal best"
          : (sprint ? (complete ? "Finish time" : "Incomplete") : "Final score");
  ui.Label(sub, layout.At(0, 76), 13 * s, m_personalBest ? Lime : Muted,
           "Default");
  ui.Label(sprint ? FormatTime(m_tetrisGame->ElapsedMs())
                  : PaddedNumber(m_tetrisGame->GetScore(), 6),
           layout.At(0, 104), 28 * s, Paper, "Title", 372 * s);
  if (hasStatus) {
    glm::vec4 statusCol = Muted;
    switch (m_lbSubmitState) {
    case LbSubmitState::Pending:
      statusCol = Tint(Blue, 0.35f);
      break;
    case LbSubmitState::Verified:
      statusCol = Lime;
      break;
    case LbSubmitState::Failed:
      statusCol = HolidayGold;
      break;
    case LbSubmitState::LocalOnly:
    case LbSubmitState::None:
      statusCol = Muted;
      break;
    }
    ui.Label(m_lbSubmitStatus, layout.At(0, 136), 11.5f * s, statusCol,
             "Default", 420 * s);
  }

  const float boxTop = layout.boxTop;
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
    auto x = static_cast<float>(-159 + 106 * i);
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
  const float row2Y = layout.row2Y;
  ui.Panel(layout.At(0, row2Y), glm::vec2(426, 56) * s, s, Raised, Edge);
  for (int i = 0; i < 4; i++) {
    auto x = static_cast<float>(-159 + 106 * i);
    ui.Label(captions2[i], layout.At(x, row2Y - 13), 10.5f * s, Muted,
             "Default", 92 * s);
    ui.Label(values2[i], layout.At(x, row2Y + 12), 12.5f * s,
             (i == 3 && game.FinesseFaults() == 0) ? Lime : Pink, "Default",
             98 * s);
    if (i < 3)
      ui.Rect(layout.At(x + 53, row2Y), glm::vec2(1, 28) * s, Edge);
  }

  if (!m_unlocks.empty()) {
    float uy = layout.unlockY;
    ui.Icon(ICON_FA_STAR, layout.At(-186, uy), 17 * s, Lime);
    ui.Label("Unlocked", layout.At(-160, uy), 14 * s, Lime, "Title", 0, 0);
    const size_t inlineLimit = m_unlocks.size() > 4 ? 4 : m_unlocks.size();
    for (size_t i = 0; i < inlineLimit; ++i) {
      uy += 22;
      ui.Label(m_unlocks[i], layout.At(-160, uy), 12 * s, Paper, "Default",
               340 * s, 0);
    }
    if (m_unlocks.size() > 4) {
      uy += 22;
      ui.Label("+ " + std::to_string(m_unlocks.size() - 4) +
                   " more in Achievements",
               layout.At(-160, uy), 11.5f * s, Muted, "Default", 340 * s, 0);
    }
  }
  const float header = layout.headerY;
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
    float y = header + 32 + static_cast<float>(i) * 27;
    if (current)
      ui.Rect(layout.At(0, y), glm::vec2(414, 25) * s, Alpha(Lime, .09f));
    ui.Label(PaddedNumber(int(i + 1), 2), layout.At(-192, y), 12.5f * s,
             current ? Lime : Muted, "Default", 0, 0);
    ui.Label(sprint ? FormatTime(scores[i].score)
                    : PaddedNumber(scores[i].score, 6),
             layout.At(-130, y), 12.5f * s, color, "Default", 115 * s, 0);
    ui.Label(scores[i].name, layout.At(38, y), 12.5f * s,
             current ? Lime : Pink, "Title", 108 * s);
    ui.Label(scores[i].date, layout.At(192, y), 11.5f * s,
             current ? Lime : Muted, "Default", 110 * s, 1);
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
  m_overlayAnim = Theme::ReducedMotion ? 1.f : 0.f;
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

  AchievementContext finCtx{};
  finCtx.finished = true;
  finCtx.crystalLineCleared = m_crystalClearedThisRun;
  app->CheckLiveAchievements(game, finCtx);
  app->PopulateSeasonalAchievementCtx(finCtx);
  app->profile.Finish(game, false, &finCtx);

  Statistics runDelta{};
  runDelta.runs = 1;
  runDelta.lines = game.GetLinesCleared();
  runDelta.pieces = game.Pieces();
  runDelta.quads = game.Quads();
  runDelta.doubles = game.Doubles();
  runDelta.triples = game.Triples();
  runDelta.spins = game.Spins();
  runDelta.tSpinDoubles = game.TSpinDoubles();
  runDelta.perfects = game.PerfectClears();
  runDelta.combo = game.BestCombo();
  runDelta.sprints =
      (game.Mode() == GameMode::Sprint && game.Completed()) ? 1 : 0;
  runDelta.holds = game.Holds();
  runDelta.drops = game.HardDrops();
  runDelta.flips180 = game.Flips180();
  runDelta.garbageCanceled = finCtx.versusGarbageCanceled;
  runDelta.timeMs = game.ElapsedMs();
  runDelta.unlockedBits = app->profile.stats.unlockedBits;

  const auto after = app->profile.stats.Unlocked();
  for (size_t i = 0; i < after.size(); i++)
    if (after[i] && !m_startAchievements[i])
      m_unlocks.push_back(kAchievementDefs[i].title);

  const auto savesDir = Paths::HighScores().parent_path();
  if (m_recordReplay) {
    m_lastReplay = m_recorder.Finish(game);
    // The nickname can change in Settings while a run is paused.
    m_lastReplay.playerName = app->PlayerNickname();
    if (!savesDir.empty()) {
      (void)m_lastReplay.Save(ReplayData::LastPath(savesDir));
    }
  }

  if (m_mode != GameMode::Sprint || game.Completed())
    CheckAndHandleHighScore(m_mode == GameMode::Sprint ? game.ElapsedMs()
                                                       : game.GetScore());

  std::string bestReplaySlotKey;
  if (m_personalBest && m_recordReplay && !savesDir.empty()) {
    const auto bestPath =
        ReplayData::BestPath(savesDir, m_mode, game.GoalLines());
    if (m_lastReplay.Save(bestPath)) {
      bestReplaySlotKey = bestPath.stem().string();
    }
  }

  if (auto *online = app->Online()) {
    online->Sync().QueueStatsEvent(runDelta, false);
    if (m_isNewHighScore) {
      online->Sync().NotifyRecordsChanged(false, false);
    }
    if (!bestReplaySlotKey.empty()) {
      online->Sync().NotifyBestReplayChanged(bestReplaySlotKey, false);
    }
    if (online->IsConfigured() && online->IsAuthenticated()) {
      online->RequestSyncNow();
    }
  }

  const bool isRankedMode =
      (m_mode == GameMode::Marathon || m_mode == GameMode::Sprint ||
       m_mode == GameMode::Ultra || m_mode == GameMode::Daily);
  if (!m_recordReplay) {
    m_lbSubmitState = LbSubmitState::LocalOnly;
    m_lbSubmitStatus = "Unranked · Resumed run";
  } else if (!isRankedMode) {
    m_lbSubmitState = LbSubmitState::LocalOnly;
    m_lbSubmitStatus = "Local only · Unranked mode";
  } else {
    const bool scoreEligible =
        (m_mode == GameMode::Sprint ? game.Completed() : game.GetScore() > 0);
    const bool dailyEligible =
        (m_mode != GameMode::Daily || m_config.dailyServerVerified);
    const bool spanTickEligible =
        !m_lastReplay.Empty() && m_lastReplay.TotalTicks() <= 72000u &&
        m_lastReplay.spans.size() <= 60000u;
    std::vector<uint8_t> serializedReplay;
    bool sizeEligible = false;
    if (scoreEligible && dailyEligible && spanTickEligible) {
      serializedReplay = ReplayData::SerializeBytes(m_lastReplay);
      sizeEligible =
          !serializedReplay.empty() && serializedReplay.size() <= 262144u;
    }

    auto *online = app->Online();
    if (!scoreEligible) {
      m_lbSubmitState = LbSubmitState::LocalOnly;
      m_lbSubmitStatus = (m_mode == GameMode::Sprint)
                             ? "Unranked · Incomplete Sprint"
                             : "Unranked · Score 0";
    } else if (!dailyEligible) {
      m_lbSubmitState = LbSubmitState::LocalOnly;
      m_lbSubmitStatus = "Local only · Offline/past Daily seed";
    } else if (!spanTickEligible || !sizeEligible) {
      m_lbSubmitState = LbSubmitState::LocalOnly;
      m_lbSubmitStatus = "Local only · Replay exceeds 256 KB / 20m limit";
    } else if (!online || !online->IsConfigured()) {
      m_lbSubmitState = LbSubmitState::LocalOnly;
      m_lbSubmitStatus = "Local only · Offline";
    } else if (!online->IsAuthenticated()) {
      m_lbSubmitState = LbSubmitState::LocalOnly;
      m_lbSubmitStatus = "Local only · Sign in for global rank";
    } else {
      m_lbSubmitState = LbSubmitState::Pending;
      m_lbSubmitStatus = "Submitting replay...";
      const uint64_t token = ++m_lbSubmitToken;
      online->Leaderboards().SubmitReplayBytes(
          serializedReplay,
          [this, alive = m_alive, token, mode = m_mode](
              bool ok, Online::ReplaySubmitResult res,
              Online::OnlineNotice notice) {
            if (!*alive || token != m_lbSubmitToken) {
              return;
            }
            if (ok && res.accepted) {
              m_lbSubmitState = LbSubmitState::Verified;
              if (mode == GameMode::Daily && res.rankDaily) {
                m_lbSubmitStatus =
                    std::string(res.pbDaily ? "New PB · Daily #"
                                            : "Verified · Daily #") +
                    std::to_string(*res.rankDaily);
              } else if (res.pbAllTime && res.rankAllTime) {
                m_lbSubmitStatus =
                    "New PB · Global #" + std::to_string(*res.rankAllTime);
              } else if (res.rankAllTime) {
                m_lbSubmitStatus =
                    "Verified · Global #" + std::to_string(*res.rankAllTime);
              } else {
                m_lbSubmitStatus = "Verified on global leaderboard";
              }
            } else {
              m_lbSubmitState = LbSubmitState::Failed;
              if (notice.IsQuotaShed()) {
                m_lbSubmitStatus = "Quota limit — saved locally";
              } else {
                m_lbSubmitStatus = "Submission failed — saved locally";
              }
            }
          });
    }
  }

  if (m_personalBest) {
    m_rewardDelay = 1.05f;
    if (app->IsWinterActive()) {
      app->GetAudioManager()->Play(SFX_ID::WinterFanfare);
      app->GetAudioManager()->TriggerDuck(0.45f, 0.50f);
      if (!Theme::ReducedMotion && m_particleSystem && m_tetrisGame) {
        const auto &c = m_tetrisGame->GetCell();
        const float cs = c.GetSize();
        const glm::vec2 off = c.GetGridOffsets();
        m_particleSystem->EmitWinterFirework(
            {off.x + Grid::WIDTH * cs * 0.5f,
             off.y + Grid::VISIBLE_HEIGHT * cs * 0.38f},
            cs / 26.0f);
      }
    }
  }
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
        const bool willDrop = game.CanAct() && frameCtrl.Pressed(Action::Drop) &&
                              !frameCtrl.Pressed(Action::Hold);
        const Tetromino preDrop = game.Current();
        const PlaceResult applyRes = m_player.Apply(
            game, frameCtrl, replayDt, m_replay.delay, m_replay.rate,
            m_replay.sdf);
        if (willDrop)
          HandleHardDropVisual(preDrop, applyRes);
        TriggerTetrisEffect(applyRes);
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
      const bool willDrop = game.CanAct() && frameCtrl.Pressed(Action::Drop) &&
                            !frameCtrl.Pressed(Action::Hold);
      const Tetromino preDrop = game.Current();
      if (m_recordReplay) {
        m_recorder.RecordTick(frameCtrl);
      }
      const PlaceResult applyRes =
          m_player.Apply(game, frameCtrl, FixedStep, s.delay, s.rate, s.sdf);
      if (willDrop)
        HandleHardDropVisual(preDrop, applyRes);
      TriggerTetrisEffect(applyRes);
      TriggerTetrisEffect(game.Update(FixedStep));
      AchievementContext liveCtx{};
      liveCtx.crystalLineCleared = m_crystalClearedThisRun;
      app->CheckLiveAchievements(game, liveCtx);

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
    musicPitch +=
        std::clamp(static_cast<float>(game.GetLevel() - 4) * 0.01f, 0.f, 0.06f);
  } else if (m_mode == GameMode::Ultra && game.ElapsedMs() >= 100000) {
    musicPitch += 0.05f * std::clamp(
                              static_cast<float>(game.ElapsedMs() - 100000) /
                                  20000.f,
                              0.f, 1.f);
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
  scores->AddScore(finalScore, m_app->PlayerNickname(),
                   m_tetrisGame->GetLinesCleared(), m_tetrisGame->GetLevel(),
                   m_tetrisGame->ElapsedMs());
  m_isNewHighScore = true;
  m_highScorePosition = scores->GetScorePosition(finalScore);
  scores->Save();
}

void GameplayState::GatherWinterObstacles(Seasonal::WinterWorld &world) const {
  if (!m_app) {
    return;
  }
  if (m_ui) {
    m_ui->GatherWinterObstacles(world, m_pbGhostGame != nullptr);
  }
  uint32_t id = 20;
  for (const auto &b : m_hudButtons) {
    world.RegisterObstacle({b.center, b.size, true, true, false, id++});
  }
  if (m_ui) {
    const float halfW = 415.0f * m_ui->Scale();
    world.ConfigureSceneDecor(Seasonal::DecorSceneKind::Gameplay,
                              m_app->GetFramebufferDimensions(), halfW);
  }
}
