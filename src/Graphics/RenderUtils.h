#pragma once

#include "UI.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <array>

class Renderer;
class Tetromino;
struct Position;

namespace RenderUtils {

// Create standard orthographic projection matrix for UI rendering
glm::mat4 CreateUIProjection(const glm::vec2 &framebufferSize);

// Render a tetromino piece preview centered in a panel
void RenderPiecePreview(Renderer *renderer,
                        const Tetromino &piece,
                        const glm::vec2 &panelCenter,
                        float blockSize);

} // namespace RenderUtils
