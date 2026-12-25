#include "Seasonal/WinterPixelCanvas.h"

namespace Seasonal::PixelKit {
  namespace {

    PixelCanvas MakeAccHat(bool beanie) {
      PixelCanvas c(24, 18, {0.50f, 0.22f});
      using namespace Pal;
      if (!beanie) {
        c.FillRect(6, 2, 12, 10, kCoalMid);
        c.FillRect(7, 2, 3, 9, kCoalHi);
        c.FillRect(6, 9, 12, 3, kRedMid);
        c.FillRect(10, 9, 4, 3, kGoldHi);
        c.FillRect(2, 12, 20, 3, kCoalShd);
        c.FillRect(3, 12, 18, 1, kCoalHi);
        c.Set(15, 7, kPineHi);
        c.Set(16, 8, kGlowRed);
        c.ApplyOutline(kInkNight);
      } else {
        c.FillRect(9, 1, 6, 3, kSnowHi);
        c.FillRect(5, 4, 14, 9, kRedMid);
        c.FillRect(6, 4, 5, 8, kRedHi);
        c.FillRect(5, 8, 14, 2, kPineMid);
        c.FillRect(4, 11, 16, 4, kSnowHi);
        c.FillRect(5, 14, 14, 1, kSnowMid);
        c.ApplyOutline(kInkCrimson);
      }
      return c;
    }

    PixelCanvas MakeAccScarf(bool mint) {
      PixelCanvas c(24, 18, {0.50f, 0.72f});
      using namespace Pal;
      const PxColor hi = mint ? kMintHi : kRedHi;
      const PxColor mid = mint ? kMintMid : kRedMid;
      const PxColor shd = mint ? kMintShd : kRedShd;
      const PxColor stripe = mint ? kGoldHi : kSnowHi;
      c.FillRect(4, 2, 16, 5, mid);
      c.FillRect(5, 2, 6, 2, hi);
      c.FillRect(4, 6, 16, 1, shd);
      c.FillRect(12, 7, 5, 9, mid);
      c.FillRect(12, 10, 5, 2, stripe);
      c.FillRect(12, 14, 5, 2, shd);
      c.ApplyOutline(mint ? kInkPine : kInkCrimson);
      return c;
    }

    PixelCanvas MakeAccCarrot() {
      PixelCanvas c(20, 12, {0.20f, 0.50f});
      using namespace Pal;
      c.PaintRows(2, 3, {
        "GG..OOOOOOOOO...",
        ".GG.OOOOOOOOOOOO",
        "....HHHHHHHHHOOO",
        "....SSSSSSSSSSS.",
        "....SSSSSS......",
      }, {
        {'G', kPineHi}, {'H', kOrangeHi}, {'O', kOrangeMid},
        {'S', kOrangeShd}
      });
      c.ApplyOutline(kInkWood);
      return c;
    }

    PixelCanvas MakeAccGlasses() {
      PixelCanvas c(24, 12, {0.50f, 0.50f});
      using namespace Pal;
      c.PaintRows(3, 3, {
        "KKKKKKKKKKKKKKKKKK",
        "KHHKKKKKK..KHHKKKK",
        "KHKCCKKKKKKKHKCCKK",
        ".KCCCCKK....KCCCCK",
        "..KKKK.......KKKK.",
      },
      {{'K', kCoalMid}, {'H', kSnowHi}, {'C', kCoalShd}});
      c.ApplyOutline(kInkNight);
      return c;
    }

    PixelCanvas MakeAccStickArm() {
      PixelCanvas c(26, 14, {0.10f, 0.50f});
      using namespace Pal;
      c.PaintRows(2, 3, {
        "................BBBB..",
        "...........BB..BB.....",
        "..BBBBBBBBBBBBBB......",
        ".BBBBBBBBBBBBBBB......",
        "............BB.BBBB...",
        "................BBB...",
      },
      {{'B', kBarkMid}});
      c.Set(8, 5, kBarkHi);
      c.Set(12, 5, kBarkHi);
      c.ApplyOutline(kInkWood);
      return c;
    }

    PixelCanvas MakeAccCrown() {
      PixelCanvas c(24, 16, {0.50f, 0.25f});
      using namespace Pal;
      c.PaintRows(4, 3, {
        ".G.....GG.....G.",
        ".GG...GGGG...GG.",
        ".GGG..GWWG..GGG.",
        ".GGGGGGGGGGGGGG.",
        ".GGGRGGGGGGMGGG.",
        ".GGGGGGGGGGGGGG.",
        ".SSSSSSSSSSSSSS.",
      }, {
        {'G', kGoldMid}, {'W', kGlowWhite}, {'S', kGoldShd},
        {'R', kGlowRed}, {'M', kGlowMint}
      });
      c.ApplyOutline(kInkGold);
      return c;
    }

    PixelCanvas MakeAccButtons() {
      PixelCanvas c(12, 24, {0.50f, 0.50f});
      using namespace Pal;
      for (int by : {
             4, 12, 19
           }) {
        c.FillSteppedSphere(6.0f, static_cast<float>(by), 2.5f, kCoalHi, kCoalMid,
                            kCoalShd, kInkNight, kInkIce);
        c.Set(5, by - 1, kSnowHi);
      }
      return c;
    }

    PixelCanvas MakeEmote(int kind) {
      PixelCanvas c(14, 14, {0.50f, 0.25f});
      using namespace Pal;
      if (kind == 0) {
        c.PaintRows(2, 3, {
          ".RR....RR.",
          "RHRR..RRRR",
          "RHRRRRRRRR",
          ".RRRRRRRR.",
          "..RRRRRR..",
          "...RRRR...",
          "....RR....",
        },
        {{'R', kGlowRed}, {'H', kPinkHi}});
      } else if (kind == 1) {
        c.PaintRows(3, 3, {
          "..GGGGGG",
          "..GG..GG",
          "..GG..GG",
          "..GG..GG",
          ".GGG.GGG",
          "GGGG.GGG",
        },
        {{'G', kGlowAmber}});
      } else {
        c.PaintRows(3, 3, {
          "...YY...",
          "...YY...",
          ".YYYYYY.",
          "YYWWWWYY",
          ".YYYYYY.",
          "...YY...",
          "...YY...",
        },
        {{'Y', kGlowAmber}, {'W', kGlowWhite}});
      }
      c.ApplyOutline(kInkNight);
      return c;
    }

    PixelCanvas MakeSnowmanFace(int kind) {
      PixelCanvas c(24, 14, {0.50f, 0.50f});
      using namespace Pal;
      const std::initializer_list<LegendEntry> legend{
          {'W', kSnowHi}, {'H', kCoalHi}, {'K', kCoalMid},
          {'S', kCoalShd}, {'P', kCheek}, {'I', kInkNight},
      };
      if (kind == 0) {
        c.PaintRows(2, 3, {
          "..WHK..........WHK..",
          "..KKS..........KKS..",
          ".PP..............PP.",
          "PPP..............PPP",
          ".P..KK........KK..P.",
          "......KK....KK......",
          "........KKKK........",
        }, legend);
      } else if (kind == 1) {
        c.PaintRows(2, 3, {
          "....................",
          "..IKK..........KKI..",
          ".PPSS..........SSPP.",
          "PPP..............PPP",
          "....KK........KK....",
          "......KKKKKKKK......",
        }, legend);
      } else {
        c.PaintRows(2, 3, {
          "...K............K...",
          "..K.K..........K.K..",
          ".PP..............PP.",
          "PPP.KK........KK.PPP",
          "....KK........KK....",
          ".....KKKKKKKKKK.....",
          ".......SSSSSS.......",
        }, legend);
      }
      return c;
    }

  } // namespace

  void BuildAccessoryAndEmotePixelSprites(SpriteCanvasList &out) {
    using namespace Pal;
    out[static_cast<size_t>(WinterSprite::AccTopHat)] = MakeAccHat(false);
    out[static_cast<size_t>(WinterSprite::AccBeanie)] = MakeAccHat(true);
    out[static_cast<size_t>(WinterSprite::AccScarfRed)] = MakeAccScarf(false);
    out[static_cast<size_t>(WinterSprite::AccScarfMint)] = MakeAccScarf(true);
    out[static_cast<size_t>(WinterSprite::AccCarrot)] = MakeAccCarrot();
    out[static_cast<size_t>(WinterSprite::AccGlasses)] = MakeAccGlasses();
    out[static_cast<size_t>(WinterSprite::AccStickArm)] = MakeAccStickArm();
    out[static_cast<size_t>(WinterSprite::AccGoldCrown)] = MakeAccCrown();
    out[static_cast<size_t>(WinterSprite::AccButtons)] = MakeAccButtons();
    out[static_cast<size_t>(WinterSprite::SnowmanFaceOpen)] =
        MakeSnowmanFace(0);
    out[static_cast<size_t>(WinterSprite::SnowmanFaceBlink)] =
        MakeSnowmanFace(1);
    out[static_cast<size_t>(WinterSprite::SnowmanFaceCheer)] =
        MakeSnowmanFace(2);
    out[static_cast<size_t>(WinterSprite::EmoteHeart)] = MakeEmote(0);
    out[static_cast<size_t>(WinterSprite::EmoteNote)] = MakeEmote(1);
    out[static_cast<size_t>(WinterSprite::EmoteSpark)] = MakeEmote(2);
  }

} // namespace Seasonal::PixelKit
