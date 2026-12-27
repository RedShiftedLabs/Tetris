#pragma once
#include "BotPlayer.h"
#include "GameState.h"
#include "Graphics/ParticleSystem.h"
#include "RaceLink.h"
#include "UI/Button.h"
#include <array>
#include <deque>
#include <vector>

namespace Online {
struct RoomJoinResponse;
}

class VersusState : public GameState {
public:
  explicit VersusState(GameMode mode) : m_mode(mode) {}
  void OnEnter(Application *) override;
  void OnExit() override;
  void HandleInput(Application *) override;
  void Update(Application *, float) override;
  void Render(Application *, Renderer *) override;
  void OnResize(int, int) override;
  void FocusLost() override;
  void TextInput(const char *) override;
  bool Back() override;
  [[nodiscard]] WinterScreenPolicy WinterPolicy() const override {
    const bool modal = (m_page != Page::Playing);
    return {!modal, false, m_page == Page::Playing};
  }
  void GatherWinterObstacles(Seasonal::WinterWorld &) const override;

private:
  GameMode m_mode;
  enum class Page {
    Setup,
    Lobby,
    Address,
    RoomCode,
    Waiting,
    RelayWaiting,
    Playing,
    Paused,
    Finished,
    Error
  };
  Page m_page = Page::Setup;
  VersusRules m_rules = VersusRules::Battle;
  BotDifficulty m_botDiff = BotDifficulty::Novice;
  std::unique_ptr<BotPlayer> m_bot;
  std::unique_ptr<Race> m_race;
  std::unique_ptr<RaceLink> m_link;
  std::unique_ptr<RaceLink> m_lanScanner;
  std::vector<LanRoom> m_lanRooms;
  std::deque<RaceFrame> m_sent;
  std::array<RaceFrame, 2> m_pending{};
  int m_local = 0;
  uint16_t m_port = RaceLink::Port;
  uint32_t m_seed = 0;
  double m_matchTimeSec = 0.0;
  std::string m_address, m_message;
  std::vector<Button> m_buttons;
  int m_selected = 0;
  float m_time = 0.f;

  // Per-board visual juice
  struct FloatingText {
    glm::vec2 position;
    std::string text;
    glm::vec4 color;
    float lifeTime = 1.4f;
    float alpha = 1.0f;
  };
  std::array<ParticleSystem, 2> m_particles;
  std::array<float, 2> m_shakeTimer{};
  std::array<float, 2> m_shakeIntensity{};
  std::array<std::vector<FloatingText>, 2> m_floatingTexts;
  std::array<float, 2> m_comboScale{1.f, 1.f};
  std::array<int, 2> m_lastCombo{};
  struct GarbageProjectile {
    int sender = 0;
    float startRow = 10.f;
    int amount = 1;
    float elapsed = 0.0f;
    float duration = 0.75f;
  };
  std::vector<GarbageProjectile> m_projectiles;
  std::array<float, 2> m_gaugeArrivalPulse{};
  std::array<float, 2> m_rimPulse{};
  std::array<glm::vec4, 2> m_rimColor{Theme::Lime, Theme::Pink};
  std::array<int, 2> m_lastPieces{};
  std::array<int, 2> m_lastHeld{-1, -1};
  std::array<bool, 2> m_lastCanHold{true, true};
  std::array<float, 2> m_nextPulse{};
  std::array<float, 2> m_holdPulse{};
  float m_countdownBeat = 0.0f;
  float m_overlayAnim = 1.0f;
  float m_arenaIntensity = 0.15f;
  float m_arenaDanger = 0.0f;

  // Series & rematch tracking
  std::array<int, 2> m_seriesWins{};
  int m_seriesDraws = 0;
  std::array<bool, 2> m_rematchReady{};

  // Online WSS Relay state
  std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
  std::string m_roomCodeInput;
  std::string m_roomCode;
  std::string m_relayStatus;
  std::string m_matchmakeTicketId;
  std::string m_opponentHandle;
  std::string m_matchResultNote;
  bool m_joinSpectator = false;
  bool m_matchmaking = false;
  bool m_relayReady = false;
  bool m_peerReady = false;
  bool m_peerConnected = false;
  bool m_peerDisconnectedInGame = false;
  bool m_desyncDetected = false;
  bool m_resultClaimSent = false;
  bool m_relayMatchValidated = false;
  bool m_relayMatchStarted = false;
  int m_spectatorCount = 0;
  float m_matchmakePollTimer = 0.f;
  float m_matchmakeElapsed = 0.f;
  uint32_t m_relayTick = 0;
  std::deque<Online::Mp::PeerInputMsg> m_specInputs0;
  std::deque<Online::Mp::PeerInputMsg> m_specInputs1;

  void Show(Page);
  void Layout();
  void Menu();
  void Connect(bool host, const std::string &ipOverride = "",
               uint16_t portOverride = 0);
  void CreateRelayRoom();
  void JoinRelayRoom(const std::string &code, bool spectator);
  void StartMatchmaking();
  void CancelMatchmaking();
  void EnterRelayRoom(const Online::RoomJoinResponse &joined);
  void ProcessRelayControl();
  void ResetRelayState(bool disconnect = true);
  void Start(uint32_t seed);
  void Tick(RaceFrame a, RaceFrame b);
  void ProcessBoardEvents(int player);
  void SpawnCallout(int player, float yDown, const std::string &text,
                    glm::vec4 color);
  void RenderRace(const Theme::Canvas &, glm::vec2);
  void UpdateVisuals(float dt);
  void CyclePort(int dir);
  void CycleRules();
  void CycleBotDifficulty(int dir);
};
