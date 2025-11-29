#include "InputUtils.h"
#include "Application.h"
#include "Keys.h"

namespace InputUtils {

glm::vec2 ConvertMouseToFramebufferCoords(const glm::vec2 &mousePos,
                                          const glm::vec2 &windowSize,
                                          const glm::vec2 &framebufferSize) {
  glm::vec2 converted = mousePos;
  
  if (windowSize.x > 0.0f) {
    converted.x *= (framebufferSize.x / windowSize.x);
  }
  if (windowSize.y > 0.0f) {
    converted.y *= (framebufferSize.y / windowSize.y);
  }
  
  // Invert Y for UI space
  converted.y = framebufferSize.y - converted.y;
  
  return converted;
}

bool HandleMenuNavigation(Application *app,
                          std::vector<Button> &buttons,
                          int &selectedButton) {
  if (buttons.empty()) {
    return false;
  }

  // Handle keyboard navigation - DOWN/S
  if (app->IsKeyJustPressed(Keys::DOWN) || app->IsKeyJustPressed(Keys::S)) {
    selectedButton = (selectedButton + 1) % buttons.size();
    app->GetAudioManager()->Play(SFX_ID::MenuSelect);
  }
  
  // Handle keyboard navigation - UP/W
  if (app->IsKeyJustPressed(Keys::UP) || app->IsKeyJustPressed(Keys::W)) {
    selectedButton = (selectedButton - 1 + buttons.size()) % buttons.size();
    app->GetAudioManager()->Play(SFX_ID::MenuSelect);
  }

  // Handle keyboard activation - ENTER/SPACE
  if (app->IsKeyJustPressed(Keys::ENTER) || app->IsKeyJustPressed(Keys::SPACE)) {
    if (selectedButton >= 0 && static_cast<size_t>(selectedButton) < buttons.size()) {
      buttons[selectedButton].onClick();
      return true;
    }
  }

  // Handle mouse navigation
  glm::vec2 mousePos = app->GetMousePosition();
  glm::vec2 windowSize = app->GetWindowDimensions();
  glm::vec2 fbSize = app->GetFramebufferDimensions();
  
  glm::vec2 convertedMousePos = ConvertMouseToFramebufferCoords(mousePos, windowSize, fbSize);

  for (size_t i = 0; i < buttons.size(); ++i) {
    const auto &button = buttons[i];
    if (IsButtonHovered(convertedMousePos, button)) {
      selectedButton = static_cast<int>(i);
      
      if (app->IsMouseButtonJustPressed(MouseButtons::LEFT)) {
        button.onClick();
        return true;
      }
    }
  }

  return false;
}

bool IsButtonHovered(const glm::vec2 &mousePos, const Button &button) {
  return mousePos.x >= button.position.x &&
         mousePos.x <= button.position.x + button.size.x &&
         mousePos.y >= button.position.y &&
         mousePos.y <= button.position.y + button.size.y;
}

} // namespace InputUtils
