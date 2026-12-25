#pragma once

#include "Graphics/Renderer.h"
#include "Seasonal/WinterAtlasData.h"
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace Seasonal {

struct WinterPixelAtlasData {
  int width = 0;
  int height = 0;
  std::vector<uint8_t> albedoRgba; // Layer 0: crisp indexed sRGB pixel art
  std::vector<uint8_t> attrRgba;   // Layer 1: R=emissive, G=tone, B=shade, A=valid
};

// Generates the procedural native pixel-art atlas once in memory (no Blender/disk assets).
[[nodiscard]] const WinterPixelAtlasData &BuildWinterPixelAtlas();

// Consistent integer screen-texel scale so every pixel-art sprite shares uniform crispness.
[[nodiscard]] int IntegerPixelScale(glm::vec2 fbSize);

// Snaps a world coordinate cleanly onto framebuffer integer pixels.
[[nodiscard]] glm::vec2 SnapToPixelGrid(glm::vec2 pos);

// Draws a crisp pixel-art sprite aligned to its pivot, optionally as silhouette shadow.
void DrawPixelSprite(Renderer &renderer, WinterSprite sprite, glm::vec2 pos,
                     float pixelScale, float angleRad = 0.0f,
                     bool flipX = false,
                     const glm::vec4 &tint = glm::vec4(1.0f),
                     float emissiveBoost = 0.0f, bool shadow = false,
                     glm::vec2 squashStretch = glm::vec2(1.0f));

// Convenience overload drawing sprite to an explicit target world box (e.g. scaled attachments).
void DrawPixelSpriteSized(Renderer &renderer, WinterSprite sprite, glm::vec2 pos,
                          glm::vec2 worldSize, float angleRad = 0.0f,
                          bool flipX = false,
                          const glm::vec4 &tint = glm::vec4(1.0f),
                          float emissiveBoost = 0.0f, bool shadow = false);

} // namespace Seasonal
