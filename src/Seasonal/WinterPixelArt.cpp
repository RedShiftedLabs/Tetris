#include "Seasonal/WinterPixelArt.h"
#include "Seasonal/WinterPixelCanvas.h"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace Seasonal {
namespace {
constexpr int kAtlasWidth = 1024;
constexpr int kAtlasHeight = 512;
constexpr int kPadPx = 2;

struct AtlasStore {
  WinterPixelAtlasData data;
  std::array<WinterSpriteRect, static_cast<size_t>(WinterSprite::Count)> rects{};
  bool built = false;
};

AtlasStore &GetAtlasStore() {
  static AtlasStore store;
  if (store.built) {
    return store;
  }

  PixelKit::SpriteCanvasList canvases;
  PixelKit::BuildPropAndPlowPixelSprites(canvases);
  PixelKit::BuildAccessoryAndEmotePixelSprites(canvases);

  store.data.width = kAtlasWidth;
  store.data.height = kAtlasHeight;
  const size_t totalBytes =
      static_cast<size_t>(kAtlasWidth) * static_cast<size_t>(kAtlasHeight) * 4u;
  store.data.albedoRgba.assign(totalBytes, 0);
  store.data.attrRgba.assign(totalBytes, 0);

  // Clean shelf packer with kPadPx gutter around every sprite cell (zero bleeding)
  int cursorX = kPadPx;
  int cursorY = kPadPx;
  int shelfH = 0;

  for (size_t i = 0; i < canvases.size(); ++i) {
    const auto &cv = canvases[i];
    const int cw = std::max(1, cv.w);
    const int ch = std::max(1, cv.h);
    if (cursorX + cw + kPadPx > kAtlasWidth) {
      cursorX = kPadPx;
      cursorY += shelfH + kPadPx * 2;
      shelfH = 0;
    }
    const int dstX = cursorX;
    const int dstY = std::min(cursorY, std::max(0, kAtlasHeight - ch - kPadPx));
    shelfH = std::max(shelfH, ch);
    cursorX += cw + kPadPx * 2;

    for (int y = 0; y < ch && (dstY + y) < kAtlasHeight; ++y) {
      for (int x = 0; x < cw && (dstX + x) < kAtlasWidth; ++x) {
        const auto c = cv.Get(x, y);
        const size_t off =
            (static_cast<size_t>(dstY + y) * kAtlasWidth + (dstX + x)) * 4u;
        store.data.albedoRgba[off + 0] = c.r;
        store.data.albedoRgba[off + 1] = c.g;
        store.data.albedoRgba[off + 2] = c.b;
        store.data.albedoRgba[off + 3] = c.a;

        store.data.attrRgba[off + 0] = c.emissive;
        store.data.attrRgba[off + 1] = c.tone;
        store.data.attrRgba[off + 2] = c.shade;
        store.data.attrRgba[off + 3] = c.a;
      }
    }

    auto &r = store.rects[i];
    r.uvMin = {static_cast<float>(dstX) / static_cast<float>(kAtlasWidth),
               static_cast<float>(dstY) / static_cast<float>(kAtlasHeight)};
    r.uvMax = {
        static_cast<float>(dstX + cw) / static_cast<float>(kAtlasWidth),
        static_cast<float>(dstY + ch) / static_cast<float>(kAtlasHeight)};
    r.pixelSize = {static_cast<float>(cw), static_cast<float>(ch)};
    r.pivot = cv.pivot;
  }

  store.built = true;
  return store;
}
} // namespace

const WinterSpriteRect &GetWinterSpriteRect(WinterSprite sprite) {
  const auto &rects = WinterSpriteRects();
  const auto idx = static_cast<size_t>(sprite);
  return rects[std::min(idx, rects.size() - 1)];
}

const std::array<WinterSpriteRect, static_cast<size_t>(WinterSprite::Count)> &
WinterSpriteRects() {
  return GetAtlasStore().rects;
}

const WinterPixelAtlasData &BuildWinterPixelAtlas() {
  return GetAtlasStore().data;
}

int IntegerPixelScale(glm::vec2 fbSize) {
  return std::clamp(static_cast<int>(std::lround(fbSize.y / 380.0f)), 2, 6);
}

glm::vec2 SnapToPixelGrid(glm::vec2 pos) {
  return glm::round(pos);
}

void DrawPixelSprite(Renderer &renderer, WinterSprite sprite, glm::vec2 pos,
                     float pixelScale, float angleRad, bool flipX,
                     const glm::vec4 &tint, float emissiveBoost, bool shadow,
                     glm::vec2 squashStretch) {
  if (!renderer.HasWinterAtlas()) {
    return;
  }
  const auto &spec = GetWinterSpriteRect(sprite);
  const glm::vec2 worldSize = spec.pixelSize * pixelScale * squashStretch;
  glm::vec2 drawPos = pos;
  if (std::abs(angleRad) < 1e-4f) {
    // Align bottom-left texel edge to integer hardware pixels to prevent shimmer.
    const glm::vec2 bl = pos + glm::vec2(
        (flipX ? (spec.pivot.x - 1.0f) : -spec.pivot.x) * worldSize.x,
        -spec.pivot.y * worldSize.y);
    const glm::vec2 snappedBl = glm::round(bl);
    drawPos += (snappedBl - bl);
  }
  const glm::vec2 localOffset = (glm::vec2(0.5f) - spec.pivot) * worldSize;
  glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(drawPos, 0.0f));
  if (std::abs(angleRad) >= 1e-4f) {
    m = glm::rotate(m, angleRad, glm::vec3(0.0f, 0.0f, 1.0f));
  }
  if (flipX) {
    m = glm::scale(m, glm::vec3(-1.0f, 1.0f, 1.0f));
  }
  m = glm::translate(m, glm::vec3(localOffset, 0.0f));
  m = glm::scale(m, glm::vec3(worldSize, 1.0f));
  const float mode = shadow ? -1.0f : std::max(0.0f, emissiveBoost);
  renderer.DrawAtlasSprite(m, spec.uvMin, spec.uvMax, tint, mode);
}

void DrawPixelSpriteSized(Renderer &renderer, WinterSprite sprite, glm::vec2 pos,
                          glm::vec2 worldSize, float angleRad, bool flipX,
                          const glm::vec4 &tint, float emissiveBoost,
                          bool shadow) {
  const auto &spec = GetWinterSpriteRect(sprite);
  const glm::vec2 scaleRatio{
      worldSize.x / std::max(1.0f, spec.pixelSize.x),
      worldSize.y / std::max(1.0f, spec.pixelSize.y)};
  DrawPixelSprite(renderer, sprite, pos, 1.0f, angleRad, flipX, tint,
                  emissiveBoost, shadow, scaleRatio);
}

} // namespace Seasonal
