#include "SettingsWidgets.h"
#include "Application.h"
#include "Icons.h"
#include "InputManager.h"
#include "TetrisCell.h"
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cmath>

namespace SettingsUI {

// A stepped, two-tone cloud drawn on the same pixel grid as the menu art.
void DrawSaveCloud(const Theme::Canvas &ui, glm::vec2 center, float scale) {
  using namespace Theme;
  const float px = std::max(1.f, std::round(4.f * scale));
  const auto origin = glm::round(center);
  const auto blue = glm::vec4{.28f, .53f, .96f, 1};
  const auto ice = glm::vec4{.66f, .86f, 1, 1};
  const auto white = glm::vec4{.97f, .99f, 1, 1};
  auto block = [&](float x, float y, float w, float h, glm::vec4 color) {
    ui.Rect(origin + glm::vec2(x, y) * px, glm::vec2(w, h) * px, color);
  };
  for (int i = 0; i < 3; ++i) {
    const auto color = i == 0 ? blue : (i == 1 ? ice : white);
    const float inset = static_cast<float>(i);
    const float y = i == 0 ? -1.f : (i == 1 ? 0.f : 1.5f);
    block(0, y - 2, 30 - 2 * inset, 7 - inset, color);
    block(0, y - 2, 26 - 2 * inset, 11 - inset, color);
    block(-1, y, 19 - 2 * inset, 11 - inset, color);
    block(-1, y + 3, 13 - 2 * inset, 10 - inset, color);
    block(-1, y + 6, 9 - 2 * inset, 4, color);
  }
  const auto ink = glm::vec4{.10f, .14f, .31f, 1};
  for (float side : {-1.f, 1.f}) {
    block(4 * side, 0, 2, 3, ink);
    block(7 * side, -2, 3, 1, glm::vec4{1, .58f, .76f, 1});
    const float y = side * 5;
    block(20 * side, y, 5, 1, HolidayGold);
    block(20 * side, y, 1, 5, HolidayGold);
    block(24 * side, -y, 2, 2, Pink);
    block(16 * side, -y * 1.5f, 1, 1, ice);
  }
  block(0, -3, 3, 1, ink);
  block(-2, -2, 1, 1, ink);
  block(2, -2, 1, 1, ink);
}

void DrawSettingRow(const Theme::Canvas &ui, const Item &item, glm::vec2 center,
                    glm::vec2 size, float scale, bool selected, bool enabled,
                    bool editingTag, const std::string &tagDraft,
                    bool capturingKey, bool confirmArmed, int controlsPlayer,
                    const Application &app, glm::vec4 accent) {
  using namespace Theme;
  if (item.kind == ItemKind::PrimaryAction) {
    const auto fill = enabled ? (selected ? Tint(Lime, .15f) : Lime) : Raised;
    const auto text = enabled ? OnAccent(fill) : Muted;
    ui.Panel(center, size, scale, fill,
             selected ? Paper : glm::mix(fill, Ink, .2f));
    ui.Label(item.valueText(), center, 16 * scale, text, "Title",
             size.x - 100 * scale);
    ui.Icon(ICON_FA_ARROW_RIGHT,
            {center.x + size.x * .5f - 28 * scale, center.y}, 15 * scale, text);
    return;
  }
  if (item.kind == ItemKind::Disclosure) {
    ui.Panel(center, size, scale, selected ? Raised : Alpha(Raised, .5f),
             selected ? accent : Edge);
    const float left = center.x - size.x * .5f;
    const float right = left + size.x;
    ui.Icon(item.icon, {left + 28 * scale, center.y}, 15 * scale, accent);
    ui.Label(item.label, {left + 54 * scale, center.y}, 14 * scale, Paper,
             "Default", size.x * .52f, 0.f);
    ui.Label(item.valueText(), {right - 50 * scale, center.y}, 12 * scale,
             Muted, "Default", size.x * .25f, 1.f);
    ui.Icon(ICON_FA_ARROW_RIGHT,
            {right - 26 * scale, center.y}, 11 * scale, accent);
    return;
  }
  const float alpha = enabled ? 1.0f : 0.42f;
  const glm::vec4 rowFill =
      selected ? Raised : Alpha(Raised, enabled ? 0.42f : 0.22f);
  const glm::vec4 rowBorder =
      selected ? Alpha(accent, alpha) : Alpha(Edge, 0.45f * alpha);

  if (selected || item.kind == ItemKind::InfoReadout) {
    ui.Panel(center, size, scale, rowFill, rowBorder);
  } else {
    ui.renderer.DrawRoundedPanel(
        glm::round(center - size * 0.5f), glm::round(size), rowFill,
        8.f * scale, std::max(1.f, scale), rowBorder, ui.projection);
  }

  const float halfW = size.x * 0.5f;
  const float leftX = center.x - halfW + 16.f * scale;
  const float rightX = center.x + halfW - 16.f * scale;
  const bool isReadout = (item.kind == ItemKind::InfoReadout);
  const float labelW = size.x * (isReadout ? 0.36f : 0.46f);
  const glm::vec4 textCol = Alpha(Paper, alpha);

  ui.Label(item.label, {leftX, center.y}, 13.f * scale,
           isReadout ? Alpha(Muted, alpha) : textCol, "Default", labelW, 0.0f);

  if (item.kind == ItemKind::KeyBind) {
    const int action = item.keyActionIndex;
    if (selected && capturingKey) {
      ui.Label("Listening...", {rightX, center.y}, 12.5f * scale, accent,
               "Title", size.x * 0.48f, 1.0f);
      return;
    }
    const auto &p = app.profile.settings.players[controlsPlayer];
    ui.Key(SDL_GetScancodeName(SDL_Scancode(p.keys[action])),
           {center.x + 28.f * scale, center.y}, 102.f, scale * 0.92f);
    const std::string padName = app.GetInputManager()->GamepadButtonName(
        p.pad[action], controlsPlayer, false);
    ui.Label(padName, {rightX, center.y}, 12.5f * scale, Alpha(accent, alpha),
             "Default", 132.f * scale, 1.0f);
    return;
  }

  if (item.kind == ItemKind::TagEdit) {
    const std::string tag =
        editingTag ? (tagDraft.empty() ? "_" : tagDraft + "_")
                   : app.PlayerNickname();
    if (!editingTag && !item.icon.empty()) {
      ui.Icon(item.icon, {rightX - 9.f * scale, center.y}, 15.f * scale, accent);
      return;
    }
    ui.Label(tag, {rightX, center.y}, 14.f * scale,
             editingTag ? Lime : Alpha(accent, alpha), "Title",
             size.x * 0.48f, 1.0f);
    return;
  }

  if (item.kind == ItemKind::Meter && item.meterFraction) {
    const float frac = std::clamp(item.meterFraction(), 0.0f, 1.0f);
    const int segs = static_cast<int>(std::lround(frac * 10.0f));
    ui.Meter({rightX - 108.f * scale, center.y},
             glm::vec2(138.f, 11.f) * scale, segs, Alpha(accent, alpha));
    ui.Label(std::to_string(segs * 10) + "%", {rightX, center.y}, 12.f * scale,
             textCol, "Default", 54.f * scale, 1.0f);
    return;
  }

  if (item.kind == ItemKind::Toggle && item.meterFraction) {
    const bool on = item.meterFraction() > 0.5f;
    if (item.valueText) {
      ui.Label(item.valueText(), {rightX - 78.f * scale, center.y}, 12.f * scale,
               Muted, "Default", size.x * .22f, 1.f);
    }
    const glm::vec2 pillSize = glm::vec2(64.f, 24.f) * scale;
    const glm::vec2 pillCenter{rightX - pillSize.x * 0.5f, center.y};
    const glm::vec4 pillColor =
        on ? Alpha(accent, enabled ? 0.92f : 0.40f)
           : Alpha(Ink, enabled ? 0.70f : 0.35f);
    ui.renderer.DrawRoundedPanel(
        glm::round(pillCenter - pillSize * 0.5f), glm::round(pillSize),
        pillColor, pillSize.y * 0.5f, std::max(1.f, 1.3f * scale),
        Alpha(on ? accent : Edge, alpha), ui.projection);
    const float knobR = 16.f * scale;
    const float knobX =
        pillCenter.x + (on ? (pillSize.x * 0.5f - knobR * 0.75f)
                           : (-pillSize.x * 0.5f + knobR * 0.75f));
    const glm::vec4 knobCol = on ? OnAccent(pillColor) : Paper;
    ui.renderer.DrawRoundedPanel(
        glm::round(glm::vec2{knobX - knobR * 0.5f, center.y - knobR * 0.5f}),
        glm::round(glm::vec2{knobR, knobR}), Alpha(knobCol, alpha),
        knobR * 0.5f, 0.0f, knobCol, ui.projection);
    return;
  }

  if (item.valueText) {
    const std::string val =
        confirmArmed ? "Confirm? (Click / Enter)" : item.valueText();
    const glm::vec4 baseValCol =
        item.valueColor ? item.valueColor() : (selected ? accent : Muted);
    const glm::vec4 valCol =
        confirmArmed ? Cherry : Alpha(baseValCol, alpha);
    const float valueMaxW = size.x * (isReadout ? 0.56f : 0.48f);
    ui.Label(val, {rightX, center.y}, 13.f * scale, valCol,
             item.kind == ItemKind::Action || item.kind == ItemKind::ActionConfirm
                 ? "Title"
                 : "Default",
             valueMaxW, 1.0f);
  }
}

} // namespace SettingsUI
