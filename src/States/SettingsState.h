#pragma once

#include "FriendsService.h"
#include "GameState.h"
#include "OnlineTypes.h"
#include "UI/Button.h"
#include "UI/SettingsWidgets.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

class SettingsState : public GameState {
public:
  explicit SettingsState(
      SettingsUI::Category initialCategory = SettingsUI::Category::Gameplay);
  ~SettingsState() override;

  [[nodiscard]] static std::unique_ptr<SettingsState> OpenAccount() {
    return std::make_unique<SettingsState>(SettingsUI::Category::Account);
  }

  [[nodiscard]] static std::unique_ptr<SettingsState> OpenFriends() {
    auto state = OpenAccount();
    state->m_openFriends = true;
    return state;
  }

  void OnEnter(Application *) override;
  void OnExit() override;
  void HandleInput(Application *) override;
  void TextInput(const char *) override;
  void Update(Application *, float) override;
  void Render(Application *, Renderer *) override;
  void OnResize(int, int) override;
  bool Back() override;
  [[nodiscard]] WinterScreenPolicy WinterPolicy() const override {
    const bool editing = m_editingTag || m_editingFriendHandle || m_capture;
    return {!editing, !editing, false};
  }
  void GatherWinterObstacles(Seasonal::WinterWorld &) const override;

private:
  enum class FocusZone { Tabs, Content, Footer };

  static constexpr int kCatCount = static_cast<int>(SettingsUI::Category::Count);

  SettingsUI::Category m_category = SettingsUI::Category::Gameplay;
  FocusZone m_zone = FocusZone::Content;
  std::array<int, kCatCount> m_rowIndex{};
  std::array<float, kCatCount> m_scrollY{};
  std::array<float, kCatCount> m_targetScrollY{};
  int m_footerIndex = 1; // 0 = Reset tab, 1 = Back

  float m_sampleSeconds = 0.f;
  int m_sampleFrames = 0;
  float m_measuredFrameMs = 0.f;

  int m_controlsPlayer = 0; // 0 or 1 inside Controls category
  bool m_capture = false;
  bool m_editingTag = false;
  bool m_editingFriendHandle = false;
  std::string m_tagDraft;
  std::string m_friendHandleDraft;
  std::string m_armedConfirmKey;

  std::vector<SettingsUI::Item> m_items;
  std::vector<Button> m_tabButtons;
  std::vector<Button> m_footerButtons;

  std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
  std::vector<Online::DeviceInfo> m_devices;
  int m_selectedDeviceIdx = 0;
  bool m_devicesLoading = false;
  Online::FriendsSnapshot m_friendsSnap;
  int m_selectedFriendIdx = 0;
  int m_selectedIncomingIdx = 0;
  bool m_friendsLoading = false;
  enum class AccountGroup { None, SignIn, Friends, Devices, Manage };
  bool m_openFriends = false;
  AccountGroup m_accountGroup = AccountGroup::None;
  bool m_accountBusy = false;
  bool m_useDeviceFlow = false;
  bool m_accountNeedsRebuild = false;
  bool m_settingsDirty = false;
  std::string m_accountFeedback;
  float m_feedbackTime = 0;

  Online::OnlineStatus m_observedOnlineStatus = Online::OnlineStatus::Offline;
  bool m_observedAuth = false;
  bool m_observedPendingOAuth = false;
  bool m_observedPendingDeviceFlow = false;
  std::string m_observedPendingCode;
  std::string m_observedUserId;
  std::string m_observedUserHandle;
  bool m_observedIsGuest = true;
  std::vector<Online::OAuthProvider> m_observedLinkedProviders;
  std::string m_observedErrorMsg;
  Online::SyncPhase m_observedSyncPhase = Online::SyncPhase::Idle;
  bool m_observedSyncing = false;
  int64_t m_observedLastSyncMs = 0;
  size_t m_observedPendingOutbox = 0;
  size_t m_observedPendingUploads = 0;
  size_t m_observedConflictCount = 0;

  // Computed layout metrics (in UI Y-up framebuffer pixels)
  bool m_wide = true;
  float m_scale = 1.0f;
  glm::vec2 m_tabPanelCenter{};
  glm::vec2 m_tabPanelSize{};
  glm::vec2 m_viewOrigin{}; // bottom-left of scrollable viewport
  glm::vec2 m_viewSize{};
  float m_rowHeight = 47.0f;
  float m_rowGap = 9.0f;

  void DrawAccountHeader(const Theme::Canvas &ui) const;
  [[nodiscard]] float RowAreaHeight() const;
  [[nodiscard]] float RowWidth(int idx) const;
  void OpenGroup(AccountGroup group);
  void DrawProfileHeader(const Theme::Canvas &ui) const;
  void RebuildItems();
  void RebuildChrome();
  void RebuildAccountPreservingSelection();
  void RefreshAccountDevices();
  void RefreshFriends();
  bool SyncObservedOnlineState();
  void AdjustCurrentRow(int dir);
  void ActivateCurrentRow();
  void ResetCurrentCategory();
  void OpenSaveDirectory();
  void SwitchCategory(SettingsUI::Category next);
  void EnsureRowVisible(int idx);
  [[nodiscard]] float MaxScroll() const;
  [[nodiscard]] glm::vec2 RowCenter(int idx) const;
};
