#pragma once

#include "GameState.h"
#include "UI/Button.h"
#include "UI/SettingsWidgets.h"
#include <array>
#include <string>
#include <vector>

class SettingsState : public GameState {
public:
  void OnEnter(Application *) override;
  void OnExit() override;
  void HandleInput(Application *) override;
  void TextInput(const char *) override;
  void Update(Application *, float) override;
  void Render(Application *, Renderer *) override;
  void OnResize(int, int) override;
  bool Back() override;
  [[nodiscard]] WinterScreenPolicy WinterPolicy() const override {
    const bool editing = m_editingTag || m_capture;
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

  int m_controlsPlayer = 0; // 0 or 1 inside Controls category
  bool m_capture = false;
  bool m_editingTag = false;
  std::string m_tagDraft;
  std::string m_armedConfirmKey;

  std::vector<SettingsUI::Item> m_items;
  std::vector<Button> m_tabButtons;
  std::vector<Button> m_footerButtons;

  // Computed layout metrics (in UI Y-up framebuffer pixels)
  bool m_wide = true;
  float m_scale = 1.0f;
  glm::vec2 m_tabPanelCenter{};
  glm::vec2 m_tabPanelSize{};
  glm::vec2 m_viewOrigin{}; // bottom-left of scrollable viewport
  glm::vec2 m_viewSize{};
  float m_rowHeight = 47.0f;
  float m_rowGap = 9.0f;

  void RebuildItems();
  void RebuildChrome();
  void AdjustCurrentRow(int dir);
  void ActivateCurrentRow();
  void ResetCurrentCategory();
  void OpenSaveDirectory();
  void SwitchCategory(SettingsUI::Category next);
  void EnsureRowVisible(int idx);
  [[nodiscard]] float MaxScroll() const;
  [[nodiscard]] glm::vec2 RowCenter(int idx) const;
};
