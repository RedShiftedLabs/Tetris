#pragma once
#include "BotPlayer.h"
#include "GameState.h"
#include "Graphics/ParticleSystem.h"
#include "RaceLink.h"
#include "UI/Button.h"
#include <array>
#include <deque>
#include <vector>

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

private:
  GameMode m_mode;
  enum class Page {
    Setup,
    Lobby,
    Address,
    Waiting,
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

  // Series & rematch tracking
  std::array<int, 2> m_seriesWins{};
  int m_seriesDraws = 0;
  std::array<bool, 2> m_rematchReady{};

  void Show(Page);
  void Layout();
  void Menu();
  void Connect(bool host, const std::string &ipOverride = "",
               uint16_t portOverride = 0);
  void Start(uint32_t seed);
  void Tick(RaceFrame a, RaceFrame b);
  void ProcessBoardEvents(int player);
  void EmitHardDropParticles(int player, const Tetromino &piece);
  void EmitLineClearParticles(int player, const PlaceResult &result);
  void EmitGarbageParticles(int player, int lines);
  void SpawnCallout(int player, float yDown, const std::string &text,
                    glm::vec4 color);
  void RenderRace(const Theme::Canvas &, glm::vec2);
  void UpdateVisuals(float dt);
  void CyclePort(int dir);
  void CycleRules();
  void CycleBotDifficulty(int dir);
};
