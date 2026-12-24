#include "VersusState.h"
#include "GameStateManager.h"
#include "Icons.h"
#include "MainMenuState.h"
#include "Random.h"
#include "RenderUtils.h"
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <random>
#include <sstream>

namespace {
constexpr glm::vec4 BossGold{1.0f, 0.78f, 0.18f, 1.f};

float Scale(glm::vec2 screen) { return Theme::Fit(screen, 600, 740); }
float RaceScale(glm::vec2 screen) { return Theme::Fit(screen, 780, 880); }

const char *RulesName(VersusRules rules) {
  return rules == VersusRules::Battle ? "Battle (Garbage)" : "40-Line Race";
}

std::string FormatPps(int pieces, double elapsedSec) {
  if (elapsedSec <= 0.1 || pieces <= 0) {
    return "0.0/s";
  }
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(1) << (pieces / elapsedSec) << "/s";
  return oss.str();
}
} // namespace

void VersusState::OnEnter(Application *app) {
  m_app = app;
  m_seriesWins = {};
  m_seriesDraws = 0;
  m_rematchReady = {};
  m_port = RaceLink::Port;
  m_rules = VersusRules::Battle;
  if (m_mode == GameMode::Online) {
    m_lanScanner = std::make_unique<RaceLink>();
    Show(Page::Lobby);
  } else {
    Show(Page::Setup);
  }
}

void VersusState::OnExit() {
  if (m_page == Page::Address)
    SDL_StopTextInput(m_app->GetWindow());
  if (m_link)
    m_link->StopLan();
  if (m_lanScanner)
    m_lanScanner->StopLan();
  m_app->GetAudioManager()->StopMusic();
}

void VersusState::Menu() {
  m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
  m_app->GetStateManager()->ChangeState(std::make_unique<MainMenuState>());
}

void VersusState::Show(Page page) {
  auto *audio = m_app->GetAudioManager();
  if (page == Page::Error)
    audio->Play(SFX_ID::Error);
  else if ((page == Page::Lobby || page == Page::Setup) &&
           m_page != Page::Lobby && m_page != Page::Setup)
    audio->Play(SFX_ID::MenuBack);
  else if (page == Page::Address || page == Page::Waiting)
    audio->Play(SFX_ID::MenuSelect);

  if (m_page == Page::Address && page != Page::Address)
    SDL_StopTextInput(m_app->GetWindow());
  m_page = page;
  if (page == Page::Address)
    SDL_StartTextInput(m_app->GetWindow());

  if (page == Page::Setup || page == Page::Lobby || page == Page::Error) {
    if (m_link)
      m_link->StopLan();
    m_link.reset();
    m_race.reset();
    m_bot.reset();
    m_sent.clear();
    m_pending = {};
    m_rematchReady = {};
    m_time = 0.f;
    m_matchTimeSec = 0.0;
    if (page == Page::Setup || page == Page::Lobby)
      audio->Play(Music_ID::MenuBGM);
    else
      audio->StopMusic();
  }
  m_selected = 0;
  Layout();
}

void VersusState::CycleRules() {
  m_rules = (m_rules == VersusRules::Battle) ? VersusRules::Race
                                             : VersusRules::Battle;
  m_app->GetAudioManager()->Play(SFX_ID::MenuTab);
  Layout();
}

void VersusState::CycleBotDifficulty(int dir) {
  constexpr int count = static_cast<int>(BotDifficulty::Count);
  const int next = (static_cast<int>(m_botDiff) + dir + count) % count;
  m_botDiff = static_cast<BotDifficulty>(next);
  m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
  Layout();
}

void VersusState::CyclePort(int dir) {
  int next = int(m_port) + dir;
  if (next < 1024)
    next = 65535;
  if (next > 65535)
    next = 1024;
  m_port = static_cast<uint16_t>(next);
  m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
  Layout();
}

void VersusState::Connect(bool host, const std::string &ipOverride,
                          uint16_t portOverride) {
  m_link = std::make_unique<RaceLink>();
  m_local = host ? 0 : 1;
  m_seed = host ? std::random_device{}() : 0;
  if (host) {
    m_link->Host(m_port);
  } else if (!ipOverride.empty()) {
    m_link->Join(ipOverride, portOverride ? portOverride : m_port);
  } else {
    std::string ip;
    uint16_t port = m_port;
    if (!RaceLink::ParseEndpoint(m_address, m_port, ip, port)) {
      m_message = "Enter a valid IPv4 or IPv4:port";
      Show(Page::Error);
      return;
    }
    m_link->Join(ip, port);
  }
  if (!m_link->Error().empty()) {
    m_message = m_link->Error();
    Show(Page::Error);
    return;
  }
  Show(Page::Waiting);
}

void VersusState::Start(uint32_t seed) {
  m_seed = seed;
  if (m_link)
    m_link->StopLan();
  m_race = std::make_unique<Race>(m_mode, seed, m_app->GetAudioManager(),
                                  m_local, m_rules);
  if (m_mode == GameMode::Bot) {
    m_bot = std::make_unique<BotPlayer>(m_botDiff, seed ^ 0x51a7u);
  } else {
    m_bot.reset();
  }
  m_pending = {};
  m_rematchReady = {};
  m_particles = {};
  m_shakeTimer = {};
  m_shakeIntensity = {};
  m_floatingTexts = {};
  m_comboScale = {1.f, 1.f};
  m_lastCombo = {};
  m_matchTimeSec = 0.0;
  Show(Page::Playing);
  auto screen = m_app->GetFramebufferDimensions();
  OnResize(int(screen.x), int(screen.y));
  const Music_ID track =
      (m_mode == GameMode::Bot && m_botDiff == BotDifficulty::King)
          ? Music_ID::KingBGM
          : AudioManager::TrackForMode(m_mode);
  m_app->GetAudioManager()->StartRun(m_race->Countdown(), track);
}

void VersusState::Layout() {
  auto screen = m_app->GetFramebufferDimensions();
  float s = Scale(screen);
  m_buttons.clear();
  auto button = [&](const char *name, float y, auto fn,
                    glm::vec4 color = Theme::Lime, const char *icon = "",
                    float width = 330.f, float height = 50.f) {
    m_buttons.emplace_back(name, screen * .5f + glm::vec2(0, y * s),
                           glm::vec2(width, height) * s, fn, color, icon);
  };
  switch (m_page) {
  case Page::Setup: {
    const std::string rulesLabel = std::string("Rules: ") + RulesName(m_rules);
    button(rulesLabel.c_str(), 44, [this] { CycleRules(); }, Theme::Pink);
    if (m_mode == GameMode::Bot) {
      const std::string diffLabel =
          std::string("CPU Skill: ") + BotDifficultyName(m_botDiff);
      const bool isKing = (m_botDiff == BotDifficulty::King);
      button(diffLabel.c_str(), -20, [this] { CycleBotDifficulty(1); },
             isKing ? BossGold : Theme::Blue, isKing ? ICON_FA_TROPHY : "");
      button(
          "Start match", -90, [this] { Start(std::random_device{}()); },
          Theme::Lime, ICON_FA_PLAY);
      button("Main menu", -156, [this] { Menu(); }, Theme::Cherry);
    } else {
      button(
          "Start match", -26, [this] { Start(std::random_device{}()); },
          Theme::Lime, ICON_FA_PLAY);
      button("Main menu", -92, [this] { Menu(); }, Theme::Cherry);
    }
    break;
  }
  case Page::Lobby: {
    const std::string rulesLabel = std::string("Rules: ") + RulesName(m_rules);
    const std::string portLabel = "Port: " + std::to_string(m_port);
    button(rulesLabel.c_str(), 108, [this] { CycleRules(); }, Theme::Pink, "",
           356.f, 44.f);
    button(portLabel.c_str(), 54, [this] { CyclePort(1); }, Theme::Blue, "",
           356.f, 44.f);
    button("Host match", -4, [this] { Connect(true); }, Theme::Lime,
           ICON_FA_WIFI, 356.f, 46.f);
    button("Join by IP", -58, [this] { Show(Page::Address); }, Theme::Pink, "",
           356.f, 46.f);
    const size_t lanCount = std::min<size_t>(m_lanRooms.size(), 2);
    for (size_t i = 0; i < lanCount; ++i) {
      const auto room = m_lanRooms[i];
      const std::string label =
          "LAN: " + room.ip + ":" + std::to_string(room.port) + " (" +
          (room.rules == VersusRules::Battle ? "Battle" : "Race") + ")";
      button(
          label.c_str(), -122 - 48.f * float(i),
          [this, room] {
            m_rules = room.rules;
            Connect(false, room.ip, room.port);
          },
          Theme::Lime, ICON_FA_SIGNAL, 420.f, 40.f);
    }
    const float backY = lanCount == 0 ? -144.f : (-136.f - 48.f * float(lanCount));
    button("Main menu", backY, [this] { Menu(); }, Theme::Cherry, "", 250.f,
           46.f);
    break;
  }
  case Page::Address: {
    button("Connect", -36, [this] { Connect(false); }, Theme::Lime,
           ICON_FA_PLAY, 330.f, 48.f);
    if (!m_lanRooms.empty()) {
      const auto room = m_lanRooms.front();
      const std::string label = "Join LAN: " + room.ip + ":" +
                                std::to_string(room.port);
      button(
          label.c_str(), -94,
          [this, room] {
            m_rules = room.rules;
            Connect(false, room.ip, room.port);
          },
          Theme::Blue, ICON_FA_WIFI, 390.f, 44.f);
    }
    button("Back", m_lanRooms.empty() ? -100.f : -154.f,
           [this] { Show(Page::Lobby); }, Theme::Cherry, "", 240.f, 46.f);
    break;
  }
  case Page::Error:
  case Page::Waiting:
    button(
        m_page == Page::Waiting ? "Cancel" : "Back", -96,
        [this] {
          if (m_mode == GameMode::Online)
            Show(Page::Lobby);
          else
            Show(Page::Setup);
        },
        Theme::Pink);
    break;
  case Page::Paused:
    button("Resume", 26, [this] { Back(); }, Theme::Lime, ICON_FA_PLAY);
    if (m_mode != GameMode::Online || m_local == 0)
      button(
          "Restart", -40,
          [this] {
            m_pending[m_mode == GameMode::Online ? m_local : 0].controls.pressed |=
                Controls::Mask(Action::Restart);
          },
          Theme::Pink, ICON_FA_REDO);
    button(
        "Main menu", m_mode != GameMode::Online || m_local == 0 ? -106.f : -40.f,
        [this] { Menu(); }, Theme::Cherry, ICON_FA_HOME);
    break;
  case Page::Finished: {
    const bool waitingRematch =
        m_mode == GameMode::Online && m_rematchReady[m_local];
    const char *rematchText = waitingRematch ? "Waiting for peer..."
                              : (m_mode == GameMode::Online &&
                                 m_rematchReady[1 - m_local])
                                  ? "Accept rematch"
                                  : "Rematch";
    button(
        rematchText, -96,
        [this] {
          if (m_mode == GameMode::Online) {
            if (!m_rematchReady[m_local]) {
              m_rematchReady[m_local] = true;
              m_pending[m_local].controls.pressed |=
                  Controls::Mask(Action::Restart);
              m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
              Layout();
            }
          } else {
            m_pending[0].controls.pressed |= Controls::Mask(Action::Restart);
          }
        },
        waitingRematch ? Theme::Blue : Theme::Lime, ICON_FA_REDO);
    if (m_mode != GameMode::Online) {
      button("Match setup", -156, [this] { Show(Page::Setup); }, Theme::Blue,
             ICON_FA_COG, 330.f, 46.f);
    }
    button("Main menu", m_mode == GameMode::Online ? -158.f : -214.f,
           [this] { Menu(); }, Theme::Cherry, ICON_FA_HOME, 330.f, 46.f);
    break;
  }
  case Page::Playing:
    break;
  }
}

void VersusState::OnResize(int width, int height) {
  Layout();
  if (!m_race)
    return;
  glm::vec2 screen{static_cast<float>(width), static_cast<float>(height)};
  float s = RaceScale(screen);
  for (int i = 0; i < 2; i++)
    m_race->Board(i).SetBoardLayout(screen * .5f +
                                        glm::vec2(i ? 26 : -326, -300) * s,
                                    30 * s, m_app->GetRenderer());
}

void VersusState::TextInput(const char *text) {
  if (m_page != Page::Address)
    return;
  for (; *text && m_address.size() < 21; ++text)
    if ((*text >= '0' && *text <= '9') || *text == '.' || *text == ':')
      m_address += *text;
}

void VersusState::FocusLost() {
  if (m_page == Page::Playing || m_page == Page::Paused) {
    m_pending[m_local].controls = {};
    m_pending[m_local].forcePause = true;
  }
}

bool VersusState::Back() {
  if (m_page == Page::Setup || m_page == Page::Lobby)
    Menu();
  else if (m_page == Page::Finished)
    Menu();
  else if (m_page == Page::Paused || m_page == Page::Playing)
    m_pending[m_local].controls.pressed |= Controls::Mask(Action::Pause);
  else
    Show(m_mode == GameMode::Online ? Page::Lobby : Page::Setup);
  return true;
}

void VersusState::HandleInput(Application *app) {
  auto *input = app->GetInputManager();
  if (m_page == Page::Setup) {
    if (m_selected == 0 &&
        (input->IsKeyJustPressed(SDL_SCANCODE_LEFT) ||
         input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
         input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT) ||
         input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT))) {
      CycleRules();
      return;
    }
    if (m_mode == GameMode::Bot && m_selected == 1 &&
        (input->IsKeyJustPressed(SDL_SCANCODE_LEFT) ||
         input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
         input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT) ||
         input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT))) {
      const bool right =
          input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
          input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
      CycleBotDifficulty(right ? 1 : -1);
      return;
    }
  }
  if (m_page == Page::Lobby) {
    const int dir =
        int(input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
            input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) -
        int(input->IsKeyJustPressed(SDL_SCANCODE_LEFT) ||
            input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    if (dir != 0) {
      if (m_selected == 0) {
        CycleRules();
        return;
      }
      if (m_selected == 1) {
        CyclePort(dir);
        return;
      }
    }
  }
  if (m_page == Page::Address) {
    if (input->IsKeyJustPressed(SDL_SCANCODE_BACKSPACE) && !m_address.empty())
      m_address.pop_back();
    if (input->IsKeyJustPressed(SDL_SCANCODE_V) &&
        (SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
      if (auto *clipboard = SDL_GetClipboardText()) {
        m_address.clear();
        TextInput(clipboard);
        SDL_free(clipboard);
      }
    }
  }
  if (m_page == Page::Playing || m_page == Page::Paused ||
      m_page == Page::Finished) {
    const bool shared = m_mode == GameMode::Local;
    const int players = shared ? 2 : 1;
    for (int i = 0; i < players; i++) {
      const int playerIdx = shared ? i : 0;
      auto c = Controls::Read(*input, app->profile.settings, playerIdx, shared);
      if (m_page != Page::Playing) {
        c.pressed &=
            Controls::Mask(Action::Pause) | Controls::Mask(Action::Restart);
        c.held = 0;
      }
      auto &target = m_pending[shared ? i : m_local].controls;
      target.pressed |= c.pressed;
      target.held = c.held;
      if (c.Pressed(Action::Pause)) {
        return;
      }
      if (c.Pressed(Action::Restart)) {
        if (m_page == Page::Finished && m_mode == GameMode::Online &&
            !m_rematchReady[m_local]) {
          m_rematchReady[m_local] = true;
          Layout();
        }
        return;
      }
    }
    if (m_page == Page::Playing)
      return;
  } else if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_EAST)) {
    Back();
    return;
  }
  app->HandleMenuNavigation(m_buttons, m_selected);
}

void VersusState::SpawnCallout(int player, float yDown, const std::string &text,
                               glm::vec4 color) {
  if (Theme::ReducedMotion || !m_race)
    return;
  const auto &cell = m_race->Board(player).GetCell();
  const glm::vec2 offset = cell.GetGridOffsets();
  const float boardW = Grid::WIDTH * cell.GetSize();
  m_floatingTexts[player].push_back(
      {{offset.x + boardW * 0.5f, yDown}, text, color, 1.35f, 1.0f});
}

void VersusState::EmitHardDropParticles(int player, const Tetromino &piece) {
  if (Theme::ReducedMotion || !m_race)
    return;
  const auto &cell = m_race->Board(player).GetCell();
  const float cellSize = cell.GetSize();
  const glm::vec2 offset = cell.GetGridOffsets();
  for (const auto &block : piece.GetBlocks()) {
    const float px = offset.x + (piece.GetX() + block.x + 0.5f) * cellSize;
    const float py =
        offset.y + (piece.GetY() + block.y - Grid::BUFFER_ZONE + 0.5f) * cellSize;
    for (int i = 0; i < 4; ++i) {
      Particle p;
      p.position = {px, py};
      const float angle = Random::Float(0.f, 6.283f);
      const float speed = Random::Float(45.f, 140.f);
      p.velocity = {std::cos(angle) * speed, std::sin(angle) * speed - 90.f};
      p.color = TetrisCell::PieceColor(piece.GetColor());
      p.life = Random::Float(0.14f, 0.28f);
      p.size = Random::Float(2.5f, 5.5f);
      m_particles[player].Emit(p);
    }
  }
  m_shakeTimer[player] = std::max(m_shakeTimer[player], 0.14f);
  m_shakeIntensity[player] = std::max(m_shakeIntensity[player], 4.5f);
}

void VersusState::EmitLineClearParticles(int player,
                                         const PlaceResult &result) {
  if (Theme::ReducedMotion || !m_race || result.linesCleared <= 0)
    return;
  const auto &cell = m_race->Board(player).GetCell();
  const float cellSize = cell.GetSize();
  const glm::vec2 offset = cell.GetGridOffsets();
  const int combo = m_race->Board(player).GetComboCount();
  const int count =
      static_cast<int>(28 * (1.f + std::min(combo - 1, 5) * 0.18f));
  for (int row : result.clearedLineIndices) {
    const float y =
        offset.y + (row - Grid::BUFFER_ZONE + 0.5f) * cellSize;
    for (int i = 0; i < count; ++i) {
      Particle p;
      p.position = {offset.x + Random::Float(0.f, Grid::WIDTH * cellSize), y};
      p.velocity = {Random::Float(-45.f, 45.f), Random::Float(-85.f, -15.f)};
      p.color = TetrisCell::PieceColor(static_cast<TetrisCell::Color>(
          i % static_cast<int>(TetrisCell::Color::Count)));
      p.size = Random::Float(2.f, 4.8f);
      p.life = Random::Float(0.45f, 1.05f);
      p.angularVelocity = Random::Float(-260.f, 260.f);
      m_particles[player].Emit(p);
    }
  }
}

void VersusState::EmitGarbageParticles(int player, int lines) {
  if (Theme::ReducedMotion || !m_race || lines <= 0)
    return;
  const auto &cell = m_race->Board(player).GetCell();
  const float cellSize = cell.GetSize();
  const glm::vec2 offset = cell.GetGridOffsets();
  const float bottomY = offset.y + (Grid::VISIBLE_HEIGHT - 0.3f) * cellSize;
  const int count = std::min(50, 12 + lines * 6);
  for (int i = 0; i < count; ++i) {
    Particle p;
    p.position = {offset.x + Random::Float(0.f, Grid::WIDTH * cellSize),
                  bottomY};
    p.velocity = {Random::Float(-60.f, 60.f), Random::Float(-150.f, -45.f)};
    p.color = (i % 3 == 0) ? Theme::Cherry : TetrisCell::GarbageColor();
    p.size = Random::Float(2.5f, 5.2f);
    p.life = Random::Float(0.28f, 0.58f);
    m_particles[player].Emit(p);
  }
}

void VersusState::ProcessBoardEvents(int player) {
  const auto &board = m_race->Board(player);
  const auto &cell = board.GetCell();
  const float cellSize = cell.GetSize();
  const glm::vec2 offset = cell.GetGridOffsets();

  if (const auto &drop = m_race->LastHardDrop(player)) {
    EmitHardDropParticles(player, *drop);
  }

  const int combo = board.GetComboCount();
  if (combo > m_lastCombo[player]) {
    m_comboScale[player] = 1.45f;
  }
  m_lastCombo[player] = combo;

  const PlaceResult &res = m_race->LastResult(player);
  if (res.locked && (res.linesCleared > 0 || res.tSpin)) {
    EmitLineClearParticles(player, res);
    float calloutY = offset.y + cellSize * 8.f;
    if (!res.clearedLineIndices.empty()) {
      calloutY = 0.f;
      for (int idx : res.clearedLineIndices)
        calloutY += offset.y + (idx - Grid::BUFFER_ZONE) * cellSize;
      calloutY /= float(res.clearedLineIndices.size());
    }
    std::string label;
    glm::vec4 color = Theme::Lime;
    if (res.perfect) {
      label = "PERFECT!";
      color = Theme::Lime;
    } else if (res.tSpin) {
      constexpr std::array spinTags{"T-SPIN", "T-SPIN SINGLE!",
                                    "T-SPIN DOUBLE!", "T-SPIN TRIPLE!"};
      label = spinTags[std::min(res.linesCleared, 3)];
      color = Theme::Pink;
    } else if (res.tSpinMini) {
      label = res.linesCleared > 0 ? "T-SPIN MINI!" : "T-SPIN MINI";
      color = Theme::Pink;
    } else if (res.linesCleared == 4) {
      label = "TETRIS!";
      color = Theme::Pink;
    } else if (res.linesCleared > 0) {
      label = "+" + std::to_string(res.points);
    }
    if (res.backToBack && !label.empty()) {
      label += " B2B";
    }
    if (!label.empty()) {
      SpawnCallout(player, calloutY, label, color);
    }
    if (res.garbageCanceled > 0) {
      SpawnCallout(player, calloutY + cellSize * 1.15f,
                   "BLOCKED " + std::to_string(res.garbageCanceled),
                   Theme::Tint(Theme::Blue, 0.45f));
    }
    if (res.attackSent > 0) {
      SpawnCallout(player, calloutY - cellSize * 1.15f,
                   "SENT +" + std::to_string(res.attackSent), Theme::Cherry);
    }
    if (res.linesCleared >= 4 || res.tSpin || res.perfect ||
        res.attackSent >= 4) {
      m_app->TriggerBloom(res.perfect || res.linesCleared >= 4 ? 0.22f : 0.14f);
      m_shakeTimer[player] = std::max(m_shakeTimer[player], 0.25f);
      m_shakeIntensity[player] = std::max(m_shakeIntensity[player], 8.5f);
    } else if (res.linesCleared > 0) {
      m_app->TriggerBloom(0.10f);
    }
  }

  const int garApplied = m_race->LastGarbageApplied(player);
  if (garApplied > 0) {
    EmitGarbageParticles(player, garApplied);
    SpawnCallout(player, offset.y + cellSize * 17.5f,
                 "GARBAGE +" + std::to_string(garApplied), Theme::Cherry);
    m_shakeTimer[player] = std::max(m_shakeTimer[player], 0.26f);
    m_shakeIntensity[player] =
        std::max(m_shakeIntensity[player], std::min(11.f, 3.5f + garApplied * 1.2f));
  }
}

void VersusState::Tick(RaceFrame a, RaceFrame b) {
  if (m_race->Finished()) {
    if (m_mode == GameMode::Online) {
      if (a.controls.Pressed(Action::Restart))
        m_rematchReady[0] = true;
      if (b.controls.Pressed(Action::Restart))
        m_rematchReady[1] = true;
      if (m_rematchReady[0] && m_rematchReady[1]) {
        Start(m_seed * 1664525u + 1013904223u);
      } else if ((a.controls.Pressed(Action::Restart) ||
                  b.controls.Pressed(Action::Restart)) &&
                 m_page == Page::Finished) {
        if (m_rematchReady[1 - m_local]) {
          m_app->GetAudioManager()->Play(SFX_ID::MenuTab);
        }
        Layout();
      }
    } else if (a.controls.Pressed(Action::Restart) ||
               (m_mode == GameMode::Local &&
                b.controls.Pressed(Action::Restart))) {
      Start(m_seed * 1664525u + 1013904223u);
    }
    return;
  }

  if (a.controls.Pressed(Action::Restart) ||
      (m_mode == GameMode::Local && b.controls.Pressed(Action::Restart))) {
    if (m_mode != GameMode::Online || m_local == 0) {
      Start(m_seed * 1664525u + 1013904223u);
      return;
    }
  }

  auto *audio = m_app->GetAudioManager();
  const int count = m_race->Countdown();
  m_race->Tick(a, b);
  if (count != m_race->Countdown())
    audio->PlayCountdown(m_race->Countdown());

  if (!m_race->Paused() && !m_race->Countdown()) {
    m_matchTimeSec += Race::Step;
    ProcessBoardEvents(0);
    ProcessBoardEvents(1);
  }

  if (m_race->Finished()) {
    const int winner = m_race->Winner();
    if (winner == 0 || winner == 1) {
      ++m_seriesWins[winner];
    } else if (winner == 2) {
      ++m_seriesDraws;
    }
    Show(Page::Finished);
    audio->StopMusic();
    if (winner == 2)
      audio->Play(SFX_ID::Draw);
    else if (m_mode == GameMode::Local || winner == m_local)
      audio->Play(SFX_ID::Victory);
    else
      audio->Play(SFX_ID::GameOver);
    m_app->TriggerBloom(0.20f);
    m_app->profile.Finish(m_race->Board(m_local), winner == m_local);
  } else if (m_race->Paused() != (m_page == Page::Paused)) {
    audio->SetPaused(m_race->Paused());
    Show(m_race->Paused() ? Page::Paused : Page::Playing);
  }
}

void VersusState::UpdateVisuals(float dt) {
  for (int i = 0; i < 2; ++i) {
    m_particles[i].Update(dt);
    if (!Theme::ReducedMotion && m_shakeTimer[i] > 0.f) {
      m_shakeTimer[i] = std::max(0.f, m_shakeTimer[i] - dt);
      if (m_shakeTimer[i] <= 0.f) {
        m_shakeIntensity[i] = 0.f;
      }
    } else {
      m_shakeTimer[i] = 0.f;
      m_shakeIntensity[i] = 0.f;
    }
    m_comboScale[i] +=
        (1.f - m_comboScale[i]) * std::min(1.f, 8.f * dt);
    const float s = RaceScale(m_app->GetFramebufferDimensions());
    for (auto &ft : m_floatingTexts[i]) {
      ft.position.y -= 48.f * s * dt;
      ft.lifeTime -= dt;
      ft.alpha = std::clamp(ft.lifeTime, 0.f, 1.f);
    }
    m_floatingTexts[i].erase(
        std::remove_if(m_floatingTexts[i].begin(), m_floatingTexts[i].end(),
                       [](const FloatingText &ft) { return ft.lifeTime <= 0.f; }),
        m_floatingTexts[i].end());
  }
}

void VersusState::Update(Application *app, float dt) {
  UpdateButtons(m_buttons, m_selected, dt);
  UpdateVisuals(dt);

  if ((m_page == Page::Lobby || m_page == Page::Address) && m_lanScanner) {
    m_lanScanner->ScanLan();
    const auto &found = m_lanScanner->LanRooms();
    bool changed = found.size() != m_lanRooms.size();
    if (!changed) {
      for (size_t i = 0; i < found.size(); ++i) {
        if (found[i].ip != m_lanRooms[i].ip ||
            found[i].port != m_lanRooms[i].port ||
            found[i].rules != m_lanRooms[i].rules) {
          changed = true;
          break;
        }
      }
    }
    if (changed) {
      m_lanRooms = found;
      Layout();
    }
  }

  if (m_link) {
    m_link->Poll();
    if (!m_link->Error().empty()) {
      m_message = m_link->Error();
      Show(Page::Error);
      return;
    }
    if (!m_link->Connected()) {
      if (m_page == Page::Waiting && m_local == 0) {
        m_link->AdvertiseLan(m_port, m_rules);
      }
      return;
    }
  } else if (!m_race) {
    return;
  }

  // Keep a bounded lead so a slower peer can catch up without dropping inputs.
  m_time = std::min(.2f, m_time + dt);
  for (auto &f : m_pending) {
    f.delay = app->profile.settings.delay;
    f.rate = app->profile.settings.rate;
    f.sdf = app->profile.settings.sdf;
    f.rules = m_rules;
  }
  while (m_time >= Race::Step) {
    if (m_link) {
      if (m_sent.size() >= 8 || !m_link->Send(m_pending[m_local], m_seed))
        break;
      m_sent.push_back(m_pending[m_local]);
    } else if (m_mode == GameMode::Bot) {
      RaceFrame botFrame{};
      if (m_race && !m_race->Paused() && !m_race->Countdown() &&
          !m_race->Finished() && m_bot) {
        botFrame = m_bot->Think(m_race->Board(1), m_race->PendingGarbage(1),
                                Race::Step);
      }
      Tick(m_pending[0], botFrame);
    } else {
      Tick(m_pending[0], m_pending[1]);
    }
    for (auto &f : m_pending) {
      f.controls.pressed = 0;
      f.forcePause = false;
    }
    m_time -= Race::Step;
  }
  while (!m_sent.empty()) {
    RaceFrame peer;
    uint32_t seed;
    if (!m_link->Receive(peer, seed))
      break;
    if (!m_race) {
      if (m_local == 1) {
        m_rules = peer.rules;
      }
      Start(m_local ? seed : m_seed);
    }
    auto own = m_sent.front();
    m_sent.pop_front();
    if (m_local)
      Tick(peer, own);
    else
      Tick(own, peer);
  }
  if (m_race && !m_race->Paused() && !m_race->Finished() &&
      !m_race->Countdown()) {
    const float localDanger = m_race->Board(m_local).DangerLevel();
    const float maxDanger =
        std::max(m_race->Board(0).DangerLevel(), m_race->Board(1).DangerLevel());
    const float cueDanger =
        m_mode == GameMode::Local ? maxDanger : localDanger;
    if (cueDanger >= 0.75f) {
      app->GetAudioManager()->Play(SFX_ID::Danger);
    }
    app->GetAudioManager()->SetMusicIntensity(
        1.f + (maxDanger >= 0.5f ? 0.07f * maxDanger : 0.f));
  }
}

void VersusState::RenderRace(const Theme::Canvas &ui, glm::vec2 screen) {
  using namespace Theme;
  float s = RaceScale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  auto &r = ui.renderer;
  const glm::mat4 down = glm::ortho(0.f, screen.x, screen.y, 0.f, -1.f, 1.f);
  r.BeginFrame(down);
  ui.Background(screen);
  r.EndFrame();

  const float time = static_cast<float>(SDL_GetTicks() % 3600000) / 1000.f;
  for (int i = 0; i < 2; i++) {
    glm::mat4 boardProj = down;
    if (!ReducedMotion && m_shakeTimer[i] > 0.f) {
      const float sx = Random::Float(-m_shakeIntensity[i], m_shakeIntensity[i]);
      const float sy = Random::Float(-m_shakeIntensity[i], m_shakeIntensity[i]);
      boardProj = glm::translate(boardProj, {sx, sy, 0.f});
    }
    r.BeginFrame(boardProj);
    Canvas board{r, ui.fonts, boardProj};
    auto &game = m_race->Board(i);
    auto center = at(i ? 176 : -176, 0);
    const float danger = game.DangerLevel();
    const float pulse =
        ReducedMotion ? 0.85f
                      : 0.55f + 0.45f * std::sin(time * (6.f + 6.f * danger));
    const bool isKingBoard =
        (i == 1 && m_mode == GameMode::Bot && m_botDiff == BotDifficulty::King);
    const glm::vec4 baseColor = isKingBoard ? BossGold : (i ? Pink : Lime);
    const auto border = danger > 0.f
                            ? glm::mix(baseColor, Cherry, danger * pulse)
                            : (isKingBoard ? glm::mix(BossGold, Cherry, 0.18f * pulse)
                                           : baseColor);
    board.Panel(center, glm::vec2(316, 616) * s, s, Surface, border);
    board.Rect(center, glm::vec2(300, 600) * s, Ink);
    if (m_app->profile.settings.showGrid) {
      game.GetGrid().RenderStaticGrid(Alpha(Edge, .65f));
    }
    game.Render(&r, ReducedMotion, m_app->profile.settings.showGhost);
    if (!ReducedMotion) {
      m_particles[i].Render(&r);
    }
    r.EndFrame();
  }

  r.BeginFrame(ui.projection);

  // Top-center match header: Rules + Clock + Series score
  const std::string header =
      std::string(m_rules == VersusRules::Battle ? "BATTLE" : "40L RACE") +
      "   " + FormatTime(static_cast<int>(m_matchTimeSec * 1000));
  ui.Label(header, at(0, 418), 14 * s, Paper, "Title");
  if (m_seriesWins[0] + m_seriesWins[1] + m_seriesDraws > 0) {
    ui.Label(std::to_string(m_seriesWins[0]) + " - " +
                 std::to_string(m_seriesWins[1]),
             at(0, 395), 13 * s, Muted, "Default");
  }

  for (int i = 0; i < 2; i++) {
    const auto &game = m_race->Board(i);
    const int x = i ? 176 : -176;
    const bool isKingBoard =
        (i == 1 && m_mode == GameMode::Bot && m_botDiff == BotDifficulty::King);
    const auto color = isKingBoard ? BossGold : (i ? Pink : Lime);
    std::string label;
    if (m_mode == GameMode::Bot) {
      label = i ? (isKingBoard
                       ? "KING"
                       : (std::string("CPU (") + BotDifficultyName(m_botDiff) + ")"))
                : "You";
    } else if (m_mode == GameMode::Local) {
      label = i ? "Player 2" : "Player 1";
    } else {
      label = i == m_local ? "You" : "Opponent";
    }
    ui.Label(label, at(x - 150, 383), 18 * s, color, "Title", 168 * s, 0);
    const std::string rightStat =
        m_rules == VersusRules::Race
            ? (std::to_string(game.GetLinesCleared()) + " / 40")
            : PaddedNumber(game.GetScore(), 6);
    ui.Label(rightStat, at(x + 150, 383), 17 * s, Paper, "Title", 126 * s, 1);

    const std::string subStat =
        (m_rules == VersusRules::Battle
             ? ("ATK " + std::to_string(m_race->AttacksSent(i)) + "   " +
                std::to_string(game.GetLinesCleared()) + "L   ")
             : (PaddedNumber(game.GetScore(), 5) + "   ")) +
        FormatPps(game.Pieces(), m_matchTimeSec);
    ui.Label(subStat, at(x, 357), 11 * s, Muted, "Default", 300 * s);

    if (m_rules == VersusRules::Race) {
      ui.Meter(at(x, 336), glm::vec2(300, 10) * s, game.GetLinesCleared() / 4,
               color);
    } else {
      const int pending = m_race->PendingGarbage(i);
      const int ready = m_race->ReadyGarbage(i);
      const float gaugeX = i ? 10.f : -10.f;
      ui.Rect(at(gaugeX, 0), glm::vec2(7, 600) * s, Alpha(Edge, 0.35f));
      if (pending > 0) {
        const int clamped = std::min(pending, Grid::VISIBLE_HEIGHT);
        const float cellH = 30.f * s;
        const float totalH = clamped * cellH;
        const float bottomY = at(gaugeX, -300).y;
        const float gaugePulse =
            ReducedMotion ? 0.85f : 0.55f + 0.45f * std::sin(time * 9.f);
        const glm::vec4 gaugeColor =
            ready > 0 ? Tint(Cherry, 0.25f * gaugePulse) : Pink;
        ui.Rect({at(gaugeX, 0).x, bottomY + totalH * 0.5f},
                glm::vec2(7 * s, totalH - 2 * s), gaugeColor);
      }
      ui.Rect(at(x, 336), glm::vec2(300, 2) * s, Alpha(color, 0.45f));
    }

    ui.Panel(at(x, -355), glm::vec2(316, 60) * s, s);
    ui.Label("Hold", at(x - 118, -336), 10 * s, game.CanHold() ? color : Muted);
    if (auto held = game.GetHeldPiece())
      RenderUtils::RenderPiecePreview(&r, *held, at(x - 118, -363), 14 * s);
    ui.Rect(at(x - 77, -355), glm::vec2(2, 44) * s, Edge);
    for (int k = 0; k < 5; k++)
      RenderUtils::RenderPiecePreview(&r, game.GetNextPiece(k),
                                      at(x - 51 + 45 * k, -355), 11 * s);

    const int combo = game.GetComboCount();
    if (combo > 1) {
      auto mult = std::to_string(game.ComboPercent());
      mult.insert(1, ".");
      ui.Label(std::to_string(combo) + " COMBO  " + mult + "x", at(x, -398),
               11 * s * (ReducedMotion ? 1.f : m_comboScale[i]),
               combo >= 4 ? Pink : Lime, "Title", 290 * s);
    }

    if (!ReducedMotion) {
      for (const auto &ft : m_floatingTexts[i]) {
        const glm::vec2 point{ft.position.x, screen.y - ft.position.y};
        ui.Label(ft.text, point - glm::vec2(0, 2.5f * s), 19 * s,
                 Alpha(Ink, ft.alpha), "Title", 290 * s);
        ui.Label(ft.text, point, 19 * s, Alpha(ft.color, ft.alpha), "Title",
                 290 * s);
      }
    }
  }

  const bool usePad = m_app->GetInputManager()->UsingGamepad();
  const std::string pausePrompt =
      usePad ? m_app->GetInputManager()->GamepadButtonName(
                   m_app->profile.settings.players[0].pad[size_t(Action::Pause)],
                   0, true) +
                   " / Esc to pause"
             : "Esc to pause";
  ui.Label(std::string(RulesName(m_rules)) + "   /   " + pausePrompt,
           at(0, -422), 12 * s, Muted, "Default");

  if (m_page == Page::Playing && m_race->Countdown()) {
    for (int sign : {-1, 1})
      ui.Label(std::to_string(m_race->Countdown()), at(176 * sign, 0), 78 * s,
               sign > 0 ? Pink : Lime);
  }
}

void VersusState::Render(Application *app, Renderer *renderer) {
  using namespace Theme;
  auto screen = app->GetFramebufferDimensions();
  float s = Scale(screen);
  auto at = [&](float y) { return screen * .5f + glm::vec2(0, y * s); };
  Canvas ui{*renderer, *app->GetTextRenderer(),
            RenderUtils::CreateUIProjection(screen)};
  if (m_race)
    RenderRace(ui, screen);
  else {
    renderer->BeginFrame(ui.projection);
    ui.Background(screen, true);
  }
  if (m_page != Page::Playing) {
    const float dialogH = (m_page == Page::Lobby)      ? 540.f
                          : (m_page == Page::Finished) ? 524.f
                                                       : 430.f;
    ui.Dialog(screen, glm::vec2(520, dialogH) * s, s);
    std::string title = ModeName(m_mode), hint;
    switch (m_page) {
    case Page::Setup:
      if (m_mode == GameMode::Bot && m_botDiff == BotDifficulty::King) {
        hint = "UNBEATABLE KING: 4-ply B2B engine + Sovereign boss theme";
      } else {
        hint = m_rules == VersusRules::Battle
                   ? "Send garbage lines with clears, T-spins, and combos"
                   : "First player to clear 40 lines wins";
      }
      ui.Label("Left / right to adjust options", at(-204), 12 * s, Muted,
               "Default");
      break;
    case Page::Lobby:
      title = "Online versus";
      hint = m_lanRooms.empty()
                 ? "Scanning LAN on UDP " + std::to_string(RaceLink::DiscoveryPort) +
                       "   /   Direct IPv4"
                 : "LAN match found! Click below to join";
      break;
    case Page::Address:
      title = "Join match";
      hint = "Enter IPv4 or IPv4:port";
      ui.Panel(at(34), glm::vec2(380, 52) * s, s, Raised, Lime);
      ui.Label(m_address.empty() ? ("127.0.0.1:" + std::to_string(m_port))
                                 : m_address,
               at(34), 20 * s, m_address.empty() ? Muted : Paper, "Default");
      break;
    case Page::Waiting:
      title = m_local ? "Connecting" : "Hosting";
      hint = m_local
                 ? "Connecting to host..."
                 : "Listening on TCP " + std::to_string(m_port) +
                       " (LAN broadcast active)";
      break;
    case Page::Error:
      title = "Match closed";
      hint = m_message;
      break;
    case Page::Paused:
      title = "Paused";
      hint = m_mode == GameMode::Online ? "Either player can resume"
                                        : ModeName(m_mode);
      break;
    case Page::Finished: {
      const int winner = m_race->Winner();
      if (winner == 2) {
        title = "Draw";
      } else if (m_mode == GameMode::Local) {
        title = winner ? "Player 2 wins" : "Player 1 wins";
      } else if (m_mode == GameMode::Bot) {
        if (m_botDiff == BotDifficulty::King) {
          title = winner == 0 ? "KING DETHRONED!" : "The King reigns";
        } else {
          title = winner == 0 ? "You win!" : "CPU wins";
        }
      } else {
        title = winner == m_local ? "You win!" : "Opponent wins";
      }
      hint = FormatTime(static_cast<int>(m_matchTimeSec * 1000)) +
             "   /   Series  " + std::to_string(m_seriesWins[0]) + " - " +
             std::to_string(m_seriesWins[1]);
      if (m_mode == GameMode::Online && m_rematchReady[1 - m_local] &&
          !m_rematchReady[m_local]) {
        hint = "Opponent wants a rematch!";
      }

      // Summary stat box for both boards
      ui.Panel(at(12), glm::vec2(452, 118) * s, s, Raised, Edge);
      const char *p0Name = m_mode == GameMode::Local
                               ? "P1"
                               : (m_local == 0 ? "You" : "Opponent");
      const char *p1Name = m_mode == GameMode::Bot
                               ? "CPU"
                               : (m_mode == GameMode::Local
                                      ? "P2"
                                      : (m_local == 1 ? "You" : "Opponent"));
      const auto &b0 = m_race->Board(0);
      const auto &b1 = m_race->Board(1);
      ui.Label(p0Name, screen * .5f + glm::vec2(-115, 48) * s, 14 * s,
               Theme::Lime, "Title");
      ui.Label(p1Name, screen * .5f + glm::vec2(115, 48) * s, 14 * s,
               Theme::Pink, "Title");
      ui.Rect(at(12), glm::vec2(1.5f, 88) * s, Edge);
      auto rowStat = [&](int side, const std::string &txt, float y) {
        ui.Label(txt, screen * .5f + glm::vec2(side ? 115 : -115, y) * s,
                 12 * s, Paper, "Default", 195 * s);
      };
      rowStat(0,
              std::to_string(b0.GetLinesCleared()) + " lines   " +
                  std::to_string(m_race->AttacksSent(0)) + " atk",
              18);
      rowStat(1,
              std::to_string(b1.GetLinesCleared()) + " lines   " +
                  std::to_string(m_race->AttacksSent(1)) + " atk",
              18);
      rowStat(0,
              PaddedNumber(b0.GetScore(), 6) + "   " +
                  FormatPps(b0.Pieces(), m_matchTimeSec),
              -12);
      rowStat(1,
              PaddedNumber(b1.GetScore(), 6) + "   " +
                  FormatPps(b1.Pieces(), m_matchTimeSec),
              -12);
      break;
    }
    case Page::Playing:
      break;
    }
    const float topY = dialogH * 0.5f - 54.f;
    ui.Label(title, at(topY), 30 * s, Paper, "Title", 460 * s);
    ui.Label(hint, at(topY - 46.f), 13 * s, Muted, "Default", 460 * s);
    DrawButtons(ui, m_buttons, m_selected);
  }
  renderer->EndFrame();
}
