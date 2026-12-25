#include "SettingsWidgets.h"
#include "Application.h"
#include "InputManager.h"
#include "TetrisCell.h"
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cmath>

namespace SettingsUI {

void DrawSettingRow(const Theme::Canvas &ui, const Item &item,
                    glm::vec2 center, glm::vec2 size, float scale,
                    bool selected, bool enabled, bool editingTag,
                    const std::string &tagDraft, bool capturingKey,
                    bool confirmArmed, int controlsPlayer,
                    const Application &app, glm::vec4 accent) {
  using namespace Theme;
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
                   : app.profile.settings.playerName;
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
