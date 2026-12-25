#pragma once

#include "UI/Theme.h"
#include <functional>
#include <string>
#include <vector>

class Application;

namespace SettingsUI {

enum class Category : int {
  Gameplay = 0,
  Appearance = 1,
  Winter = 2,
  Audio = 3,
  Controls = 4,
  Performance = 5,
  Account = 6,
  SavesReset = 7,
  Count = 8,
};

enum class ItemKind {
  TagEdit,
  Meter,
  Toggle,
  Stepper,
  Action,
  ActionConfirm,
  KeyBind,
  InfoReadout,
};

struct Item {
  std::string label;
  std::string description;
  ItemKind kind = ItemKind::Toggle;
  int keyActionIndex = -1;
  bool isSubPlayerToggle = false;
  std::function<bool()> isEnabled;
  std::function<std::string()> valueText;
  std::function<float()> meterFraction;
  std::function<void(int dir)> adjust;
  std::function<void()> activate;
  std::function<glm::vec4()> valueColor = {};
};

struct RowHit {
  glm::vec2 center{};
  glm::vec2 size{};
};

void DrawSettingRow(const Theme::Canvas &ui, const Item &item,
                    glm::vec2 center, glm::vec2 size, float scale,
                    bool selected, bool enabled, bool editingTag,
                    const std::string &tagDraft, bool capturingKey,
                    bool confirmArmed, int controlsPlayer,
                    const Application &app, glm::vec4 accent);

} // namespace SettingsUI
