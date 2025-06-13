#pragma once

#include "Renderer.h"
#include "TextRenderer.h"
#include <functional>
#include <string>

struct Button {
  std::string text;
  glm::vec2 position;
  glm::vec2 size;
  std::function<void()> onClick;

  Button(std::string txt, glm::vec2 pos, glm::vec2 sz,
         std::function<void()> action)
      : text(std::move(txt)), position(pos), size(sz),
        onClick(std::move(action)) {}

  void Render(Renderer *renderer, TextRenderer *textRenderer,
              const glm::mat4 &projection, bool isSelected) const {
    glm::vec4 bgColor = isSelected ? glm::vec4(0.4f, 0.4f, 0.8f, 1.0f)
                                   : glm::vec4(0.2f, 0.2f, 0.5f, 1.0f);

    renderer->DrawRoundedPanel(position, size, bgColor, 8.0f, 2.0f,
                               {0.7f, 0.7f, 0.9f, 1.0f}, projection);

    glm::vec2 textSize = textRenderer->MeasureText("Default", text, 1.0f);
    glm::vec2 textPos = position + (size - textSize) * 0.5f;
    textRenderer->RenderText("Default", projection, text, textPos.x, textPos.y,
                             1.0f, glm::vec4(1.0f));
  }
};