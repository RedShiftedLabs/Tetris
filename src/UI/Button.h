#pragma once

#include "Renderer.h"
#include "TextRenderer.h"
#include <functional>
#include <string>

struct ButtonStyle {
  glm::vec4 normalColor{0.2f, 0.2f, 0.5f, 1.0f};
  glm::vec4 selectedColor{0.4f, 0.4f, 0.8f, 1.0f};
  glm::vec4 textColor{1.0f, 1.0f, 1.0f, 1.0f};
  glm::vec4 borderColor{0.7f, 0.7f, 0.9f, 1.0f};
  float iconSize = 1.0f;
};

struct Button {
  std::string text;
  glm::vec2 position;
  glm::vec2 size;
  std::function<void()> onClick;
  ButtonStyle style;
  bool isIcon = false;

  Button(std::string txt, glm::vec2 pos, glm::vec2 sz,
         std::function<void()> action, ButtonStyle btnStyle = {},
         bool icon = false)
      : text(std::move(txt)), position(pos), size(sz),
        onClick(std::move(action)), style(std::move(btnStyle)), isIcon(icon) {}

  bool IsHovered(const glm::vec2 &mousePos) const {
    return mousePos.x >= position.x && mousePos.x <= position.x + size.x &&
           mousePos.y >= position.y && mousePos.y <= position.y + size.y;
  }

  void Render(Renderer *renderer, TextRenderer *textRenderer,
              const glm::mat4 &projection, bool isSelected) const {
    glm::vec4 bgColor = isSelected ? style.selectedColor : style.normalColor;

    renderer->DrawRoundedPanel(position, size, bgColor, 8.0f, 2.0f,
                               style.borderColor, projection);

    if (isIcon) {
      glm::vec2 textSize =
          textRenderer->MeasureText("FontAwesome", text, style.iconSize);
      glm::vec2 textPos = position + (size - textSize) * 0.5f;
      textRenderer->RenderIcon(projection, text, textPos.x, textPos.y,
                               style.iconSize, style.textColor);
    } else {
      glm::vec2 textSize = textRenderer->MeasureText("Default", text, 1.0f);
      glm::vec2 textPos = position + (size - textSize) * 0.5f;
      textRenderer->RenderText("Default", projection, text, textPos.x,
                               textPos.y, 1.0f, style.textColor);
    }
  }
};