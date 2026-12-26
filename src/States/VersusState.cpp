#include "VersusState.h"
#include "GameStateManager.h"
#include "Icons.h"
#include "MainMenuState.h"
#include "Random.h"
#include "RenderUtils.h"
#include "Seasonal/WinterWorld.h"
#include "online/OnlineClient.h"
#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>

namespace {
  constexpr glm::vec4 BossGold{1.0f, 0.78f, 0.18f, 1.f};
  constexpr float kBoardOffsetX = 186.f;
  constexpr float kGaugeOffsetX = 13.f;

  float Scale(glm::vec2 screen) {
    return Theme::Fit(screen, 600, 740);
  }
  float RaceScale(glm::vec2 screen) {
    return Theme::Fit(screen, 780, 880);
  }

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
  m_alive = std::make_shared<bool>(true);
  m_seriesWins = {};
  m_seriesDraws = 0;
  m_rematchReady = {};
  m_port = RaceLink::Port;
  m_rules = VersusRules::Battle;
  ResetRelayState(true);
  if (m_mode == GameMode::Online) {
    m_lanScanner = std::make_unique<RaceLink>();
    Show(Page::Lobby);
  } else {
    Show(Page::Setup);
  }
}

void VersusState::OnExit() {
  if (m_alive) {
    *m_alive = false;
  }
  if (m_page == Page::Address || m_page == Page::RoomCode) {
    SDL_StopTextInput(m_app->GetWindow());
  }
  CancelMatchmaking();
  ResetRelayState(true);
  if (m_link) {
    m_link->StopLan();
  }
  if (m_lanScanner) {
    m_lanScanner->StopLan();
  }
  m_app->GetAudioManager()->StopMusic();
}

void VersusState::Menu() {
  m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
  m_app->GetStateManager()->ChangeState(std::make_unique<MainMenuState>());
}

void VersusState::Show(Page page) {
  auto *audio = m_app->GetAudioManager();
  if (page == Page::Error) {
    audio->Play(SFX_ID::Error);
  } else if ((page == Page::Lobby || page == Page::Setup) &&
             m_page != Page::Lobby && m_page != Page::Setup) {
    audio->Play(SFX_ID::MenuBack);
  } else if (page == Page::Address || page == Page::Waiting) {
    audio->Play(SFX_ID::MenuSelect);
  }

  if ((m_page == Page::Address || m_page == Page::RoomCode) &&
      (page != Page::Address && page != Page::RoomCode)) {
    SDL_StopTextInput(m_app->GetWindow());
  }
  m_page = page;
  if (page != Page::Playing) {
    m_overlayAnim = Theme::ReducedMotion ? 1.f : 0.f;
  }
  if (page == Page::Address || page == Page::RoomCode) {
    SDL_StartTextInput(m_app->GetWindow());
  }

  if (page == Page::Setup || page == Page::Lobby || page == Page::Error) {
    CancelMatchmaking();
    ResetRelayState(true);
    if (m_link) {
      m_link->StopLan();
    }
    m_link.reset();
    m_race.reset();
    m_bot.reset();
    m_sent.clear();
    m_pending = {};
    m_rematchReady = {};
    m_time = 0.f;
    m_matchTimeSec = 0.0;
    if (page == Page::Setup || page == Page::Lobby) {
      audio->Play(m_app->MenuMusicTrack(), true, true);
    } else {
      audio->StopMusic();
    }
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
  if (next < 1024) {
    next = 65535;
  }
  if (next > 65535) {
    next = 1024;
  }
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

void VersusState::ResetRelayState(bool disconnect) {
  if (disconnect && m_link && m_link->IsRelay()) {
    if (m_link->Connected()) {
      m_link->SendRelayControl(R"({"type":"leave"})");
    }
    m_link->DisconnectRelay();
  }
  m_roomCode.clear();
  m_opponentHandle.clear();
  m_matchResultNote.clear();
  m_relayReady = false;
  m_peerReady = false;
  m_peerConnected = false;
  m_peerDisconnectedInGame = false;
  m_desyncDetected = false;
  m_resultClaimSent = false;
  m_relayMatchValidated = false;
  m_relayMatchStarted = false;
  m_spectatorCount = 0;
  m_relayTick = 0;
  m_specInputs0.clear();
  m_specInputs1.clear();
}

void VersusState::CreateRelayRoom() {
  if (!m_app || !m_app->Online() || !m_app->Online()->IsAuthenticated()) {
    m_relayStatus = "Sign in via Settings > Account for online rooms";
    m_app->GetAudioManager()->Play(SFX_ID::Error);
    Layout();
    return;
  }
  m_relayStatus = "Creating room...";
  Show(Page::RelayWaiting);
  const auto alive = m_alive;
  m_app->Online()->Multiplayer().CreateRoom(
      m_rules, [this, alive](bool ok,
                             std::optional<Online::RoomJoinResponse> res,
                             Online::OnlineNotice notice) {
        if (!alive || !*alive) return;
        if (!ok || !res) {
          m_message = notice.message.empty() ? "Could not create online room"
                                             : notice.message;
          Show(Page::Error);
          return;
        }
        EnterRelayRoom(*res);
      });
}

void VersusState::JoinRelayRoom(const std::string &code, bool spectator) {
  if (!m_app || !m_app->Online() || !m_app->Online()->IsAuthenticated()) {
    m_relayStatus = "Sign in via Settings > Account for online rooms";
    m_app->GetAudioManager()->Play(SFX_ID::Error);
    Show(Page::Lobby);
    return;
  }
  const std::string norm = Online::MultiplayerService::NormalizeRoomCode(code);
  if (!Online::MultiplayerService::IsValidRoomCode(norm)) {
    m_relayStatus = "Enter a valid 6-character room code";
    m_app->GetAudioManager()->Play(SFX_ID::Error);
    return;
  }
  m_relayStatus = spectator ? "Joining as spectator..." : "Joining room...";
  Show(Page::RelayWaiting);
  const auto alive = m_alive;
  m_app->Online()->Multiplayer().JoinRoom(
      norm, spectator,
      [this, alive](bool ok, std::optional<Online::RoomJoinResponse> res,
                    Online::OnlineNotice notice) {
        if (!alive || !*alive) return;
        if (!ok || !res) {
          m_message = notice.message.empty() ? "Could not join online room"
                                             : notice.message;
          Show(Page::Error);
          return;
        }
        EnterRelayRoom(*res);
      });
}

void VersusState::StartMatchmaking() {
  if (!m_app || !m_app->Online() || !m_app->Online()->IsAuthenticated()) {
    m_relayStatus = "Sign in via Settings > Account for matchmaking";
    m_app->GetAudioManager()->Play(SFX_ID::Error);
    Layout();
    return;
  }
  m_matchmaking = true;
  m_matchmakeTicketId.clear();
  m_matchmakePollTimer = 1.0f;
  m_matchmakeElapsed = 0.0f;
  m_relayStatus = "Searching for opponent...";
  Show(Page::RelayWaiting);
  const auto alive = m_alive;
  m_app->Online()->Multiplayer().JoinMatchmaking(
      m_rules, [this, alive](bool ok,
                             std::optional<Online::MatchmakeResponse> res,
                             Online::OnlineNotice notice) {
        if (!alive || !*alive || !m_matchmaking) return;
        if (!ok || !res) {
          m_matchmaking = false;
          m_message = notice.message.empty() ? "Matchmaking unavailable"
                                             : notice.message;
          Show(Page::Error);
          return;
        }
        if (res->matched) {
          m_matchmaking = false;
          Online::RoomJoinResponse jr;
          jr.roomCode = res->roomCode;
          jr.seat = res->seat;
          jr.isSpectator = false;
          jr.rules = res->rules;
          jr.wsTicket = res->wsTicket;
          jr.wsUrl = res->wsUrl;
          jr.expiresAtMs = res->expiresAtMs;
          EnterRelayRoom(jr);
        } else {
          m_matchmakeTicketId = res->ticketId;
          m_matchmakePollTimer = static_cast<float>(res->pollAfterMs) / 1000.f;
        }
      });
}

void VersusState::CancelMatchmaking() {
  if (m_matchmaking && !m_matchmakeTicketId.empty() && m_app && m_app->Online()) {
    m_app->Online()->Multiplayer().CancelMatchmaking(m_matchmakeTicketId, {});
  }
  m_matchmaking = false;
  m_matchmakeTicketId.clear();
  m_matchmakePollTimer = 0.f;
  m_matchmakeElapsed = 0.f;
}

void VersusState::EnterRelayRoom(const Online::RoomJoinResponse &joined) {
  ResetRelayState(true);
  m_rules = joined.rules;
  m_roomCode = joined.roomCode;
  m_local = joined.isSpectator ? 0 : static_cast<int>(joined.seat);
  m_link = std::make_unique<RaceLink>();
  const bool allowLoopback =
      m_app && m_app->Online() &&
      m_app->Online()->Config().allowInsecureLoopbackHttp;
  if (!m_link->ConnectRelay(joined.wsUrl, joined.roomCode,
                            static_cast<int>(joined.seat), joined.isSpectator,
                            allowLoopback)) {
    m_message = m_link->Error().empty() ? "Failed to open relay WebSocket"
                                        : m_link->Error();
    Show(Page::Error);
    return;
  }
  m_relayStatus = joined.isSpectator ? "Connected as spectator"
                                     : "Connecting to room...";
  Show(Page::RelayWaiting);
}

void VersusState::ProcessRelayControl() {
  if (!m_link || !m_link->IsRelay()) {
    return;
  }
  std::string raw;
  while (m_link->ReceiveRelayControl(raw)) {
    const auto j = nlohmann::json::parse(raw, nullptr, false);
    if (!j.is_object()) {
      continue;
    }
    const std::string type = j.value("type", "");
    if (j.contains("spectator_count") && j["spectator_count"].is_number_integer()) {
      m_spectatorCount = j["spectator_count"].get<int>();
    }
    if (j.contains("players") && j["players"].is_array()) {
      m_peerConnected = false;
      m_peerReady = false;
      for (const auto &p : j["players"]) {
        if (!p.is_object()) continue;
        const int seat = p.value("seat", -1);
        if (seat == m_local && !m_link->IsSpectator()) {
          m_relayReady = p.value("ready", m_relayReady);
        } else {
          m_peerConnected = p.value("connected", false);
          m_peerReady = p.value("ready", false);
          m_opponentHandle = p.value("handle", m_opponentHandle);
          if (m_page == Page::Finished && p.contains("rematch_ready")) {
            m_rematchReady[1 - m_local] = p.value("rematch_ready", false);
          }
        }
      }
    }

    if (type == "welcome") {
      m_rules = j.value("rules", 0) == 1 ? VersusRules::Race : VersusRules::Battle;
      m_relayStatus = m_link->IsSpectator()
                          ? "Spectating room " + m_roomCode
                          : "In room " + m_roomCode;
      Layout();
    } else if (type == "rules_updated") {
      m_rules = j.value("rules", 0) == 1 ? VersusRules::Race : VersusRules::Battle;
      m_relayReady = false;
      m_peerReady = false;
      Layout();
    } else if (type == "ready_state" || type == "rematch_state") {
      Layout();
    } else if (type == "peer_status") {
      const std::string status = j.value("status", "");
      if (j.value("role", "") == "player") {
        if (status == "disconnected") {
          m_peerDisconnectedInGame = (m_page == Page::Playing || m_page == Page::Paused);
          m_relayStatus = "Opponent disconnected (30s grace)";
        } else if (status == "reconnected" || status == "connected") {
          m_peerDisconnectedInGame = false;
          m_relayStatus = "Opponent connected";
        } else if (status == "left") {
          m_peerConnected = false;
          m_relayStatus = "Opponent left room";
        }
      }
      Layout();
    } else if (type == "start") {
      const uint32_t seed = static_cast<uint32_t>(j.value("seed", uint64_t{1}));
      m_rules = j.value("rules", 0) == 1 ? VersusRules::Race : VersusRules::Battle;
      m_relayMatchStarted = true;
      m_resultClaimSent = false;
      m_relayMatchValidated = false;
      m_desyncDetected = false;
      m_matchResultNote.clear();
      m_relayTick = 0;
      m_sent.clear();
      m_specInputs0.clear();
      m_specInputs1.clear();
      Start(seed);
    } else if (type == "desync") {
      m_desyncDetected = true;
    } else if (type == "match_end") {
      m_relayMatchValidated = j.value("validated", false);
      const std::string reason = j.value("end_reason", "");
      if (reason == "forfeit_disconnect") {
        m_matchResultNote = "Result: Forfeit (disconnect)";
      } else if (reason == "forfeit_leave") {
        m_matchResultNote = "Result: Forfeit (opponent left)";
      } else if (m_relayMatchValidated) {
        m_matchResultNote = "Server validated";
      } else {
        m_matchResultNote = "Disputed / unvalidated";
      }
      if (m_race && !m_race->Finished()) {
        Show(Page::Finished);
      }
      Layout();
    } else if (type == "error") {
      m_relayStatus = j.value("message", "Relay error");
    }
  }
}

void VersusState::Start(uint32_t seed) {
  m_seed = seed;
  if (m_link) {
    m_link->StopLan();
  }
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
  m_projectiles.clear();
  m_gaugeArrivalPulse = {};
  m_rimPulse = {};
  m_rimColor = {Theme::Lime, Theme::Pink};
  m_lastPieces = {};
  m_lastHeld = {-1, -1};
  m_lastCanHold = {true, true};
  m_nextPulse = {};
  m_holdPulse = {};
  m_countdownBeat = m_race->Countdown() > 0 ? 1.f : 0.f;
  m_arenaIntensity = 0.15f;
  m_arenaDanger = 0.0f;
  m_matchTimeSec = 0.0;
  m_app->ResetLiveAchievements();
  Show(Page::Playing);
  auto screen = m_app->GetFramebufferDimensions();
  OnResize(int(screen.x), int(screen.y));
  const bool useWinterKing =
      (m_app->IsWinterActive() &&
       m_app->profile.settings.musicMode == MusicMode::Seasonal);
  const Music_ID track =
    (m_mode == GameMode::Bot && m_botDiff == BotDifficulty::King)
    ? (useWinterKing ? Music_ID::WinterKingBGM : Music_ID::KingBGM)
    : AudioManager::TrackForMode(m_mode, m_app->IsWinterActive(),
                                 m_app->profile.settings.musicMode);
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
      auto halfBtn = [&](const char *name, float x, float y, auto fn,
                         glm::vec4 color, const char *icon = "") {
        m_buttons.emplace_back(name, screen * .5f + glm::vec2(x, y) * s,
                               glm::vec2(184.f, 44.f) * s, fn, color, icon);
      };
      auto thirdBtn = [&](const char *name, float x, float y, auto fn,
                          glm::vec4 color, const char *icon = "") {
        m_buttons.emplace_back(name, screen * .5f + glm::vec2(x, y) * s,
                               glm::vec2(122.f, 40.f) * s, fn, color, icon);
      };
      const std::string rulesLabel = std::string("Rules: ") + RulesName(m_rules);
      const std::string portLabel = "Port " + std::to_string(m_port);
      button(rulesLabel.c_str(), 126, [this] { CycleRules(); }, Theme::Pink, "",
             380.f, 42.f);
      halfBtn("Quick Match", -98.f, 70.f, [this] { StartMatchmaking(); },
              Theme::Lime, ICON_FA_SEARCH);
      halfBtn("Create Room", 98.f, 70.f, [this] { CreateRelayRoom(); },
              Theme::Pink, ICON_FA_PLUS);
      button("Join by Room Code", 16, [this] { Show(Page::RoomCode); },
             Theme::Blue, ICON_FA_LOCK, 380.f, 42.f);
      thirdBtn(portLabel.c_str(), -129.f, -54.f, [this] { CyclePort(1); },
               Theme::Blue);
      thirdBtn("Host TCP", 0.f, -54.f, [this] { Connect(true); }, Theme::Lime,
               ICON_FA_WIFI);
      thirdBtn("Join IP", 129.f, -54.f, [this] { Show(Page::Address); },
               Theme::Pink);
      const size_t lanCount = std::min<size_t>(m_lanRooms.size(), 2);
      for (size_t i = 0; i < lanCount; ++i) {
        const auto room = m_lanRooms[i];
        const std::string label =
            "LAN: " + room.ip + ":" + std::to_string(room.port) + " (" +
            (room.rules == VersusRules::Battle ? "Battle" : "Race") + ")";
        button(
            label.c_str(), -108.f - 44.f * float(i),
            [this, room] {
              m_rules = room.rules;
              Connect(false, room.ip, room.port);
            },
            Theme::Lime, ICON_FA_SIGNAL, 420.f, 38.f);
      }
      const float backY =
          lanCount == 0 ? -136.f : (-114.f - 44.f * float(lanCount));
      button("Main menu", backY, [this] { Menu(); }, Theme::Cherry, "", 250.f,
             44.f);
      break;
    }
    case Page::RoomCode: {
      button(m_joinSpectator ? "Role: Spectator" : "Role: Player", -24,
             [this] {
               m_joinSpectator = !m_joinSpectator;
               m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
               Layout();
             },
             Theme::Blue, "", 330.f, 44.f);
      button("Join Room", -80,
             [this] { JoinRelayRoom(m_roomCodeInput, m_joinSpectator); },
             Theme::Lime, ICON_FA_PLAY, 330.f, 46.f);
      button("Back", -136, [this] { Show(Page::Lobby); }, Theme::Cherry, "",
             240.f, 44.f);
      break;
    }
    case Page::RelayWaiting: {
      if (m_matchmaking) {
        button("Cancel Search", -96,
               [this] {
                 CancelMatchmaking();
                 Show(Page::Lobby);
               },
               Theme::Cherry, "", 280.f, 46.f);
      } else {
        if (!m_roomCode.empty()) {
          button("Copy Room Code", 4,
                 [this] {
                   SDL_SetClipboardText(m_roomCode.c_str());
                   m_relayStatus = "Copied code " + m_roomCode;
                   m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
                 },
                 Theme::Blue, ICON_FA_FILE, 280.f, 40.f);
        }
        if (m_link && m_link->IsRelay() && !m_link->IsSpectator()) {
          if (m_local == 0) {
            const std::string rLabel = std::string("Rules: ") + RulesName(m_rules);
            button(rLabel.c_str(), -46,
                   [this] {
                     const int nextRules = m_rules == VersusRules::Battle ? 1 : 0;
                     m_link->SendRelayControl(
                         std::string(R"({"type":"set_rules","rules":)") +
                         std::to_string(nextRules) + "}");
                   },
                   Theme::Pink, "", 300.f, 40.f);
          }
          button(m_relayReady ? "Cancel Ready" : "Ready!",
                 m_local == 0 ? -96.f : -56.f,
                 [this] {
                   m_relayReady = !m_relayReady;
                   m_link->SendRelayControl(
                       std::string(R"({"type":"ready","ready":)") +
                       (m_relayReady ? "true" : "false") + "}");
                   m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
                   Layout();
                 },
                 m_relayReady ? Theme::Blue : Theme::Lime, ICON_FA_PLAY, 300.f,
                 44.f);
        }
        button("Leave Room", -150, [this] { Show(Page::Lobby); }, Theme::Cherry,
               "", 240.f, 42.f);
      }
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
        else {
          Show(Page::Setup);
        }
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
      const bool isRelay = m_link && m_link->IsRelay();
      const bool isSpec = isRelay && m_link->IsSpectator();
      const bool waitingRematch =
        m_mode == GameMode::Online && m_rematchReady[m_local];
      const char *rematchText = waitingRematch ? "Waiting for peer..."
                                : (m_mode == GameMode::Online &&
                                   m_rematchReady[1 - m_local])
                                ? "Accept rematch"
                                : "Rematch";
      const float rematchY = m_mode == GameMode::Online ? -70.f : -62.f;
      if (!isSpec) {
        button(
          rematchText, rematchY,
        [this, isRelay] {
          if (isRelay) {
            if (!m_rematchReady[m_local]) {
              m_rematchReady[m_local] = true;
              m_link->SendRelayControl(R"({"type":"rematch"})");
              m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
              Layout();
            }
          } else if (m_mode == GameMode::Online) {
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
      }
      if (m_mode != GameMode::Online) {
        button("Match setup", -126, [this] { Show(Page::Setup); }, Theme::Blue,
               ICON_FA_COG, 330.f, 46.f);
      }
      button("Main menu", m_mode == GameMode::Online ? -138.f : -190.f,
             [this] { Menu(); }, Theme::Cherry, ICON_FA_HOME, 330.f, 46.f);
      break;
    }
    case Page::Playing:
      break;
  }
}

void VersusState::OnResize(int width, int height) {
  Layout();
  if (!m_race) {
    return;
  }
  glm::vec2 screen{static_cast<float>(width), static_cast<float>(height)};
  float s = RaceScale(screen);
  for (int i = 0; i < 2; i++)
    m_race->Board(i).SetBoardLayout(
      screen * .5f +
      glm::vec2((i ? kBoardOffsetX : -kBoardOffsetX) - 150.f, -300.f) *
      s,
      30 * s, m_app->GetRenderer());
}

void VersusState::TextInput(const char *text) {
  if (m_page == Page::Address) {
    for (; *text && m_address.size() < 21; ++text)
      if ((*text >= '0' && *text <= '9') || *text == '.' || *text == ':') {
        m_address += *text;
      }
  } else if (m_page == Page::RoomCode) {
    m_roomCodeInput = Online::MultiplayerService::NormalizeRoomCode(
        m_roomCodeInput + std::string(text));
  }
}

void VersusState::FocusLost() {
  if (m_page == Page::Playing || m_page == Page::Paused) {
    m_pending[m_local].controls = {};
    m_pending[m_local].forcePause = true;
  }
}

bool VersusState::Back() {
  if (m_page == Page::Setup || m_page == Page::Lobby ||
      m_page == Page::Finished) {
    Menu();
  } else if (m_page == Page::Paused || m_page == Page::Playing) {
    m_pending[m_local].controls.pressed |= Controls::Mask(Action::Pause);
  } else {
    Show(m_mode == GameMode::Online ? Page::Lobby : Page::Setup);
  }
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
      if (m_selected == 4) {
        CyclePort(dir);
        return;
      }
    }
  }
  if (m_page == Page::Address || m_page == Page::RoomCode) {
    std::string &buf = (m_page == Page::Address) ? m_address : m_roomCodeInput;
    if (input->IsKeyJustPressed(SDL_SCANCODE_BACKSPACE) && !buf.empty()) {
      buf.pop_back();
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_V) &&
        (SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
      if (auto *clipboard = SDL_GetClipboardText()) {
        buf.clear();
        TextInput(clipboard);
        SDL_free(clipboard);
      }
    }
  }
  if (m_page == Page::Playing || m_page == Page::Paused ||
      m_page == Page::Finished) {
    if (m_link && m_link->IsRelay() && m_link->IsSpectator()) {
      return;
    }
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
    if (m_page == Page::Playing) {
      return;
    }
  } else if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_EAST)) {
    Back();
    return;
  }
  app->HandleMenuNavigation(m_buttons, m_selected);
}

void VersusState::SpawnCallout(int player, float yDown, const std::string &text,
                               glm::vec4 color) {
  if (Theme::ReducedMotion || !m_race) {
    return;
  }
  const auto &cell = m_race->Board(player).GetCell();
  const glm::vec2 offset = cell.GetGridOffsets();
  const float boardW = Grid::WIDTH * cell.GetSize();
  m_floatingTexts[player].push_back(
  {{offset.x + boardW * 0.5f, yDown}, text, color, 1.35f, 1.0f});
}

void VersusState::ProcessBoardEvents(int player) {
  const auto &board = m_race->Board(player);
  const auto &cell = board.GetCell();
  const float cellSize = cell.GetSize();
  const glm::vec2 offset = cell.GetGridOffsets();

  if (const auto &drop = m_race->LastHardDrop(player)) {
    if (!Theme::ReducedMotion) {
      m_particles[player].EmitHardDropBurst(cell, *drop,
                                            m_race->LastDropDistance(player));
      if (m_app->IsWinterActive()) {
        m_particles[player].EmitWinterLockBurst(cell, *drop);
      }
      m_shakeTimer[player] = std::max(m_shakeTimer[player], 0.14f);
      m_shakeIntensity[player] = std::max(m_shakeIntensity[player], 4.5f);
    }
  }

  const int combo = board.GetComboCount();
  if (combo > m_lastCombo[player]) {
    m_comboScale[player] = 1.45f;
  }
  m_lastCombo[player] = combo;

  const PlaceResult &res = m_race->LastResult(player);
  if (res.locked && (res.linesCleared > 0 || res.tSpin || res.tSpinMini)) {
    if (!Theme::ReducedMotion) {
      if (res.tSpin || res.tSpinMini) {
        m_particles[player].EmitTSpinBurst(
          cell, board.LastLockedPiece(), res.tSpinMini, res.linesCleared);
      }
      if (res.linesCleared > 0) {
        m_particles[player].EmitLineClearBurst(cell, res, combo);
        if (m_app->IsWinterActive()) {
          m_particles[player].EmitIceLineShatter(cell, res, combo);
          m_app->GetAudioManager()->PlaySpatial(
              SFX_ID::IceCrack, player == 0 ? 0.30f : 0.70f, 1.0f, 0.85f);
        }
      }
    }
    float calloutRow = std::clamp(
                         static_cast<float>(board.LastLockedPiece().GetY() - Grid::BUFFER_ZONE),
                         2.f, 17.5f);
    float calloutY = offset.y + cellSize * calloutRow;
    if (!res.clearedLineIndices.empty()) {
      calloutRow = 0.f;
      calloutY = 0.f;
      for (int idx : res.clearedLineIndices) {
        calloutRow += static_cast<float>(idx - Grid::BUFFER_ZONE);
        calloutY += offset.y + static_cast<float>(idx - Grid::BUFFER_ZONE) * cellSize;
      }
      calloutRow /= static_cast<float>(res.clearedLineIndices.size());
      calloutY /= static_cast<float>(res.clearedLineIndices.size());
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
    if (m_rules == VersusRules::Battle) {
      if (res.garbageCanceled > 0) {
        SpawnCallout(player, calloutY + cellSize * 1.15f,
                     "BLOCKED " + std::to_string(res.garbageCanceled),
                     Theme::Tint(Theme::Blue, 0.45f));
      }
      if (res.attackSent > 0) {
        SpawnCallout(player, calloutY - cellSize * 1.15f,
                     "SENT +" + std::to_string(res.attackSent), Theme::Cherry);
        if (!Theme::ReducedMotion) {
          m_projectiles.push_back( {
            player, std::clamp(calloutRow, 0.5f, 19.5f), res.attackSent, 0.f,
            0.75f});
        }
      }
    }
    if (res.linesCleared >= 4 || res.tSpin || res.perfect ||
        (m_rules == VersusRules::Battle && res.attackSent >= 4)) {
      if (!Theme::ReducedMotion) {
        m_rimPulse[player] = 1.f;
        m_rimColor[player] =
          res.backToBack ? BossGold
          : (res.perfect ? Theme::Lime : Theme::Pink);
      }
      m_app->TriggerBloom(res.perfect || res.linesCleared >= 4 ? 0.22f : 0.14f);
      m_shakeTimer[player] = std::max(m_shakeTimer[player], 0.25f);
      m_shakeIntensity[player] = std::max(m_shakeIntensity[player], 8.5f);
    } else if (res.linesCleared > 0) {
      m_app->TriggerBloom(0.10f);
    }
  }

  const int garApplied = m_race->LastGarbageApplied(player);
  if (garApplied > 0) {
    if (!Theme::ReducedMotion) {
      m_particles[player].EmitGarbageSlamBurst(cell, garApplied);
    }
    SpawnCallout(player, offset.y + cellSize * 17.5f,
                 "GARBAGE +" + std::to_string(garApplied), Theme::Cherry);
    m_app->TriggerBloom(garApplied >= 4 ? 0.14f : 0.08f);
    m_shakeTimer[player] = std::max(m_shakeTimer[player], 0.26f);
    m_shakeIntensity[player] =
      std::max(m_shakeIntensity[player],
               std::min(11.f, 3.5f + static_cast<float>(garApplied) * 1.2f));
  }
}

void VersusState::Tick(RaceFrame a, RaceFrame b) {
  if (m_race->Finished()) {
    if (m_mode == GameMode::Online) {
      if (a.controls.Pressed(Action::Restart)) {
        m_rematchReady[0] = true;
      }
      if (b.controls.Pressed(Action::Restart)) {
        m_rematchReady[1] = true;
      }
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
  if (count != m_race->Countdown()) {
    if (m_race->Countdown() > 0) {
      m_countdownBeat = 1.f;
    }
    audio->PlayCountdown(m_race->Countdown());
  }

  auto buildAchCtx = [&](bool finished, bool won) {
    AchievementContext ctx{};
    ctx.finished = finished;
    ctx.won = won;
    ctx.isVersus = true;
    ctx.rules = m_rules;
    if (m_mode == GameMode::Bot) {
      ctx.botDiff = m_botDiff;
    }
    ctx.versusAttacksSent = m_race->AttacksSent(m_local);
    ctx.versusGarbageCanceled = m_race->GarbageCanceled(m_local);
    ctx.versusGarbageReceived = m_race->GarbageReceived(m_local);
    return ctx;
  };

  if (!m_race->Paused() && !m_race->Countdown()) {
    m_matchTimeSec += Race::Step;
    ProcessBoardEvents(0);
    ProcessBoardEvents(1);
    m_app->CheckLiveAchievements(m_race->Board(m_local),
                                 buildAchCtx(false, false));
  }

  if (m_race->Finished()) {
    const int winner = m_race->Winner();
    if (winner == 0 || winner == 1) {
      ++m_seriesWins[winner];
    } else if (winner == 2) {
      ++m_seriesDraws;
    }
    if (m_link && m_link->IsRelay() && !m_link->IsSpectator() &&
        !m_resultClaimSent) {
      m_resultClaimSent = true;
      Online::Mp::ResultClaimMsg claim;
      claim.winnerSeat = static_cast<uint8_t>(std::clamp(winner, 0, 2));
      claim.tick = m_relayTick;
      claim.score0 = static_cast<uint32_t>(std::max(0, m_race->Board(0).GetScore()));
      claim.score1 = static_cast<uint32_t>(std::max(0, m_race->Board(1).GetScore()));
      claim.lines0 = static_cast<uint16_t>(std::max(0, m_race->Board(0).GetLinesCleared()));
      claim.lines1 = static_cast<uint16_t>(std::max(0, m_race->Board(1).GetLinesCleared()));
      claim.attacks0 = static_cast<uint16_t>(std::max(0, m_race->AttacksSent(0)));
      claim.attacks1 = static_cast<uint16_t>(std::max(0, m_race->AttacksSent(1)));
      claim.durationMs = static_cast<uint32_t>(std::max(0.0, m_matchTimeSec * 1000.0));
      claim.finalHash = Online::Mp::HashRaceState(*m_race, m_relayTick);
      m_link->SendResultClaim(claim);
      m_matchResultNote = "Validating match result...";
    }
    Show(Page::Finished);
    audio->StopMusic();
    if (winner == 2) {
      audio->Play(SFX_ID::Draw);
    } else if (m_mode == GameMode::Local || winner == m_local) {
      audio->Play(SFX_ID::Victory);
    } else {
      audio->Play(SFX_ID::GameOver);
    }
    m_app->TriggerBloom(0.20f);
    const auto finCtx = buildAchCtx(true, winner == m_local);
    m_app->CheckLiveAchievements(m_race->Board(m_local), finCtx);
    m_app->profile.Finish(m_race->Board(m_local), winner == m_local, &finCtx);
  } else if (m_race->Paused() != (m_page == Page::Paused)) {
    audio->SetPaused(m_race->Paused());
    Show(m_race->Paused() ? Page::Paused : Page::Playing);
  }
}

void VersusState::UpdateVisuals(float dt) {
  const bool paused = (m_page == Page::Paused);
  if (m_race && !paused) {
    const int maxLines = std::max(m_race->Board(0).GetLinesCleared(),
                                  m_race->Board(1).GetLinesCleared());
    const int maxPending =
      std::max(m_race->PendingGarbage(0), m_race->PendingGarbage(1));
    const float maxDanger =
      std::max(m_race->Board(0).DangerLevel(), m_race->Board(1).DangerLevel());
    const float targetInt =
      std::clamp(0.15f + (static_cast<float>(maxLines) / 40.f) * 0.55f +
                 (static_cast<float>(std::min(maxPending, 10)) / 10.f) * 0.45f,
                 0.15f, 1.f);
    m_arenaIntensity += (targetInt - m_arenaIntensity) * std::min(1.f, dt * 3.f);
    m_arenaDanger += (maxDanger - m_arenaDanger) * std::min(1.f, dt * 6.f);
  }
  if (!paused && m_race && m_race->Countdown() > 0) {
    m_countdownBeat = std::max(0.f, m_countdownBeat - dt * 1.15f);
  }
  if (!paused) {
    for (auto &proj : m_projectiles) {
      proj.elapsed += dt;
      if (proj.elapsed >= proj.duration) {
        m_gaugeArrivalPulse[1 - proj.sender] = 0.22f;
      }
    }
    m_projectiles.erase(
      std::remove_if(m_projectiles.begin(), m_projectiles.end(),
    [](const GarbageProjectile & p) {
      return p.elapsed >= p.duration;
    }),
    m_projectiles.end());
  }

  for (int i = 0; i < 2; ++i) {
    if (!paused) {
      m_particles[i].Update(dt);
      m_gaugeArrivalPulse[i] = std::max(0.f, m_gaugeArrivalPulse[i] - dt);
      m_rimPulse[i] = std::max(0.f, m_rimPulse[i] - dt * 1.85f);
      m_nextPulse[i] = std::max(0.f, m_nextPulse[i] - dt * 4.2f);
      m_holdPulse[i] = std::max(0.f, m_holdPulse[i] - dt * 3.8f);
      if (m_race) {
        const auto &b = m_race->Board(i);
        const int pieces = b.Pieces();
        if (pieces != m_lastPieces[i]) {
          m_lastPieces[i] = pieces;
          if (!Theme::ReducedMotion) {
            m_nextPulse[i] = 1.f;
          }
        }
        const auto held = b.GetHeldPiece();
        const int curHeld = held ? static_cast<int>(held->GetType()) : -1;
        if ((m_lastCanHold[i] && !b.CanHold()) ||
            (curHeld >= 0 && curHeld != m_lastHeld[i])) {
          if (!Theme::ReducedMotion) {
            m_holdPulse[i] = 1.f;
          }
        }
        m_lastHeld[i] = curHeld;
        m_lastCanHold[i] = b.CanHold();
      }
    }
    if (!Theme::ReducedMotion && m_shakeTimer[i] > 0.f) {
      if (!paused) {
        m_shakeTimer[i] = std::max(0.f, m_shakeTimer[i] - dt);
      }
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
    if (!paused) {
      for (auto &ft : m_floatingTexts[i]) {
        ft.position.y -= 48.f * s * dt;
        ft.lifeTime -= dt;
        ft.alpha = std::clamp(ft.lifeTime, 0.f, 1.f);
      }
      m_floatingTexts[i].erase(
        std::remove_if(
          m_floatingTexts[i].begin(), m_floatingTexts[i].end(),
      [](const FloatingText & ft) {
        return ft.lifeTime <= 0.f;
      }),
      m_floatingTexts[i].end());
    }
  }
}

void VersusState::Update(Application *app, float dt) {
  UpdateButtons(m_buttons, m_selected, dt);
  UpdateVisuals(dt);
  if (m_page != Page::Playing) {
    m_overlayAnim =
        Theme::ReducedMotion ? 1.f : std::min(1.f, m_overlayAnim + dt / 0.18f);
  }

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

  if (m_matchmaking && !m_matchmakeTicketId.empty() && m_app && m_app->Online()) {
    m_matchmakeElapsed += dt;
    m_matchmakePollTimer -= dt;
    if (m_matchmakePollTimer <= 0.f) {
      m_matchmakePollTimer = 1.0f;
      const auto alive = m_alive;
      m_app->Online()->Multiplayer().PollMatchmaking(
          m_matchmakeTicketId,
          [this, alive](bool ok, std::optional<Online::MatchmakeResponse> res,
                        Online::OnlineNotice notice) {
            if (!alive || !*alive || !m_matchmaking) return;
            if (!ok || !res) {
              m_matchmaking = false;
              m_matchmakeTicketId.clear();
              m_message = notice.message.empty() ? "Matchmaking expired"
                                                 : notice.message;
              Show(Page::Error);
              return;
            }
            if (res->matched) {
              m_matchmaking = false;
              m_matchmakeTicketId.clear();
              Online::RoomJoinResponse jr;
              jr.roomCode = res->roomCode;
              jr.seat = res->seat;
              jr.isSpectator = false;
              jr.rules = res->rules;
              jr.wsTicket = res->wsTicket;
              jr.wsUrl = res->wsUrl;
              jr.expiresAtMs = res->expiresAtMs;
              EnterRelayRoom(jr);
            } else {
              m_matchmakePollTimer =
                  static_cast<float>(res->pollAfterMs) / 1000.f;
            }
          });
    }
  }

  if (m_link) {
    m_link->Poll();
    if (m_link->IsRelay()) {
      ProcessRelayControl();
    }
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
    if (m_link->IsRelay() && !m_race) {
      return;
    }
    if (m_link->IsRelay() && m_link->IsSpectator()) {
      Online::Mp::PeerInputMsg pi;
      while (m_link->ReceiveRelayInput(pi)) {
        if (pi.seat == 0) {
          m_specInputs0.push_back(pi);
        } else if (pi.seat == 1) {
          m_specInputs1.push_back(pi);
        }
      }
      while (!m_specInputs0.empty() && !m_specInputs1.empty()) {
        auto f0 = m_specInputs0.front();
        auto f1 = m_specInputs1.front();
        m_specInputs0.pop_front();
        m_specInputs1.pop_front();
        Tick(f0.frame, f1.frame);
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
      if (m_sent.size() >= 8 || !m_link->Send(m_pending[m_local], m_seed)) {
        break;
      }
      m_sent.push_back(m_pending[m_local]);
      if (m_link->IsRelay() && m_race && !m_race->Finished()) {
        ++m_relayTick;
        if (m_relayTick % 60 == 0) {
          m_link->SendStateHash(m_relayTick,
                                Online::Mp::HashRaceState(*m_race, m_relayTick));
        }
        if (m_relayTick % 30 == 0) {
          const auto &own = m_race->Board(m_local);
          Online::Mp::SnapshotMsg snap;
          snap.seat = static_cast<uint8_t>(m_local);
          snap.flags = static_cast<uint8_t>(
              (own.B2BActive() ? 1u : 0u) |
              (m_race->Finished() ? 2u : 0u) |
              (own.IsGameOver() ? 4u : 0u));
          snap.tick = m_relayTick;
          snap.score = static_cast<uint32_t>(std::max(0, own.GetScore()));
          snap.lines = static_cast<uint16_t>(std::max(0, own.GetLinesCleared()));
          snap.level = static_cast<uint8_t>(std::clamp(own.GetLevel(), 1, 255));
          snap.pendingGarbage =
              static_cast<uint8_t>(std::clamp(m_race->PendingGarbage(m_local), 0, 255));
          snap.attacksSent =
              static_cast<uint16_t>(std::max(0, m_race->AttacksSent(m_local)));
          snap.pieces = static_cast<uint16_t>(std::max(0, own.Pieces()));
          snap.combo = static_cast<uint8_t>(std::clamp(own.GetComboCount(), 0, 255));
          snap.hash = Online::Mp::HashRaceState(*m_race, m_relayTick);
          m_link->SendSnapshot(snap);
        }
      }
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
    if (!m_link->Receive(peer, seed)) {
      break;
    }
    if (!m_race) {
      if (m_local == 1) {
        m_rules = peer.rules;
      }
      Start(m_local ? seed : m_seed);
    }
    auto own = m_sent.front();
    m_sent.pop_front();
    if (m_local) {
      Tick(peer, own);
    } else {
      Tick(own, peer);
    }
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
  const bool isKingArena =
    (m_mode == GameMode::Bot && m_botDiff == BotDifficulty::King);
  ui.Background(screen, false, m_arenaIntensity, m_arenaDanger, isKingArena);
  m_app->RenderWinterBackdrop(screen);
  r.EndFrame();

  const float time = static_cast<float>(SDL_GetTicks() % 3600000) / 1000.f;
  for (int i = 0; i < 2; i++) {
    glm::mat4 boardProj = down;
    if (m_page != Page::Paused && !ReducedMotion && m_shakeTimer[i] > 0.f) {
      const float sx = Random::Float(-m_shakeIntensity[i], m_shakeIntensity[i]);
      const float sy = Random::Float(-m_shakeIntensity[i], m_shakeIntensity[i]);
      boardProj = glm::translate(boardProj, {sx, sy, 0.f});
    }
    r.BeginFrame(boardProj);
    Canvas board{r, ui.fonts, boardProj};
    auto &game = m_race->Board(i);
    auto center = at(i ? kBoardOffsetX : -kBoardOffsetX, 0);
    const float danger = game.DangerLevel();
    const float pulse =
      ReducedMotion ? 0.85f
      : 0.55f + 0.45f * std::sin(time * (6.f + 6.f * danger));
    const bool isKingBoard =
      (i == 1 && m_mode == GameMode::Bot && m_botDiff == BotDifficulty::King);
    const glm::vec4 baseColor = isKingBoard ? BossGold : (i ? Pink : Lime);
    glm::vec4 border = danger > 0.f
                       ? glm::mix(baseColor, Cherry, danger * pulse)
                       : (isKingBoard ? glm::mix(BossGold, Cherry, 0.18f * pulse)
                          : baseColor);
    if (!ReducedMotion && m_rimPulse[i] > 0.01f) {
      border = glm::mix(border, m_rimColor[i], m_rimPulse[i] * 0.85f);
    }
    board.Panel(center, glm::vec2(316, 616) * s, s, BoardWell, border);
    board.Rect(center, glm::vec2(300, 600) * s, BoardWell);
    if (m_app->profile.settings.showGrid) {
      game.GetGrid().RenderStaticGrid(Alpha(BoardRim, .45f));
    }
    game.Render(&r, ReducedMotion, m_app->profile.settings.showGhost,
                m_app->profile.settings.showDropTrail);
    if (!ReducedMotion) {
      m_particles[i].Render(&r);
    }
    r.EndFrame();
  }

  r.BeginFrame(ui.projection);

  // Top-center match header: Rules + Clock + Series score (single row to clear board headers)
  std::string header =
    std::string(m_rules == VersusRules::Battle ? "BATTLE" : "40L RACE") +
    "   " + FormatTime(static_cast<int>(m_matchTimeSec * 1000));
  if (m_link && m_link->IsRelay() && !m_roomCode.empty()) {
    header += (m_link->IsSpectator() ? "   [SPEC] " : "   ROOM ") + m_roomCode;
    if (m_link->RttMs() >= 0) {
      header += "  " + std::to_string(m_link->RttMs()) + "ms";
    }
    if (m_spectatorCount > 0) {
      header += "  (" + std::to_string(m_spectatorCount) + " watching)";
    }
  }
  if (m_seriesWins[0] + m_seriesWins[1] + m_seriesDraws > 0) {
    header += "   /   " + std::to_string(m_seriesWins[0]) + " - " +
              std::to_string(m_seriesWins[1]);
  }
  ui.Label(header, at(0, 418), 14 * s, Paper, "Title", 740 * s);
  if (m_peerDisconnectedInGame) {
    ui.Label("Opponent disconnected — waiting up to 30s to reconnect...",
             at(0, 398), 11 * s, Cherry, "Default", 640 * s);
  } else if (m_desyncDetected) {
    ui.Label("Warning: state hash mismatch detected", at(0, 398), 11 * s,
             Cherry, "Default", 640 * s);
  }

  for (int i = 0; i < 2; i++) {
    const auto &game = m_race->Board(i);
    const float x = i ? kBoardOffsetX : -kBoardOffsetX;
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
    if (game.B2BActive()) {
      ui.Label(subStat, at(x - 148, 357), 11 * s, Muted, "Default", 240 * s, 0);
      ui.Pill(at(x + 128, 357), glm::vec2(44, 17) * s, "B2B", s,
              isKingBoard ? BossGold : Pink, Paper);
    } else {
      ui.Label(subStat, at(x, 357), 11 * s, Muted, "Default", 300 * s);
    }

    if (m_rules == VersusRules::Race) {
      ui.Meter(at(x, 336), glm::vec2(300, 10) * s, game.GetLinesCleared() / 4,
               color);
    } else {
      const int pending = m_race->PendingGarbage(i);
      const int ready = m_race->ReadyGarbage(i);
      const float gaugeX = i ? kGaugeOffsetX : -kGaugeOffsetX;
      const glm::vec2 tubeCenter = at(gaugeX, 0);
      const glm::vec2 tubeSize = glm::vec2(15, 608) * s;
      const float arrivalBoost =
        ReducedMotion ? 0.f : (m_gaugeArrivalPulse[i] / 0.22f);
      const float gaugePulse =
        ReducedMotion ? 0.85f : 0.55f + 0.45f * std::sin(time * 9.f);
      const glm::vec4 gaugeColor =
        ready > 0 ? Tint(Cherry, 0.25f * gaugePulse) : Pink;
      const glm::vec4 tubeBorder =
        pending > 0 ? Tint(gaugeColor, 0.40f * arrivalBoost) : Edge;
      r.DrawRoundedPanel(glm::round(tubeCenter - tubeSize * 0.5f),
                         glm::round(tubeSize), Alpha(Surface, 0.92f), 5 * s,
                         std::max(1.f, 1.5f * s), tubeBorder, ui.projection);
      r.BeginBatchQuads();
      for (int row = 1; row < Grid::VISIBLE_HEIGHT; ++row) {
        const float ty = at(gaugeX, -300.f + static_cast<float>(row) * 30.f).y;
        glm::mat4 m = glm::translate(glm::mat4(1.f), {tubeCenter.x, ty, 0.f});
        m = glm::scale(m, {11.f * s, std::max(1.f, 1.f * s), 1.f});
        r.AddQuadToBatch(m, Alpha(Edge, 0.50f));
      }
      r.EndBatchQuads();
      if (pending > 0) {
        const int clamped = std::min(pending, Grid::VISIBLE_HEIGHT);
        const float cellH = 30.f * s;
        const float totalH = static_cast<float>(clamped) * cellH;
        const float bottomY = at(gaugeX, -300).y;
        const glm::vec4 barColor = Tint(gaugeColor, 0.55f * arrivalBoost);
        ui.Rect({tubeCenter.x, bottomY + totalH * 0.5f},
                glm::vec2(11 * s, totalH - 2 * s), barColor);
        ui.Rect({tubeCenter.x, bottomY + totalH - 1.5f * s},
                glm::vec2(11 * s, 2.5f * s), Tint(barColor, 0.55f));
        if (arrivalBoost > 0.01f) {
          ui.Rect({tubeCenter.x, bottomY + totalH},
                  glm::vec2(20 * s, 10 * s) *
                  (1.f + 0.4f * (1.f - arrivalBoost)),
                  Alpha(Tint(BossGold, 0.45f), 0.85f * arrivalBoost));
        }
        ui.Label(std::to_string(pending), at(gaugeX, 316), 11 * s,
                 ready > 0 ? Cherry : Pink, "Title", 22 * s);
      }
      ui.Rect(at(x, 336), glm::vec2(300, 2) * s, Alpha(color, 0.45f));
    }

    ui.Panel(at(x, -355), glm::vec2(316, 60) * s, s);
    const bool holdReady = game.CanHold();
    const float hPulse = ReducedMotion ? 0.f : m_holdPulse[i] * m_holdPulse[i];
    const glm::vec2 holdCenter = at(x - 118, -355);
    const glm::vec2 holdPedSize = glm::vec2(70, 48) * s * (1.f + 0.06f * hPulse);
    const glm::vec4 holdBaseFill =
      holdReady ? Alpha(Raised, 0.50f) : Alpha(Ink, 0.72f);
    const glm::vec4 holdBaseBorder =
      holdReady ? Alpha(color, 0.30f) : Alpha(Edge, 0.32f);
    r.DrawRoundedPanel(
      glm::round(holdCenter - holdPedSize * .5f), glm::round(holdPedSize),
      glm::mix(holdBaseFill, Alpha(color, 0.25f), hPulse * 0.55f), 7 * s,
      std::max(1.f, s),
      glm::mix(holdBaseBorder, holdReady ? Paper : color, hPulse * 0.6f),
      ui.projection);
    ui.Label("Hold", at(x - 118, -337), 9.5f * s, holdReady ? color : Muted);
    if (auto held = game.GetHeldPiece())
      RenderUtils::RenderPiecePreview(&r, *held, at(x - 118, -363),
                                      13.5f * s * (1.f + 0.14f * hPulse));
    ui.Rect(at(x - 77, -355), glm::vec2(2, 44) * s, Edge);

    const float nPulse = ReducedMotion ? 0.f : m_nextPulse[i] * m_nextPulse[i];
    const glm::vec2 next1Center = at(x - 51, -355);
    const glm::vec2 next1Size = glm::vec2(42, 48) * s * (1.f + 0.06f * nPulse);
    r.DrawRoundedPanel(
      glm::round(next1Center - next1Size * .5f), glm::round(next1Size),
      glm::mix(Alpha(Raised, 0.75f), Alpha(color, 0.25f), nPulse * 0.55f),
      7 * s, std::max(1.f, s),
      glm::mix(Alpha(color, 0.45f), Paper, nPulse * 0.55f), ui.projection);
    RenderUtils::RenderPiecePreview(&r, game.GetNextPiece(0), next1Center,
                                    13 * s * (1.f + 0.12f * nPulse));
    for (int k = 1; k < 5; k++)
      RenderUtils::RenderPiecePreview(
          &r, game.GetNextPiece(k),
          at(x - 6.f + static_cast<float>(41 * (k - 1)), -355), 10.5f * s);

    const int combo = game.GetComboCount();
    if (combo > 1) {
      auto mult = std::to_string(game.ComboPercent());
      mult.insert(1, ".");
      ui.Label(std::to_string(combo) + " COMBO  " + mult + "x", at(x, -400),
               11 * s * (ReducedMotion ? 1.f : m_comboScale[i]),
               combo >= 4 ? Pink : Lime, "Title", 290 * s);
    }

    if (!ReducedMotion) {
      for (const auto &ft : m_floatingTexts[i]) {
        const float age = std::clamp(1.35f - ft.lifeTime, 0.f, 1.35f);
        const float popT = std::min(1.f, age / 0.13f);
        const float u = popT - 1.f;
        const float popScale =
          0.58f + 0.42f * (1.f + 2.6f * u * u * u + 1.6f * u * u);
        const float fade = ft.alpha * std::min(1.f, age / 0.06f);
        const glm::vec2 point{ft.position.x, screen.y - ft.position.y};
        ui.Label(ft.text, point - glm::vec2(0, 2.5f * s), 19 * s * popScale,
                 Alpha(BoardWell, fade), "Title", 296 * s);
        ui.Label(ft.text, point, 19 * s * popScale, Alpha(ft.color, fade),
                 "Title", 296 * s);
      }
    }
  }

  if (!ReducedMotion && !m_projectiles.empty()) {
    r.BeginBatchQuads();
    for (const auto &proj : m_projectiles) {
      const float rawT = std::clamp(proj.elapsed / proj.duration, 0.f, 1.f);
      const float u = rawT < 0.5f
                      ? 2.f * rawT * rawT
                      : 1.f - std::pow(-2.f * rawT + 2.f, 2.f) * 0.5f;
      const int defender = 1 - proj.sender;
      const float startX = proj.sender ? kBoardOffsetX : -kBoardOffsetX;
      const float startY = 300.f - (proj.startRow + 0.5f) * 30.f;
      const float endX = defender ? kGaugeOffsetX : -kGaugeOffsetX;
      const int filled =
        std::clamp(m_race->PendingGarbage(defender), 1, Grid::VISIBLE_HEIGHT);
      const float endY = -300.f + (static_cast<float>(filled) - 0.5f) * 30.f;
      const glm::vec2 p0 = at(startX, startY);
      const glm::vec2 p2 = at(endX, endY);
      const glm::vec2 p1 = at((startX + endX) * 0.25f,
                              std::max(startY, endY) + 135.f);
      auto eval = [&](float t) {
        const float omt = 1.f - t;
        return omt * omt * p0 + 2.f * omt * t * p1 + t * t * p2;
      };
      constexpr int kSegments = 10;
      const float tailStart = std::max(0.f, u - 0.26f);
      const float sizeScale =
          1.f + static_cast<float>(std::min(proj.amount, 8)) * 0.06f;
      for (int seg = 0; seg < kSegments; ++seg) {
        const float t0 =
          tailStart +
          (u - tailStart) *
              (static_cast<float>(seg) / static_cast<float>(kSegments));
        const float t1 =
          tailStart +
          (u - tailStart) *
              (static_cast<float>(seg + 1) / static_cast<float>(kSegments));
        const glm::vec2 aPt = eval(t0);
        const glm::vec2 bPt = eval(t1);
        const glm::vec2 diff = bPt - aPt;
        const float segLen = std::hypot(diff.x, diff.y);
        if (segLen < 0.5f) {
          continue;
        }
        const float frac =
            static_cast<float>(seg + 1) / static_cast<float>(kSegments);
        const float angle = std::atan2(diff.y, diff.x);
        const float thickness = (2.5f + 7.5f * frac * frac) * s * sizeScale;
        const glm::vec4 col =
          glm::mix(Alpha(Cherry, 0.25f + 0.55f * frac),
                   Alpha(BossGold, 0.95f), frac * frac);
        glm::mat4 m =
          glm::translate(glm::mat4(1.f), {(aPt + bPt) * 0.5f, 0.f});
        m = glm::rotate(m, angle, {0.f, 0.f, 1.f});
        m = glm::scale(m, {segLen + 2.f * s, thickness, 1.f});
        r.AddQuadToBatch(m, col);
      }
      const glm::vec2 head = eval(u);
      const float haloSize = 20.f * s * sizeScale;
      glm::mat4 haloM = glm::translate(glm::mat4(1.f), {head, 0.f});
      haloM = glm::rotate(haloM, 0.785398f, {0.f, 0.f, 1.f});
      haloM = glm::scale(haloM, {haloSize, haloSize, 1.f});
      r.AddQuadToBatch(haloM, Alpha(BossGold, 0.36f));

      const float coreSize = 11.f * s * sizeScale;
      glm::mat4 coreM = glm::translate(glm::mat4(1.f), {head, 0.f});
      coreM = glm::rotate(coreM, 0.785398f, {0.f, 0.f, 1.f});
      coreM = glm::scale(coreM, {coreSize, coreSize, 1.f});
      r.AddQuadToBatch(coreM, Tint(BossGold, 0.65f));
    }
    r.EndBatchQuads();
  }

  const bool usePad = m_app->GetInputManager()->UsingGamepad();
  const std::string pausePrompt =
    usePad ? m_app->GetInputManager()->GamepadButtonName(
      m_app->profile.settings.players[0].pad[size_t(Action::Pause)],
      0, true) +
    " / Esc to pause"
    : "Esc to pause";
  ui.Label(std::string(RulesName(m_rules)) + "   /   " + pausePrompt,
           at(0, -424), 12 * s, Muted, "Default");

  if (m_page == Page::Playing && m_race->Countdown()) {
    const float beat = ReducedMotion ? 0.f : m_countdownBeat;
    const float expand = 1.f - beat;
    const float numSize = (78.f + (ReducedMotion ? 0.f : 28.f * std::pow(beat, 4.f))) * s;
    for (int sign : {
           -1, 1
         }) {
      const glm::vec2 c = at(kBoardOffsetX * static_cast<float>(sign), 0);
      const glm::vec4 cCol = sign > 0 ? Pink : Lime;
      if (!ReducedMotion && beat > 0.02f) {
        const float ringDim = (56.f + 78.f * expand) * s;
        r.DrawRoundedPanel(glm::round(c - glm::vec2(ringDim * 0.5f)),
                           glm::round(glm::vec2(ringDim)),
                           glm::vec4(0.f), ringDim * 0.5f,
                           std::max(1.5f, 3.5f * beat * s),
                           Alpha(cCol, 0.72f * beat), ui.projection);
      }
      ui.Label(std::to_string(m_race->Countdown()), c - glm::vec2(0, 6 * s),
               numSize, Ink);
      ui.Label(std::to_string(m_race->Countdown()), c, numSize, cCol);
    }
  }
}

void VersusState::Render(Application *app, Renderer *renderer) {
  using namespace Theme;
  auto screen = app->GetFramebufferDimensions();
  float s = Scale(screen);
  auto at = [&](float y) {
    return screen * .5f + glm::vec2(0, y * s);
  };
  Canvas ui{*renderer, *app->GetTextRenderer(),
            RenderUtils::CreateUIProjection(screen)};
  if (m_race) {
    RenderRace(ui, screen);
  } else {
    renderer->BeginFrame(ui.projection);
    ui.Background(screen, true);
    app->RenderWinterBackdrop(screen);
  }
  app->RenderWinterForeground(ui);
  if (m_page != Page::Playing) {
    const float dialogH = (m_page == Page::Lobby)          ? 560.f
                          : (m_page == Page::RelayWaiting) ? 480.f
                          : (m_page == Page::RoomCode)     ? 440.f
                          : (m_page == Page::Finished)     ? 540.f
                          : (m_page == Page::Setup)        ? 456.f
                          : 430.f;
    const float inv = 1.f - m_overlayAnim;
    const float ease = ReducedMotion ? 1.f : (1.f - inv * inv * inv);
    ui.Rect(screen * .5f, screen, Alpha(Ink, .84f * ease));
    const Canvas modal{
        ui.renderer, ui.fonts,
        ModalPopProjection(ui.projection, screen * .5f, m_overlayAnim)};
    modal.Dialog(screen, glm::vec2(520, dialogH) * s, s, 1.f, false);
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
        modal.Label("Left / right to adjust options", at(-204), 12 * s, Muted,
                    "Default");
        break;
      case Page::Lobby:
        title = "Online versus";
        if (!m_relayStatus.empty()) {
          hint = m_relayStatus;
        } else if (!app->Online() || !app->Online()->IsAuthenticated()) {
          hint = "Sign in (Settings > Account) for rooms, or use TCP / LAN";
        } else {
          hint = m_lanRooms.empty()
                     ? "Cloud relay ready   /   LAN UDP " +
                           std::to_string(RaceLink::DiscoveryPort)
                     : "Cloud relay ready   /   LAN match found!";
        }
        modal.Rect(at(-14), glm::vec2(380, 1.5f) * s, Edge);
        modal.Label("DIRECT TCP / LAN", at(-24), 10 * s, Muted, "Title", 220 * s);
        break;
      case Page::RoomCode:
        title = "Join room";
        hint = m_relayStatus.empty() ? "Enter 6-character room code"
                                     : m_relayStatus;
        modal.Panel(at(52), glm::vec2(340, 56) * s, s, Raised, Blue);
        modal.Label(m_roomCodeInput.empty() ? "ABC234" : m_roomCodeInput,
                    at(52), 26 * s, m_roomCodeInput.empty() ? Muted : Paper,
                    "Title");
        break;
      case Page::RelayWaiting:
        if (m_matchmaking) {
          title = "Quick match";
          hint = "Searching " + std::string(RulesName(m_rules)) + " queue...  " +
                 std::to_string(static_cast<int>(m_matchmakeElapsed)) + "s";
          modal.Label("Waiting for another online player", at(22), 14 * s,
                      Paper, "Default", 440 * s);
        } else {
          title = m_link && m_link->IsSpectator() ? "Spectating" : "Online room";
          hint = m_relayStatus.empty() ? "Share the room code with your friend"
                                       : m_relayStatus;
          modal.Panel(at(96), glm::vec2(300, 58) * s, s, Raised, Pink);
          modal.Label(m_roomCode.empty() ? "......" : m_roomCode, at(96),
                      28 * s, Paper, "Title");
          std::string seatLine;
          if (m_link && m_link->IsSpectator()) {
            seatLine = "Spectators: " + std::to_string(m_spectatorCount) +
                       "   /   Waiting for match start";
          } else {
            seatLine = std::string("You: ") + (m_relayReady ? "READY" : "Not ready") +
                       "   /   " +
                       (m_peerConnected
                            ? ((m_opponentHandle.empty() ? "Peer" : m_opponentHandle) +
                               ": " + (m_peerReady ? "READY" : "Not ready"))
                            : "Waiting for opponent...");
          }
          modal.Label(seatLine, at(48), 12 * s, Muted, "Default", 460 * s);
        }
        break;
      case Page::Address:
        title = "Join match";
        hint = "Enter IPv4 or IPv4:port";
        modal.Panel(at(34), glm::vec2(380, 52) * s, s, Raised, Lime);
        modal.Label(m_address.empty() ? ("127.0.0.1:" + std::to_string(m_port))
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
        if (m_link && m_link->IsRelay() && !m_matchResultNote.empty()) {
          hint += "   /   " + m_matchResultNote;
        }

        // Summary stat box for both boards
        modal.Panel(at(58), glm::vec2(452, 118) * s, s, Raised, Edge);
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
        modal.Label(p0Name, screen * .5f + glm::vec2(-115, 94) * s, 14 * s,
                    Theme::Lime, "Title");
        modal.Label(p1Name, screen * .5f + glm::vec2(115, 94) * s, 14 * s,
                    Theme::Pink, "Title");
        modal.Rect(at(58), glm::vec2(1.5f, 88) * s, Edge);
        auto rowStat = [&](int side, const std::string & txt, float y) {
          modal.Label(txt, screen * .5f + glm::vec2(side ? 115 : -115, y) * s,
                      12 * s, Paper, "Default", 195 * s);
        };
        rowStat(0,
                m_rules == VersusRules::Battle
                ? (std::to_string(b0.GetLinesCleared()) + " lines   " +
                   std::to_string(m_race->AttacksSent(0)) + " atk")
                : (std::to_string(b0.GetLinesCleared()) + " / 40 lines   " +
                   std::to_string(b0.Quads()) + " quads"),
                64);
        rowStat(1,
                m_rules == VersusRules::Battle
                ? (std::to_string(b1.GetLinesCleared()) + " lines   " +
                   std::to_string(m_race->AttacksSent(1)) + " atk")
                : (std::to_string(b1.GetLinesCleared()) + " / 40 lines   " +
                   std::to_string(b1.Quads()) + " quads"),
                64);
        rowStat(0,
                PaddedNumber(b0.GetScore(), 6) + "   " +
                FormatPps(b0.Pieces(), m_matchTimeSec),
                34);
        rowStat(1,
                PaddedNumber(b1.GetScore(), 6) + "   " +
                FormatPps(b1.Pieces(), m_matchTimeSec),
                34);
        break;
      }
      case Page::Playing:
        break;
    }
    const float topY = dialogH * 0.5f - 54.f;
    modal.Label(title, at(topY), 30 * s, Paper, "Title", 460 * s);
    modal.Label(hint, at(topY - 46.f), 13 * s, Muted, "Default", 460 * s);
    DrawButtons(modal, m_buttons, m_selected);
  }
  renderer->EndFrame();
}

void VersusState::GatherWinterObstacles(Seasonal::WinterWorld &world) const {
  if (!m_app || !m_race || m_page != Page::Playing) {
    return;
  }
  const glm::vec2 screen = m_app->GetFramebufferDimensions();
  const float s = RaceScale(screen);
  auto at = [&](float x, float y) {
    return screen * 0.5f + glm::vec2(x, y) * s;
  };
  for (int i = 0; i < 2; ++i) {
    const float x = i ? kBoardOffsetX : -kBoardOffsetX;
    world.RegisterObstacle({at(x, 0), glm::vec2(316, 616) * s, true, true, true,
                            static_cast<uint32_t>(i + 1)});
    world.RegisterObstacle(
        {at(x, -355), glm::vec2(316, 60) * s, false, true, false, 0});
  }
  world.ConfigureSceneDecor(Seasonal::DecorSceneKind::Versus, screen,
                            350.0f * s);
}
