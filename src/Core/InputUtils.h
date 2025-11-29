#pragma once

#include "UI/Button.h"
#include <SDL3/SDL.h>
#include <glm/glm.hpp>
#include <functional>
#include <vector>

class Application;

namespace InputUtils {

// Convert mouse position from window coordinates to framebuffer coordinates
glm::vec2 ConvertMouseToFramebufferCoords(const glm::vec2 &mousePos,
                                          const glm::vec2 &windowSize,
                                          const glm::vec2 &framebufferSize);

// Handle generic menu navigation with keyboard and mouse
// Returns true if a button was clicked/activated
bool HandleMenuNavigation(Application *app,
                          std::vector<Button> &buttons,
                          int &selectedButton);

// Check if mouse is hovering over a button
bool IsButtonHovered(const glm::vec2 &mousePos,
                     const Button &button);

} // namespace InputUtils
