#include "Profile.h"
#include "Seasonal/WinterPixelArt.h"
#include "Seasonal/WinterWorld.h"
#include "UI/Theme.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void Check(bool ok, const char *msg) {
  if (!ok) {
    throw std::runtime_error(msg);
  }
}

float ContrastRatio(glm::vec4 a, glm::vec4 b) {
  const float l1 = Theme::RelativeLuminance(a);
  const float l2 = Theme::RelativeLuminance(b);
  const float hi = std::max(l1, l2);
  const float lo = std::min(l1, l2);
  return (hi + 0.05f) / (lo + 0.05f);
}

void TestAccessibilityAndThemeContrast() {
  for (bool frostLight : {false, true}) {
    Theme::SetTargetTheme(frostLight, true, false, true);
    Check(ContrastRatio(Theme::Paper, Theme::Surface) >= 7.0f,
          "Primary text on card surface must pass WCAG AAA >= 7:1");
    Check(ContrastRatio(Theme::Muted, Theme::Surface) >= 4.0f,
          "Secondary muted text on surface must remain well legible");
    Check(Theme::RelativeLuminance(Theme::BoardWell) < 0.08f,
          "Default BoardWell stays deep obsidian for clear piece colors");
    for (const auto &acc :
         {Theme::Lime, Theme::Pink, Theme::Blue, Theme::Cherry,
          Theme::HolidayGold, Theme::Evergreen, Theme::HollyRed}) {
      const auto fg = Theme::OnAccent(acc);
      Check(ContrastRatio(fg, acc) >= 4.5f,
            "OnAccent must meet WCAG AA >= 4.5:1 foreground contrast");
    }
  }
  Theme::SetTargetTheme(false, false, false, true);
}

void TestReducedMotionAndAspectMatrixZeroClip() {
  using namespace Seasonal;
  const auto dir =
      std::filesystem::temp_directory_path() / "tetris_seasonal_qa_test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);

  WinterWorld world;
  world.EnsureLoaded(dir, {2026, 12, 25}, SnowIntensity::Blizzard);

  const std::array<glm::vec2, 4> viewports{{
      {640.0f, 760.0f},   // Portrait narrow
      {960.0f, 800.0f},   // Default landscape
      {1280.0f, 720.0f},  // 16:9 HD widescreen
      {1920.0f, 1080.0f}, // HiDPI Full HD
  }};

  Settings cfg{};
  cfg.snowIntensity = SnowIntensity::Blizzard;
  cfg.interactiveSnow = true;
  cfg.snowAccumulation = true;
  cfg.snowplowEnabled = true;
  cfg.decorationsEnabled = true;
  cfg.reducedMotion = false;
  PerfSnapshot perf{};

  for (const auto &vp : viewports) {
    world.OnResize(vp);
    world.BeginFrameLayout();
    world.RegisterObstacle({vp * 0.5f, {300.0f, 580.0f}, true, true, true, 1});
    world.ConfigureSceneDecor(DecorSceneKind::MenuHome, vp, 210.0f);
    for (int f = 0; f < 30; ++f) {
      world.Update(1.0f / 60.0f, cfg, perf, vp * 0.35f, true);
    }
    Check(std::isfinite(world.Snow().PeakFloorHeight()),
          "Heightfield stays finite across resizes");
  }

  // Verify ReducedMotion locks pendulum angles calmly to rest & stops wind gusts
  cfg.reducedMotion = true;
  for (int f = 0; f < 20; ++f) {
    world.Update(1.0f / 60.0f, cfg, perf, {100.0f, 700.0f}, true);
  }
  for (const auto &orn : world.Decor().Ornaments()) {
    if (orn.active) {
      Check(std::abs(orn.angle) < 1e-4f && std::abs(orn.angVel) < 1e-4f,
            "ReducedMotion freezes ornament swing cleanly");
    }
  }

  // Verify integer pixel scaling across display heights for zero shimmer
  Check(Seasonal::IntegerPixelScale({1280.0f, 720.0f}) == 2 &&
            Seasonal::IntegerPixelScale({1920.0f, 1080.0f}) == 3 &&
            Seasonal::IntegerPixelScale({3024.0f, 1964.0f}) >= 4,
        "Integer pixel scale preserves crisp pixel boundaries across Retina displays");

  // Verify clean release
  world.ReleaseResources();
  std::filesystem::remove_all(dir);
}

void TestSteadyStateZeroAllocations() {
  using namespace Seasonal;
  SnowSimulation snow;
  snow.Resize({1280.0f, 800.0f});
  PerfSnapshot perf{};
  // Warm up obstacles and steady-state capacity
  for (int w = 0; w < 10; ++w) {
    snow.BeginFrameObstacles();
    snow.RegisterObstacle({{640.0f, 400.0f}, {320.0f, 600.0f}, true, true, true, 1});
    snow.Update(1.0f / 60.0f, {200.0f, 200.0f}, {0.0f, 0.0f}, true,
                SnowIntensity::Blizzard, true, true, false, perf);
  }
  const size_t obsCapBefore = snow.Obstacles().capacity();
  for (int f = 0; f < 120; ++f) {
    snow.BeginFrameObstacles();
    snow.RegisterObstacle({{640.0f, 400.0f}, {320.0f, 600.0f}, true, true, true, 1});
    snow.Update(1.0f / 60.0f, {200.0f, 200.0f}, {0.0f, 0.0f}, true,
                SnowIntensity::Blizzard, true, true, false, perf);
  }
  Check(snow.Obstacles().capacity() == obsCapBefore,
        "Obstacle buffer capacity stays stable (0 steady-state reallocs)");
}
} // namespace

int main() {
  try {
    TestAccessibilityAndThemeContrast();
    TestReducedMotionAndAspectMatrixZeroClip();
    TestSteadyStateZeroAllocations();
    std::cout << "All Seasonal QA checks passed.\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL: " << e.what() << "\n";
    return 1;
  }
}
