#pragma once
#include "GameMode.h"
#include "GameState.h"
#include "Replay.h"
#include "UI/Button.h"
#include <optional>
#include <string>
#include <vector>

class MainMenuState : public GameState {
public:
  ~MainMenuState() override;
  void OnEnter(Application *) override;
  void OnExit() override;
  void HandleInput(Application *) override;
  void TextInput(const char *) override;
  void Update(Application *, float) override;
  void Render(Application *, Renderer *) override;
  void OnResize(int, int) override { Layout(); }
  bool Back() override;
  [[nodiscard]] WinterScreenPolicy WinterPolicy() const override {
    const bool modal = (m_page == Page::Replace);
    return {!modal, !modal, false};
  }
  void GatherWinterObstacles(Seasonal::WinterWorld &) const override;

private:
  enum class Page {
    Home,
    Play,
    SoloSetup,
    Saved,
    Replace,
    Records,
    Stats,
    Achievements
  };
  Page m_page = Page::Home;
  int m_record = 0;
  int m_recordSprintTarget = 40;
  int m_selectedRecordRow = 0;
  int m_hoveredRecordRow = -1;
  int m_hoveredAchCard = -1;
  bool m_onlinePillHovered = false;
  int m_achPage = 0;
  RunConfig m_soloConfig;
  std::string m_seedInput;
  bool m_editingSeed = false;
  std::string m_recordNameDraft;
  bool m_editingRecordName = false;
  float m_recordAnim = 1.0f;

  std::optional<ReplayData> m_lastReplay;
  std::optional<ReplayData> m_bestReplay;

  std::vector<std::shared_ptr<TetrisGame>> m_runs;
  int m_slot = 0;
  bool m_fromPlay = false;
  bool m_replaceFailed = false;
  std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
  uint64_t m_observedSyncApplyEpoch = 0;
  bool m_observedSavedSlotConflict = false;
  bool m_resolvingConflict = false;
  std::string m_conflictNotice;
  void SwitchRun(int direction);
  void SwitchRecord(int direction);
  void SelectRecordMode(int modeIndex);
  void SelectSprintTarget(int targetLines);
  void BeginRenameRecord();
  void CommitRenameRecord();
  void LaunchRecordMode();
  void SwitchAchievementPage(int direction);
  void RefreshSetupReplays();
  void AdjustSoloSetup(int row, int dir);
  void Saved(const Theme::Canvas &, glm::vec2, float) const;
  std::vector<Button> m_buttons;
  int m_selected = 0;
  float m_pageAnim = 1.0f;
  void Open(Page page, SFX_ID cue = SFX_ID::MenuSelect, int selected = 0);
  void Layout();
  void Records(const Theme::Canvas &, glm::vec2, float) const;
};
