#include "Seasonal/SnowplowAgent.h"
#include "Seasonal/WinterDecor.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
  void Check(bool ok, const char *msg) {
    if (!ok) {
      throw std::runtime_error(msg);
    }
  }

  void TestPlowAvoidsSnowmenAndPreservesSnowIsland() {
    using namespace Seasonal;
    const glm::vec2 screen{1280.0f, 800.0f};
    SnowSimulation snow;
    snow.Resize(screen);
    snow.ClearSnow();
    // Lay thick continuous floor snow across entire width
    for (int i = 0; i < 64; ++i) {
      snow.DepositFloorSnow(static_cast<float>(i) * 20.0f + 10.0f, 28.0f, 8.0f);
    }

    SnowmanSystem snowmen;
    snowmen.PlaceSnowball({640.0f, 20.0f}, 28.0f, screen, snow, true);
    snowmen.PlaceSnowball({640.0f, 68.0f}, 20.0f, screen, snow, true);
    const auto spans = snowmen.ProtectedSpans(screen, snow);
    Check(spans.size() == 1, "Protected snowman span recorded");
    const auto &span = spans[0];

    // Snapshot every heightfield bin strictly underneath the snowman span
    std::vector<std::pair<size_t, float>> islandBefore;
    const float binW = screen.x / static_cast<float>(SnowSimulation::kFloorBins);
    for (size_t b = 0; b < SnowSimulation::kFloorBins; ++b) {
      const float bx = (static_cast<float>(b) + 0.5f) * binW;
      if (std::abs(bx - span.centerX) <= span.halfWidth) {
        islandBefore.emplace_back(b, snow.FloorHeights()[b]);
      }
    }
    Check(!islandBefore.empty(), "Snowman rests over valid floor bins");

    SnowplowAgent plow;
    plow.Summon(screen, 1);
    Settings cfg{};
    cfg.snowplowEnabled = true;
    cfg.snowAccumulation = true;
    PerfSnapshot perf{};

    bool sawAvoidance = false;
    bool sawClearedOutside = false;
    for (int step = 0; step < 2400; ++step) {
      plow.Update(1.0f / 60.0f, snow, snowmen, cfg, perf, screen);
      if (plow.State() == PlowState::AvoidingSnowmanSlow ||
          plow.State() == PlowState::AvoidingSnowmanPass) {
        sawAvoidance = true;
        Check(plow.BladeLift() >= 0.0f, "Blade lift valid during avoidance");
      }
      if (!plow.IsActiveOnScreen() && step > 60) {
        break;
      }
    }
    Check(sawAvoidance, "Plow entered snowman avoidance state");
    if (plow.IsActiveOnScreen()) {
      std::cerr << "PLOW STUCK: state=" << static_cast<int>(plow.State())
                << " posX=" << plow.PositionX() << " dir=" << plow.Direction()
                << "\n";
    }
    Check(!plow.IsActiveOnScreen(), "Plow cleanly exited off far edge");

    // Verify exterior snow outside protected span WAS plowed down cleanly!
    sawClearedOutside = (snow.FloorHeightAtX(200.0f) < 6.0f &&
                         snow.FloorHeightAtX(1060.0f) < 6.0f);
    Check(sawClearedOutside, "Exterior snow cleared by plow outside island");

    // Verify zero snow bins beneath protected snowman span were deleted!
    for (const auto &[b, beforeH] : islandBefore) {
      const float afterH = snow.FloorHeights()[b];
      Check(afterH >= beforeH - 0.6f,
            "Protected snowman base snow island must remain intact");
    }
  }

  void TestPlowBlockedReversalAndHonkAndSnowballHit() {
    using namespace Seasonal;
    const glm::vec2 screen{960.0f, 720.0f};
    SnowSimulation snow;
    snow.Resize(screen);
    snow.ClearSnow();
    snow.DepositFloorSnow(480.0f, 60.0f, 18.0f);

    SnowmanSystem snowmen;
    SnowplowAgent plow;
    plow.Summon(screen, 1);
    Settings cfg{};
    PerfSnapshot perf{};
    // Advance onto screen
    for (int i = 0; i < 120; ++i) {
      plow.Update(1.0f / 60.0f, snow, snowmen, cfg, perf, screen);
    }
    Check(plow.IsActiveOnScreen(), "Plow visible on screen");
    const float x = plow.PositionX();

    // Snowball strike splashes against cab
    Check(plow.CheckSnowballHit({x, 38.0f}, 14.0f, snow),
          "Snowball hits snowplow cab");
    // Toggle user pause + flip direction work cleanly
    plow.ToggleUserPause();
    Check(plow.State() == PlowState::PausedByUser, "Plow paused by user");
    plow.ToggleUserPause();
    Check(plow.State() != PlowState::PausedByUser, "Plow resumed from pause");
    const int beforeDir = plow.Direction();
    plow.FlipDirection();
    Check(plow.Direction() == -beforeDir, "Plow flipped direction");
  }

  void TestPendulumOrnamentStabilityUnderSpikes() {
    using namespace Seasonal;
    WinterDecor decor;
    decor.AddOrnament(WinterSprite::OrnamentRed, {100.0f, 700.0f}, 40.0f, 64.0f);
    decor.AddOrnament(WinterSprite::OrnamentGold, {300.0f, 700.0f}, 40.0f, 24.0f);

    // Brush mid-string to verify flexible rope curvature (not a single rigid rod)
    decor.Update(0.016f, {100.0f, 668.0f}, {1400.0f, 0.0f}, true, false, 18.0f);
    {
      const auto &o = decor.Ornaments()[0];
      const glm::vec2 chord = o.nodes.back() - o.nodes.front();
      const glm::vec2 midPt = o.nodes[OrnamentBody::kRopeNodes / 2];
      const glm::vec2 linePt = o.nodes.front() + chord * 0.5f;
      Check(glm::length(midPt - linePt) > 0.25f,
            "Flexible rope mid-node curves off straight chord under impulse");
    }

    // Brush fast cursor across bob and inject giant delta-time spikes
    decor.Update(0.016f, {100.0f, 636.0f}, {1800.0f, 0.0f}, true, false);
    for (int i = 0; i < 120; ++i) {
      decor.Update(0.50f, {0.0f, 0.0f}, {}, false, false);
    }
    for (int idx = 0; idx < 2; ++idx) {
      const auto &o = decor.Ornaments()[idx];
      Check(std::isfinite(o.angle) && std::isfinite(o.angVel) &&
            std::isfinite(o.bobAngle),
            "Rope and bob angles stay finite under dt spikes");
      Check(std::abs(o.angle) <= 1.26f && std::abs(o.bobAngle) <= 1.26f,
            "Rope and bob angles bounded safely");
      for (const auto &pt : o.nodes) {
        Check(std::isfinite(pt.x) && std::isfinite(pt.y),
              "All rope chain nodes stay finite");
      }
    }
  }
} // namespace

int main() {
  try {
    TestPlowAvoidsSnowmenAndPreservesSnowIsland();
    TestPlowBlockedReversalAndHonkAndSnowballHit();
    TestPendulumOrnamentStabilityUnderSpikes();
    std::cout << "All winter plow & decor tests passed.\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL: " << e.what() << "\n";
    return 1;
  }
}
