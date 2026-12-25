#pragma once

#include <array>
#include <cstdint>
#include <glm/glm.hpp>

enum class WinterSprite : uint16_t {
  // Original IDs preserved verbatim for winter.tsav save compatibility.
  PlowChassis = 0,
  PlowWheel = 1,
  PlowBlade = 2,
  PineTreeA = 3,
  PineTreeB = 4,
  TreeStar = 5,
  OrnamentRed = 6,
  OrnamentGold = 7,
  OrnamentIce = 8,
  CandyCane = 9,
  GiftRed = 10,
  GiftBlue = 11,
  GiftGold = 12,
  GiftLid = 13,
  Wreath = 14,
  Mistletoe = 15,
  FairyBulbAmber = 16,
  FairyBulbRed = 17,
  FairyBulbMint = 18,
  FairyBulbCyan = 19,
  PlowSnowWave = 20,
  AccTopHat = 21,
  AccBeanie = 22,
  AccScarfRed = 23,
  AccScarfMint = 24,
  AccCarrot = 25,
  AccGlasses = 26,
  AccStickArm = 27,
  AccGoldCrown = 28,
  AccButtons = 29,
  SnowmanFaceOpen = 30,
  SnowmanFaceBlink = 31,
  SnowmanFaceCheer = 32,

  // Snowball and subtle feedback particle sprites.
  SnowballSmall = 43,
  SnowballMed = 44,
  SnowballLarge = 45,
  PlowSmokePuff = 46,
  EmoteHeart = 48,
  EmoteNote = 49,
  EmoteSpark = 50,
  Count = 51,
};

struct WinterSpriteRect {
  glm::vec2 uvMin{};
  glm::vec2 uvMax{};
  glm::vec2 pixelSize{};
  glm::vec2 pivot{0.5f, 0.5f};
};

namespace Seasonal {
  [[nodiscard]] const WinterSpriteRect &GetWinterSpriteRect(WinterSprite sprite);
  [[nodiscard]] const std::array<WinterSpriteRect,
  static_cast<size_t>(WinterSprite::Count)> &
  WinterSpriteRects();
} // namespace Seasonal
