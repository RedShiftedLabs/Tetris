#include "GameplayState.h"
#include "Application.h"
#include "GameStateManager.h"
#include "HighScoreManager.h"
#include "Icons.h"

#include "Keys.h"
#include "MainMenuState.h"
#include "Random.h"
#include "RenderUtils.h"
#include "Renderer.h"
#include "SettingsState.h"
#include "TetrisGame.h"
#include <algorithm>
#include <cmath>

void GameplayState::OnEnter(Application *app) {
  m_app = app;

  m_ui = std::make_unique<UI>();

  if (!m_tetrisGame)
    m_tetrisGame = std::make_shared<TetrisGame>(m_mode, app->GetAudioManager());
  PrepareRun();

  m_app->GetAudioManager()->Play(Music_ID::GameBGM);
}

void GameplayState::OnExit() {
  if (!m_saved && !m_tetrisGame->IsGameOver())
    Checkpoint();
  m_app->GetAudioManager()->StopMusic();
  if (m_app != nullptr) {
    if (auto *renderer = m_app->GetRenderer()) {
      renderer->ClearBlockTextureCache();
    }
  }
}

HighScoreManager *GameplayState::Scores() const {
  return m_app->GetHighScoreManager(m_mode, m_tetrisGame->Seed());
}
bool GameplayState::Back() {
  if (m_currentPhase == GamePhase::Paused)
    ResumeGame();
  else if (m_currentPhase == GamePhase::GameOver)
    MainMenu();
  else
    PauseGame();
  return true;
}
void GameplayState::HandleInput(Application *app) {
  auto controls =
      Controls::Read(*app->GetInputManager(), app->profile.settings);
  if (m_currentPhase == GamePhase::GameOver) {
    HandleMenuInput(app, m_gameOverButtons, m_selectedGameOverButton);
  } else if (controls.Pressed(Action::Pause))
    Back();
  else if (m_currentPhase == GamePhase::Paused) {
    HandleMenuInput(app, m_pauseButtons, m_selectedPauseButton);
  } else if (controls.Pressed(Action::Restart))
    ResetGame();
  else if (m_currentPhase == GamePhase::Playing) {
    HandleHudInput(app);
    if (m_currentPhase == GamePhase::Playing)
      m_controls = controls;
  }
}

void GameplayState::HandleMenuInput(Application *app,
                                    std::vector<Button> &buttons,
                                    int &selectedButton) {
  auto dims = app->GetFramebufferDimensions();
  auto winDims = app->GetWindowDimensions();
  app->GetInputManager()->HandleMenuNavigation(buttons, selectedButton, winDims,
                                               dims);
}

void GameplayState::HandleHudInput(Application *app) {
  glm::vec2 windowSize = app->GetWindowDimensions();
  glm::vec2 fbSize = app->GetFramebufferDimensions();

  glm::vec2 convertedMousePos =
      app->GetInputManager()->GetMousePositionInFramebuffer(windowSize, fbSize);

  m_selectedHudButton = -1; // Reset selection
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
  case GamePhase::GameOver:
    UpdateButtons(m_gameOverButtons, m_selectedGameOverButton, deltaTime);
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
  m_ui->RenderBoard({*renderer, ui.fonts, gameProjection});
  m_tetrisGame->GetGrid().RenderStaticGrid(Alpha(Edge, .65f));
  m_tetrisGame->Render(renderer, ReducedMotion);
  if (!ReducedMotion)
    m_particleSystem->Render(renderer);
  renderer->EndFrame();

  renderer->BeginFrame(ui.projection);
  const auto &scores = Scores()->GetScores();
  m_ui->Render(ui, *m_tetrisGame, scores.empty() ? 0 : scores.front().score,
               app->profile.settings.players[0]);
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
    int count = static_cast<int>(std::ceil(m_getReadyTimer - .5f));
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

    // Emit burst of particles
    for (int i = 0; i < 5; ++i) {
      Particle p;
      p.position = {posX, posY};

      // Random velocity upwards/outwards
      float angle = Random::Float(0.0f, 6.28f); // 2*PI
      float speed = Random::Float(50.0f, 150.0f);
      p.velocity = {std::cos(angle) * speed,
                    (std::sin(angle) * speed) - 100.0f}; // Bias upwards

      p.color = TetrisCell::PieceColor(piece.GetColor());
      p.life = Random::Float(0.15f, 0.32f);
      p.size = Random::Float(3.0f, 6.0f);

      m_particleSystem->Emit(p);
    }
  }

  // Screen shake
  m_screenShakeTimer = 0.2f;
}

void GameplayState::TriggerTetrisEffect(const PlaceResult &result) {
  if (result.linesCleared == 0) {
    if (result.tSpin && !Theme::ReducedMotion) {
      auto center = m_ui->BoardCenter();
      center.y = m_app->GetFramebufferDimensions().y - center.y;
      m_floatingTexts.push_back(
          {center, "T-SPIN +" + std::to_string(result.points), 1.5f, 1.f});
    }
    return;
  }
  if (!Theme::ReducedMotion)
    EmitLineClearParticles(result);

  // Spawn floating score text with combo awareness
  if (!Theme::ReducedMotion && result.linesCleared > 0) {
    const auto &cell = m_tetrisGame->GetCell();
    const float cellSize = cell.GetSize();
    const glm::vec2 gridOffset = cell.GetGridOffsets();

    // Calculate center position of cleared lines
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
    else if (result.tSpin)
      ft.text += " T-SPIN!";
    else if (result.linesCleared == 4)
      ft.text += " TETRIS!";
    if (result.backToBack)
      ft.text += " B2B";
    ft.lifeTime = 1.5f;
    ft.alpha = 1.0f;
    m_floatingTexts.push_back(ft);
  }

  // Calculate pitch based on lines cleared and combo
  float linePitch =
      1.0f + ((result.linesCleared - 1) * 0.1f); // 1.0x → 1.3x for 1-4 lines
  int comboCount = m_tetrisGame ? m_tetrisGame->GetComboCount() : 0;
  float comboPitch =
      1.0f + (std::min(comboCount - 1, 10) * 0.05f); // Max +50% from combo
  float finalPitch = std::min(linePitch * comboPitch, 1.8f); // Cap at 1.8x

  // Play line clear sound with pitch variation
  if (result.linesCleared >= 4) { // Tetris!
    m_app->GetAudioManager()->PlayWithPitch(SFX_ID::Tetris, finalPitch);
    m_screenShakeTimer = 0.3f;
    m_screenShakeIntensity = 10.0f;
  } else {
    m_app->GetAudioManager()->PlayWithPitch(SFX_ID::SingleLine, finalPitch);
  }
}

void GameplayState::EmitLineClearParticles(const PlaceResult &result) {
  if (result.linesCleared == 0 || !m_tetrisGame || !m_particleSystem) {
    return;
  }

  const auto &cell = m_tetrisGame->GetCell();
  const float cellSize = cell.GetSize();
  const glm::vec2 gridOffset = cell.GetGridOffsets();

  // Increase particles based on combo
  int comboCount = m_tetrisGame->GetComboCount();
  float comboMultiplier =
      1.0f + (std::min(comboCount - 1, 5) * 0.2f); // Up to 2x at combo 5+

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
  SetupGameOverUI();
  SetupHudUI();
}

void GameplayState::Checkpoint() {
  m_saved = m_app->runs.Save(*m_tetrisGame);
  m_sinceSave = 0;
  if (!m_saved)
    SDL_Log("Could not save %s run", ModeName(m_mode));
}

void GameplayState::ResetGame() {
  m_app->runs.Remove(m_mode);
  m_tetrisGame->Reset();
  PrepareRun();
}

void GameplayState::PrepareRun() {
  m_saved = false;
  m_sinceSave = 0;
  m_personalBest = false;
  m_unlocks.clear();
  m_particleSystem = std::make_unique<ParticleSystem>();
  m_controls = {};
  m_player = {};
  m_ui->Reset();
  m_floatingTexts.clear();
  m_screenShakeTimer = m_screenShakeIntensity = 0;
  m_lastComboCount = 0;
  m_comboDisplayScale = 1;
  m_selectedGameOverButton = 0;
  m_selectedHudButton = -1;
  m_isNewHighScore = false;
  m_highScorePosition = 0;
  m_currentPhase = GamePhase::GetReady;
  m_getReadyTimer = 3.5f;
  auto dims = m_app->GetFramebufferDimensions();
  OnResize(dims.x, dims.y);
}

void GameplayState::PauseGame() {
  if (m_currentPhase == GamePhase::Playing ||
      m_currentPhase == GamePhase::GetReady) {
    m_controls = {};
    m_player = {};
    Checkpoint();
    m_beforePause = m_currentPhase;
    m_currentPhase = GamePhase::Paused;
    m_selectedHudButton = -1;
    m_selectedPauseButton = 0;
    m_app->GetAudioManager()->Play(SFX_ID::Pause);
  }
}

void GameplayState::ResumeGame() {
  if (m_currentPhase == GamePhase::Paused) {
    m_currentPhase = m_beforePause;
    m_app->GetAudioManager()->Play(SFX_ID::Resume);
  }
}

void GameplayState::OpenSettings() {
  PauseGame();
  m_app->GetStateManager()->PushState(std::make_unique<SettingsState>());
}

void GameplayState::MainMenu() {
  m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
  m_app->GetStateManager()->ChangeState(std::make_unique<MainMenuState>());
}

void GameplayState::SetupPauseUI() {
  const auto screen = m_app->GetFramebufferDimensions();
  float s = Theme::Fit(screen, 464, 592);
  auto at = [&](float y) { return screen * .5f + glm::vec2(0, y * s); };
  auto size = glm::vec2(304, 54) * s;
  m_pauseButtons.clear();
  m_pauseButtons.emplace_back(
      "Resume", at(58), size, [this] { ResumeGame(); }, Theme::Lime,
      ICON_FA_PLAY);
  m_pauseButtons.emplace_back(
      "Restart", at(-14), size, [this] { ResetGame(); }, Theme::Pink,
      ICON_FA_REDO);
  m_pauseButtons.emplace_back(
      "Settings", at(-86), size, [this] { OpenSettings(); }, Theme::Blue,
      ICON_FA_COG);
  m_pauseButtons.emplace_back(
      "Main menu", at(-158), size, [this] { MainMenu(); }, Theme::Cherry,
      ICON_FA_HOME);
}

void GameplayState::RenderPauseOverlay(const Theme::Canvas &ui) {
  const auto screen = m_app->GetFramebufferDimensions();
  float s = Theme::Fit(screen, 464, 592);
  ui.Dialog(screen, glm::vec2(396, 452) * s, s);
  ui.Icon(ICON_FA_PAUSE, screen * .5f + glm::vec2(-104, 164) * s, 34 * s,
          Theme::Pink);
  ui.Label("Paused", screen * .5f + glm::vec2(24, 164) * s, 36 * s);
  ui.Label(m_saved ? std::string(ModeName(m_mode)) + "  /  Run saved"
                   : "Save failed. Leaving may lose progress.",
           screen * .5f + glm::vec2(0, 112) * s, 12 * s,
           m_saved ? Theme::Lime : Theme::Tint(Theme::Cherry, .4f), "Default",
           360 * s);
  DrawButtons(ui, m_pauseButtons, m_selectedPauseButton);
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
      "", center + glm::vec2(54 * s, 0), size, [this] { OpenSettings(); },
      Theme::Pink, ICON_FA_COG);
}

namespace {
struct ResultsLayout {
  float scale;
  float height;
  glm::vec2 center;
  ResultsLayout(Application *app, size_t count, size_t unlocks) {
    const auto screen = app->GetFramebufferDimensions();

    height = 394 + count * 29 + (unlocks ? 32 + unlocks * 22 : 0);
    scale = Theme::Fit(screen, 514, std::max(690.f, height + 54));
    center = screen * .5f;
  }
  glm::vec2 At(float x, float fromTop) const {
    return center + glm::vec2(x, height * .5f - fromTop) * scale;
  }
};
} // namespace

void GameplayState::SetupGameOverUI() {
  const ResultsLayout layout(m_app, Scores()->GetScores().size(),
                             m_unlocks.size());
  const auto size = glm::vec2(182, 54) * layout.scale;
  float y = layout.height - 62;
  m_gameOverButtons.clear();
  m_gameOverButtons.emplace_back(
      "Restart", layout.At(-101, y), size,
      [this] {
        m_app->GetAudioManager()->Play(Music_ID::GameBGM);
        ResetGame();
      },
      Theme::Lime);
  m_gameOverButtons.emplace_back(
      "Main menu", layout.At(101, y), size, [this] { MainMenu(); },
      Theme::Pink);
}

void GameplayState::RenderGameOver(const Theme::Canvas &ui) {
  using namespace Theme;
  const ResultsLayout layout(m_app, Scores()->GetScores().size(),
                             m_unlocks.size());
  const float s = layout.scale;
  ui.Dialog(m_app->GetFramebufferDimensions(),
            glm::vec2(456, layout.height) * s, s);
  bool sprint = m_mode == GameMode::Sprint;
  bool complete = m_tetrisGame->Completed();
  ui.Label(complete ? (sprint ? "Finished!" : "Time up") : "Game over",
           layout.At(0, 52), 38 * s, complete ? Lime : Tint(Cherry, .32f));
  ui.Label(m_personalBest ? "New personal best"
           : sprint       ? (complete ? "Finish time" : "Incomplete")
                          : "Final score",
           layout.At(0, 101), 13 * s, m_personalBest ? Lime : Muted, "Default");
  ui.Label(sprint ? FormatTime(m_tetrisGame->ElapsedMs())
                  : PaddedNumber(m_tetrisGame->GetScore(), 6),
           layout.At(0, 139), 30 * s, Paper, "Title", 372 * s);
  const auto &game = *m_tetrisGame;
  constexpr std::array captions{"Lines", "Pieces", "Best combo", "Time"};
  const std::array values{
      std::to_string(game.GetLinesCleared()), std::to_string(game.Pieces()),
      std::to_string(game.BestCombo()),
      sprint ? std::to_string(game.GetScore()) : FormatTime(game.ElapsedMs())};
  ui.Panel(layout.At(0, 198), glm::vec2(404, 62) * s, s, Raised, Edge);
  for (int i = 0; i < 4; i++) {
    float x = -151 + 100 * i;
    ui.Label(i == 3 && sprint ? "Score" : captions[i], layout.At(x, 185),
             11 * s, Muted, "Default", 86 * s);
    ui.Label(values[i], layout.At(x, 210), 14 * s, Paper, "Default", 86 * s);
    if (i < 3)
      ui.Rect(layout.At(x + 50, 198), glm::vec2(1, 32) * s, Edge);
  }
  float header = 261;
  if (!m_unlocks.empty()) {
    ui.Icon(ICON_FA_STAR, layout.At(-178, header), 17 * s, Lime);
    ui.Label("Unlocked", layout.At(-154, header), 14 * s, Lime, "Title", 0, 0);
    for (auto goal : m_unlocks) {
      header += 22;
      ui.Label(goal, layout.At(-154, header), 12 * s, Paper, "Default", 340 * s,
               0);
    }
    header += 32;
  }
  ui.Icon(ICON_FA_TROPHY, layout.At(-178, header), 19 * s, Pink);
  ui.Label(std::string(ModeName(m_mode)) + " records", layout.At(-154, header),
           14 * s, Pink, "Title", 340 * s, 0);
  const auto &scores = Scores()->GetScores();
  for (size_t i = 0; i < std::min<size_t>(scores.size(), 10); ++i) {
    bool current = m_isNewHighScore && int(i + 1) == m_highScorePosition;
    glm::vec4 color = current ? Lime : Paper;
    float y = header + 34 + i * 29;
    if (current)
      ui.Rect(layout.At(0, y), glm::vec2(390, 27) * s, Alpha(Lime, .09f));
    ui.Label(PaddedNumber(int(i + 1), 2), layout.At(-182, y), 13 * s,
             current ? Lime : Muted, "Default", 0, 0);
    ui.Label(sprint ? FormatTime(scores[i].score)
                    : PaddedNumber(scores[i].score, 6),
             layout.At(-111, y), 13 * s, color, "Default", 135 * s, 0);
    ui.Label(scores[i].date, layout.At(180, y), 12 * s, current ? Lime : Muted,
             "Default", 130 * s, 1);
  }
  DrawButtons(ui, m_gameOverButtons, m_selectedGameOverButton);
}

void GameplayState::UpdateFloatingTexts(float deltaTime) {
  // Update floating texts
  for (auto &floatingText : m_floatingTexts) {
    floatingText.position.y -= 50.0f * m_ui->Scale() * deltaTime; // Move up
    floatingText.lifeTime -= deltaTime;
    floatingText.alpha = std::clamp(floatingText.lifeTime, 0.f, 1.f);
  }
  // Remove expired floating texts
  m_floatingTexts.erase(std::remove_if(m_floatingTexts.begin(),
                                       m_floatingTexts.end(),
                                       [](const FloatingText &ft) {
                                         return ft.lifeTime <= 0.0f;
                                       }),
                        m_floatingTexts.end());
}

void GameplayState::UpdateGetReadyPhase(Application *app, float deltaTime) {
  m_getReadyTimer -= deltaTime;
  // Play sound on number change
  if (m_getReadyTimer > 0.5f &&
      static_cast<int>(ceil(m_getReadyTimer - 0.5f)) !=
          static_cast<int>(ceil(m_getReadyTimer - 0.5f + deltaTime))) {
    app->GetAudioManager()->Play(SFX_ID::Countdown);
  }
  // Transition to Playing phase when timer is up
  if (m_getReadyTimer <= 0.0f) {
    m_currentPhase = GamePhase::Playing;
  }
}

void GameplayState::UpdatePlayingPhase(Application *app, float deltaTime) {
  UpdateButtons(m_hudButtons, m_selectedHudButton, deltaTime);

  // Update combo counter pulse animation
  int currentCombo = m_tetrisGame ? m_tetrisGame->GetComboCount() : 0;
  if (currentCombo > m_lastComboCount) {
    // Combo increased - trigger pulse
    m_comboDisplayScale = 1.5f;
  }
  m_lastComboCount = currentCombo;

  // Smoothly return to normal scale
  m_comboDisplayScale +=
      (1.0f - m_comboDisplayScale) * std::min(1.f, 8.0f * deltaTime);

  auto &game = *m_tetrisGame;
  m_saved = false;
  m_sinceSave += deltaTime;
  const auto &s = app->profile.settings;
  if (game.CanAct() && !Theme::ReducedMotion &&
      m_controls.Pressed(Action::Drop) && !m_controls.Pressed(Action::Hold))
    EmitHardDropParticles(game.GetGhostPiece());
  TriggerTetrisEffect(
      m_player.Apply(game, m_controls, deltaTime, s.delay, s.rate));
  m_controls = {};
  TriggerTetrisEffect(game.Update(deltaTime));
  UpdateScreenShake(deltaTime);
  if (game.IsGameOver()) {
    m_currentPhase = GamePhase::GameOver;
    app->GetAudioManager()->StopMusic();
    app->GetAudioManager()->Play(SFX_ID::GameOver);

    m_app->runs.Remove(m_mode);
    const auto before = app->profile.stats.Unlocked();
    app->profile.Finish(game);
    const auto after = app->profile.stats.Unlocked();
    for (size_t i = 0; i < after.size(); i++)
      if (after[i] && !before[i])
        m_unlocks.push_back(AchievementGoals[i]);
    if (m_mode != GameMode::Sprint || game.Completed())
      CheckAndHandleHighScore(m_mode == GameMode::Sprint ? game.ElapsedMs()
                                                         : game.GetScore());
    SetupGameOverUI();
    return;
  }
  if (m_sinceSave >= 15.f)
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
  scores->AddScore(finalScore);
  m_isNewHighScore = true;
  m_highScorePosition = scores->GetScorePosition(finalScore);
  scores->Save();
}
