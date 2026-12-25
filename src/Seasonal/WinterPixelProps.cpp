#include "Seasonal/WinterPixelCanvas.h"
#include <algorithm>
#include <cmath>

namespace Seasonal::PixelKit {
namespace {

PixelCanvas MakePlowChassis() {
  PixelCanvas c(54, 26, {0.50f, 0.16f});
  using namespace Pal;
  // Compact smokestack exhaust + soot mouth
  c.FillRect(16, 4, 2, 8, kSteelMid);
  c.Set(16, 3, kSteelShd);
  c.Set(17, 3, kSteelHi);
  c.Set(16, 4, kCoalShd);

  // Cab roof + centered amber beacon lightbar + cab window & door seam
  c.FillRect(19, 5, 17, 11, kRedMid);
  c.FillRect(20, 5, 15, 2, kRedHi);
  c.FillRect(19, 14, 17, 2, kRedShd);
  c.FillRect(27, 6, 1, 9, kRedShd); // door shutline
  c.FillRect(24, 3, 7, 2, kGoldMid);
  c.FillRect(26, 3, 3, 2, kGlowAmber);
  c.Set(25, 3, kGoldHi);
  c.Set(29, 3, kGoldHi);

  // Front windshield & cab side glass with diagonal highlight & chrome handle
  c.FillRect(28, 7, 7, 6, kGlassMid);
  c.FillRect(29, 7, 2, 5, kGlassHi);
  c.FillRect(31, 8, 1, 3, kSnowHi);
  c.FillRect(32, 10, 3, 3, kGlassShd);
  c.FillRect(21, 7, 5, 5, kGlassShd);
  c.FillRect(22, 7, 2, 3, kGlassHi);
  c.FillRect(25, 13, 2, 1, kSteelHi); // chrome latch
  c.FillRect(35, 8, 2, 3, kCoalMid);  // mirror

  // Forward engine hood + slatted chrome radiator grille + warm halogen lamp
  c.FillRect(36, 10, 13, 8, kRedMid);
  c.FillRect(36, 10, 12, 2, kRedHi);
  c.FillRect(36, 16, 13, 2, kRedShd);
  c.FillRect(46, 12, 3, 5, kSteelShd);
  c.FillRect(47, 12, 2, 1, kSteelHi);
  c.FillRect(47, 14, 2, 1, kSteelHi);
  c.FillRect(47, 16, 2, 1, kSteelHi);
  c.FillRect(48, 10, 2, 2, kGlowAmber);
  c.Set(49, 10, kGlowWhite);

  // Rear salt/grit spreader hopper with steel ribs & drifted cab/hopper snow
  c.FillRect(4, 10, 14, 8, kGoldMid);
  c.FillRect(4, 10, 14, 2, kGoldHi);
  c.FillRect(4, 16, 14, 2, kGoldShd);
  for (int x = 6; x <= 15; x += 3) {
    c.FillRect(x, 12, 1, 4, kGoldShd);
  }
  c.FillRect(5, 9, 11, 1, kSnowMid);
  c.FillRect(7, 8, 8, 1, kSnowHi);
  c.FillRect(3, 15, 2, 4, kSteelShd); // salt spreader chute
  c.Set(4, 12, kGlowRed);             // tail brake light

  // Solid chassis + amber hazard front bumper + recessed wheel wells
  c.FillRect(3, 18, 47, 3, kNavyMid);
  c.FillRect(5, 19, 43, 1, kNavyHi);
  c.FillRect(49, 16, 3, 4, kSteelHi);
  c.Set(51, 17, kOrangeMid);
  c.Set(50, 18, kGoldHi);
  c.Set(50, 19, kSteelShd);
  c.FillRect(10, 17, 7, 4, kInkNight);
  c.FillRect(37, 17, 7, 4, kInkNight);
  c.ApplyOutline(kInkNight);
  return c;
}

PixelCanvas MakePlowWheel() {
  PixelCanvas c(16, 16, {0.50f, 0.50f});
  using namespace Pal;
  c.PaintRows(2, 2, {
    "...KKKKKKKK..",
    "..KKHHHHHHKK.",
    ".KKHHHSSHHHKK",
    "KKHHSSSSSSHHKK",
    "KKHSSGGGGGSSKK",
    "KKHSGGGGGGGSKK",
    "KKHSGGWYYGGSKK",
    "KKHSGGYWWGGSKK",
    "KKHSGGGGGGGSKK",
    "KKHSSGGGGGSSKK",
    "KKHHSSSSSSHHKK",
    ".KKHHHSSHHHKK",
    "..KKHHHHHHKK.",
    "...KKKKKKKK..",
  }, {
    {'K', kCoalShd}, {'H', kCoalHi}, {'S', kSteelShd},
    {'G', kSteelMid}, {'W', kSteelHi}, {'Y', kGoldHi},
  });
  // Alternating deep snow-chain lug notches around outer tread
  for (int k = 0; k < 8; ++k) {
    const float a = static_cast<float>(k) * 0.785398f;
    const int lx = static_cast<int>(std::lround(8.5f + std::cos(a) * 6.2f - 0.5f));
    const int ly = static_cast<int>(std::lround(8.5f + std::sin(a) * 6.2f - 0.5f));
    c.Set(lx, ly, (k % 2 == 0) ? kInkNight : kSteelMid);
  }
  c.ApplyOutline(kInkNight);
  return c;
}

PixelCanvas MakePlowBlade() {
  PixelCanvas c(20, 22, {0.22f, 0.48f});
  using namespace Pal;
  // Hydraulic lift arm connecting flush into front bumper mount
  c.FillRect(1, 9, 6, 3, kSteelMid);
  c.FillRect(1, 9, 6, 1, kSteelHi);
  c.FillRect(3, 12, 3, 2, kSteelShd);
  c.FillRect(4, 7, 2, 2, kOrangeMid);
  // Crisp curved riveted moldboard with yellow/orange hazard chevron & snow lip
  c.PaintRows(6, 2, {
    "..WWWWWWW.",
    ".GGHHHHGG.",
    "GGOMMMOGG.",
    "GOMMKKMOG.",
    "GGKKKKKGG.",
    "GGSSSSSGG.",
    "GSSSSKSSG.",
    ".GSSSSSSG.",
    ".GOMSSSSG.",
    "..GOMSSSG.",
    "..GGSSSSG.",
    "...WSSSS..",
    "...WWHHH..",
  }, {
    {'W', kSnowHi}, {'H', kSteelHi}, {'G', kGoldHi}, {'O', kGoldMid},
    {'M', kOrangeMid}, {'S', kSteelMid}, {'K', kCoalMid},
  });
  c.ApplyOutline(kInkNight);
  return c;
}

PixelCanvas MakePlowSnowWave() {
  PixelCanvas c(18, 14, {0.50f, 0.10f});
  using namespace Pal;
  // Curling wave crest tumbling backward (-x) above blade lip, sloping forward (+x)
  c.PaintRows(2, 2, {
    "...WWWWWW.....",
    "..WHHHHHHHW...",
    ".WHHMMMWHHHW..",
    "....SSMMWWMMW.",
    "...SSMMMMMMMS.",
    "..SSMMSSSSMMMS",
    ".SSDDDDSSSSMMS",
    ".DDDDDDDDDDSSS",
    "DDDDDDDDDDDDSS",
  }, {
    {'W', kSnowHi}, {'H', kGlowWhite}, {'M', kSnowMid},
    {'S', kSnowShd}, {'D', kSnowDeep},
  });
  c.ApplyOutline(kInkIce);
  return c;
}

PixelCanvas MakePlowSmokePuff() {
  PixelCanvas c(12, 12, {0.50f, 0.50f});
  using namespace Pal;
  c.PaintRows(2, 2, {
    "..WWWW..",
    ".WWMMWW.",
    "WWMMMMMW",
    "WMMMMSSW",
    "MMSSSSSS",
    ".SSSSSS.",
    "..DDDD..",
  }, {
    {'W', kSnowHi}, {'M', kSnowMid}, {'S', kSnowShd}, {'D', kCoalHi},
  });
  c.ApplyOutline(kInkIce);
  return c;
}

PixelCanvas MakePineTree(int variant) {
  const int w = (variant == 0) ? 40 : 34;
  const int h = (variant == 0) ? 52 : 44;
  PixelCanvas c(w, h, {0.50f, 0.05f});
  using namespace Pal;
  const int cx = w / 2;
  // Textured bark trunk with subtle root base
  const int trunkH = std::max(7, h / 6);
  for (int y = h - trunkH - 1; y < h - 1; ++y) {
    const int flare = (y >= h - 3) ? 1 : 0;
    for (int x = cx - 2 - flare; x <= cx + 2 + flare; ++x) {
      PxColor col = (x < cx) ? kBarkHi : ((x == cx) ? kBarkMid : kBarkShd);
      if ((x + y) % 4 == 0 && x == cx) {
        col = kBarkShd;
      }
      c.Set(x, y, col);
    }
  }

  // Scalloped bough tiers with frost caps, bayer dithered shadow & gold garland
  const int tiers = (variant == 0) ? 4 : 3;
  const int greenH = h - trunkH - 2;
  for (int t = 0; t < tiers; ++t) {
    const float tf =
        static_cast<float>(t) / static_cast<float>(std::max(1, tiers - 1));
    const int topY = 2 + t * ((greenH - 6) / tiers);
    const int tierH = (greenH / tiers) + 5;
    const int halfSpan =
        5 + static_cast<int>(tf * (static_cast<float>(w) * 0.43f - 5.0f));
    for (int dy = 0; dy < tierH; ++dy) {
      const float yf =
          static_cast<float>(dy) / static_cast<float>(std::max(1, tierH - 1));
      const int notch = (dy == tierH - 1) ? -1 : 0;
      const int rowW = std::max(
          1, static_cast<int>(1.5f + yf * static_cast<float>(halfSpan)) + notch);
      const int py = topY + dy;
      if (py >= h - trunkH) {
        break;
      }
      for (int dx = -rowW; dx <= rowW; ++dx) {
        const int px = cx + dx;
        // Scalloped snowy rim along outer branch tips & snow tufts on shelves
        const bool outerFringe = (std::abs(dx) >= rowW - 1 && dy >= tierH - 3);
        const bool shelfFrost = (dy >= tierH - 2 && ((px + t * 2) % 3 != 0));
        const bool goldGarland =
            (t > 0 && dy == tierH / 2 +
                                static_cast<int>(
                                    1.2f * std::sin(static_cast<float>(dx) *
                                                    0.65f)));
        PxColor col = kPineMid;
        if (outerFringe || shelfFrost) {
          col = (dx <= 1) ? kSnowHi : kSnowMid;
        } else if (goldGarland && std::abs(dx) < rowW - 1) {
          col = (dx < 0) ? kGoldHi : kGoldMid;
        } else {
          const bool dither = ((px ^ py) & 1) != 0;
          if (dx < -rowW / 4 || (dx == 0 && dither && dy < tierH / 2)) {
            col = kPineHi;
          } else if (dx > rowW / 2 || dy >= tierH - 2) {
            col = kPineShd;
          }
        }
        c.Set(px, py, col);
      }
    }
  }

  // Hand-placed glowing fairy-light bulbs & crimson ribbon ornaments
  const PxColor bulbs[] = {kGlowAmber, kGlowRed, kGlowMint, kGlowCyan};
  for (int t = 0; t < tiers; ++t) {
    const int py = 6 + t * ((greenH - 6) / tiers) + 4;
    const int spread = 3 + t * 3;
    c.Set(cx - spread + (t % 2), py, bulbs[(t + variant) % 4]);
    c.Set(cx + spread - ((t + 1) % 2), py + 1, bulbs[(t + 2 + variant) % 4]);
    if (t > 0) {
      c.Set(cx + ((t % 2) ? 1 : -1), py + 2, bulbs[(t + 1) % 4]);
      c.Set(cx - spread / 2, py + 3, (t % 2) ? kRedMid : kGoldHi);
    }
  }
  c.ApplyOutline(kInkPine);
  return c;
}

PixelCanvas MakeStar() {
  PixelCanvas c(16, 16, {0.50f, 0.50f});
  using namespace Pal;
  c.PaintRows(2, 2, {
    ".....GG.....",
    ".....GY.....",
    "....GGYG....",
    "GGGGWWYYGGGG",
    ".GGGWWYYGGG.",
    "..GGWWYYGG..",
    "...GGYYGG...",
    "..GGY..YGG..",
    ".GGY....YGG.",
    ".GY......YG.",
    ".S........S.",
  }, {
    {'G', kGoldMid}, {'Y', kGlowAmber}, {'W', kGlowWhite}, {'S', kGoldShd},
  });
  c.ApplyOutline(kInkGold);
  return c;
}

PixelCanvas MakeOrnament(PxColor hi, PxColor mid, PxColor shd, PxColor deep,
                         PxColor outline, int variant) {
  PixelCanvas c(18, 20, {0.50f, 0.90f});
  using namespace Pal;
  c.FillSteppedSphere(9.0f, 11.8f, 6.4f, hi, mid, shd, deep, outline);
  if (variant == 0) {
    // Festive gold zigzag filigree across bauble equator
    for (int x = 4; x <= 13; ++x) {
      const int by = 12 + ((x & 1) ? 0 : 1);
      c.Set(x, by, (x < 9) ? kGoldHi : kGoldMid);
    }
  } else if (variant == 1) {
    // Warm diamond faceted foil band with glowing ruby center gem
    for (int x = 4; x <= 13; ++x) {
      c.Set(x, 12, (x % 2 == 0) ? kRedHi : kGoldHi);
    }
    c.Set(9, 11, kGlowWhite);
    c.Set(9, 12, kGlowRed);
    c.Set(9, 13, kRedMid);
  } else {
    // Frost-crystal 6-point winter emblem inlaid in white-silver foil
    c.FillRect(8, 10, 2, 5, kSnowHi);
    c.FillRect(6, 12, 6, 1, kSnowHi);
    c.Set(7, 11, kSnowMid);
    c.Set(10, 11, kSnowMid);
    c.Set(7, 13, kSnowMid);
    c.Set(10, 13, kSnowMid);
  }
  // Brass crown cap & hanging eyelet
  c.FillRect(7, 2, 4, 3, kGoldMid);
  c.Set(8, 2, kGoldHi);
  c.Set(8, 1, kGlowAmber);
  c.Set(9, 1, kGoldHi);
  c.Set(6, 9, kGlowWhite);
  c.Set(7, 8, kSnowHi);
  c.ApplyOutline(outline);
  return c;
}

PixelCanvas MakeCandyCane() {
  PixelCanvas c(18, 26, {0.50f, 0.08f});
  using namespace Pal;
  c.PaintRows(2, 2, {
    "...HHRRRR...",
    "..WHHWWWWRS.",
    ".WHH....RRRS",
    ".WW......RRS",
    ".RM......WWS",
    ".RS......RWS",
    ".........RRS",
    ".........WWS",
    ".........RRS",
    ".........WWS",
    ".........RRS",
    ".........WWS",
    ".........RRS",
    ".........WWS",
    ".........RRS",
    ".........WWS",
    ".........RRS",
    ".........WWS",
    ".........RRS",
    ".........WWS",
    ".........RS.",
  }, {
    {'R', kRedMid}, {'H', kRedHi}, {'W', kSnowHi}, {'M', kSnowMid}, {'S', kRedShd},
  });
  c.ApplyOutline(kInkCrimson);
  return c;
}

PixelCanvas MakeGift(PxColor boxHi, PxColor boxMid, PxColor boxShd,
                     PxColor ribHi, PxColor ribMid, PxColor outline) {
  PixelCanvas c(20, 20, {0.50f, 0.06f});
  using namespace Pal;
  // Silk bow atop box
  c.FillRect(4, 1, 5, 4, ribHi);
  c.Set(5, 2, boxHi);
  c.FillRect(11, 1, 5, 4, ribMid);
  c.Set(14, 2, ribHi);
  c.FillRect(8, 3, 4, 2, ribHi);
  c.Set(9, 3, kGlowWhite);

  // Overhanging bevelled lid + subtle ribbon tail + body with shaded depth
  c.FillRect(1, 5, 18, 3, boxHi);
  c.FillRect(13, 5, 6, 3, boxMid);
  c.FillRect(2, 8, 16, 1, boxShd); // cast lid shadow
  c.FillRect(2, 9, 16, 9, boxMid);
  c.FillRect(2, 9, 5, 9, boxHi);
  c.FillRect(13, 9, 5, 9, boxShd);

  // Vertical silk ribbon + gift tag accent
  c.FillRect(8, 5, 4, 13, ribMid);
  c.FillRect(9, 5, 2, 13, ribHi);
  c.Set(4, 11, boxHi);
  c.Set(5, 14, boxHi);
  c.Set(14, 12, ribHi);
  c.Set(15, 13, ribHi);
  c.ApplyOutline(outline);
  return c;
}

PixelCanvas MakeGiftLid() {
  PixelCanvas c(20, 12, {0.50f, 0.25f});
  using namespace Pal;
  c.FillRect(1, 5, 18, 5, kGoldHi);
  c.FillRect(13, 5, 6, 5, kGoldMid);
  c.FillRect(8, 5, 4, 5, kRedMid);
  c.FillRect(9, 5, 2, 5, kRedHi);
  c.FillRect(4, 1, 5, 4, kRedHi);
  c.FillRect(11, 1, 5, 4, kRedMid);
  c.FillRect(8, 3, 4, 2, kGoldHi);
  c.ApplyOutline(kInkCrimson);
  return c;
}

PixelCanvas MakeWreath() {
  PixelCanvas c(26, 26, {0.50f, 0.50f});
  using namespace Pal;
  c.PaintRows(2, 3, {
    ".......WHHPPHHW.......",
    ".....WHHPPPMPPPPW.....",
    "....HHPPggPPPPggPP....",
    "...HHPLHPPPPPPPPPPP...",
    "..WHHPPPPSS..SSPPPPW..",
    "..HHPPAP........PPAPS.",
    ".HHPPPPS........SPPPHS",
    ".HPPPP............PPPS",
    ".HPPPS............SPPS",
    ".HPPAP............APSS",
    ".PPPP..............PPS",
    ".PPAPS............PPPS",
    "..PPPS............SPSS",
    "..PPPPPSS......SSPPPS.",
    "...HPPPPPS....SSPPPSS.",
    "....PPPPPRRRRRPPPPP...",
    ".....PPPRRHRRHRRPP....",
    "......PPRRRGGRRRP.....",
    "........RRR..RRR......",
    "........ddS..Sdd......",
  }, {
    {'H', kPineHi}, {'P', kPineMid}, {'S', kPineShd},
    {'W', kSnowHi}, {'g', kGoldHi},
    {'R', kRedMid}, {'d', kRedShd}, {'G', kGoldHi},
    {'A', kGlowAmber}, {'L', kGlowRed}, {'M', kGlowMint},
  });
  c.ApplyOutline(kInkPine);
  return c;
}

PixelCanvas MakeMistletoe() {
  PixelCanvas c(20, 20, {0.50f, 0.85f});
  using namespace Pal;
  c.PaintRows(2, 2, {
    ".....RRR..RRR...",
    "......RRRRRR....",
    "...GGGGGG..GGGG.",
    "..GGGHHGGGGGHHGG",
    ".GGGGGGGGGGGGGGG",
    ".GGGG..WWW..GGGG",
    "..GG..WWWWW..GG.",
    ".......WWW......",
    ".....WWW..WW....",
  }, {
    {'R', kRedMid}, {'G', kPineMid}, {'H', kPineHi}, {'W', kSnowHi},
  });
  c.Set(8, 8, kGlowWhite);
  c.Set(11, 8, kSnowMid);
  c.ApplyOutline(kInkPine);
  return c;
}

PixelCanvas MakeFairyBulb(PxColor hi, PxColor mid, PxColor shd,
                          PxColor glowCore, PxColor outline) {
  PixelCanvas c(10, 14, {0.50f, 0.90f});
  using namespace Pal;
  c.PaintRows(2, 1, {
    "..KK..",
    ".GGGG.",
    ".SSSS.",
    ".HHHH.",
    "HWWWWC",
    "HCCCCM",
    "MCCCCM",
    "MMCCDM",
    ".DDDD.",
    "..SS..",
  }, {
    {'K', kCoalMid}, {'G', kGoldHi}, {'S', kGoldMid},
    {'H', hi}, {'M', mid}, {'D', shd}, {'C', glowCore}, {'W', kGlowWhite},
  });
  c.ApplyOutline(outline);
  return c;
}

PixelCanvas MakeSnowballSprite(int sz) {
  PixelCanvas c(sz, sz, {0.50f, 0.50f});
  using namespace Pal;
  const float center = static_cast<float>(sz) * 0.5f;
  const float rad = std::max(4.0f, static_cast<float>(sz) * 0.44f);
  c.FillSteppedSphere(center, center, rad, kSnowHi, kSnowMid, kSnowShd,
                      kSnowDeep, kInkIce);
  return c;
}

} // namespace

void BuildPropAndPlowPixelSprites(SpriteCanvasList &out) {
  using namespace Pal;
  out[static_cast<size_t>(WinterSprite::PlowChassis)] = MakePlowChassis();
  out[static_cast<size_t>(WinterSprite::PlowWheel)] = MakePlowWheel();
  out[static_cast<size_t>(WinterSprite::PlowBlade)] = MakePlowBlade();
  out[static_cast<size_t>(WinterSprite::PineTreeA)] = MakePineTree(0);
  out[static_cast<size_t>(WinterSprite::PineTreeB)] = MakePineTree(1);
  out[static_cast<size_t>(WinterSprite::TreeStar)] = MakeStar();
  out[static_cast<size_t>(WinterSprite::OrnamentRed)] =
      MakeOrnament(kRedHi, kRedMid, kRedShd, kInkCrimson, kInkCrimson, 0);
  out[static_cast<size_t>(WinterSprite::OrnamentGold)] =
      MakeOrnament(kGlowAmber, kGoldHi, kGoldMid, kGoldShd, kInkGold, 1);
  out[static_cast<size_t>(WinterSprite::OrnamentIce)] =
      MakeOrnament(kGlowCyan, kBlueHi, kBlueMid, kBlueShd, kInkIce, 2);
  out[static_cast<size_t>(WinterSprite::CandyCane)] = MakeCandyCane();
  out[static_cast<size_t>(WinterSprite::GiftRed)] =
      MakeGift(kRedHi, kRedMid, kRedShd, kGoldHi, kGoldMid, kInkCrimson);
  out[static_cast<size_t>(WinterSprite::GiftBlue)] =
      MakeGift(kBlueHi, kBlueMid, kBlueShd, kSnowHi, kMintHi, kInkIce);
  out[static_cast<size_t>(WinterSprite::GiftGold)] =
      MakeGift(kGoldHi, kGoldMid, kGoldShd, kRedHi, kRedMid, kInkGold);
  out[static_cast<size_t>(WinterSprite::GiftLid)] = MakeGiftLid();
  out[static_cast<size_t>(WinterSprite::Wreath)] = MakeWreath();
  out[static_cast<size_t>(WinterSprite::Mistletoe)] = MakeMistletoe();
  out[static_cast<size_t>(WinterSprite::FairyBulbAmber)] =
      MakeFairyBulb(kGoldHi, kGoldMid, kGoldShd, kGlowAmber, kInkGold);
  out[static_cast<size_t>(WinterSprite::FairyBulbRed)] =
      MakeFairyBulb(kRedHi, kRedMid, kRedShd, kGlowRed, kInkCrimson);
  out[static_cast<size_t>(WinterSprite::FairyBulbMint)] =
      MakeFairyBulb(kMintHi, kMintMid, kMintShd, kGlowMint, kInkPine);
  out[static_cast<size_t>(WinterSprite::FairyBulbCyan)] =
      MakeFairyBulb(kBlueHi, kBlueMid, kBlueShd, kGlowCyan, kInkIce);
  out[static_cast<size_t>(WinterSprite::PlowSnowWave)] = MakePlowSnowWave();
  out[static_cast<size_t>(WinterSprite::SnowballSmall)] = MakeSnowballSprite(14);
  out[static_cast<size_t>(WinterSprite::SnowballMed)] = MakeSnowballSprite(22);
  out[static_cast<size_t>(WinterSprite::SnowballLarge)] = MakeSnowballSprite(30);
  out[static_cast<size_t>(WinterSprite::PlowSmokePuff)] = MakePlowSmokePuff();
}

} // namespace Seasonal::PixelKit
