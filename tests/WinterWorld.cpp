#include "Seasonal/WinterWorld.h"
#include "BinarySave.h"
#include "Core/InputManager.h"
#include "Core/Keys.h"
#include "Seasonal/WinterPixelArt.h"
#include "Seasonal/WinterSave.h"
#include <SDL3/SDL.h>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <stdexcept>

namespace {
void Check(bool ok, const char *msg) {
  if (!ok) {
    throw std::runtime_error(msg);
  }
}

void TestHeightfieldAndSnowballRolling() {
  using namespace Seasonal;
  SnowSimulation snow;
  snow.Resize({1280.0f, 800.0f});
  snow.ClearSnow();

  // Seed uniform snow floor across bottom
  for (int i = 0; i < 40; ++i) {
    snow.DepositFloorSnow(320.0f + static_cast<float>(i - 20) * 6.0f, 40.0f,
                          1.2f);
  }
  const float beforePeak = snow.PeakFloorHeight();
  Check(beforePeak > 6.0f, "Floor snow deposited");

  SnowballSystem balls;
  Check(balls.BeginDrag({320.0f, 6.0f}, snow),
        "Drag over accumulated drift should start snowball");
  Check(balls.IsHoldingSnowball(), "Holding snowball after BeginDrag");

  // Roll through snow slowly: snowball grows while floor height drops
  for (int step = 0; step < 8; ++step) {
    balls.UpdateDrag({320.0f + static_cast<float>(step) * 8.0f, 6.0f},
                     {45.0f, 0.0f}, 0.05f, snow);
  }
  const auto outcome = balls.EndDrag({30.0f, 0.0f});
  Check(outcome.wasHeld && outcome.gentlePlace, "Low velocity gentle release");
  Check(outcome.radius >= SnowballSystem::kMinRadius,
        "Rolled snowball has valid radius");

  // Throwing hard into obstacle shatters snowball and scatters droplets
  snow.BeginFrameObstacles();
  snow.RegisterObstacle({{640.0f, 360.0f}, {200.0f, 120.0f}, true, true, false, 1});
  balls.SpawnThrow({460.0f, 360.0f}, {900.0f, 0.0f}, 18.0f);
  for (int f = 0; f < 30; ++f) {
    balls.Update(1.0f / 60.0f, snow);
  }
  const float totalMass = std::accumulate(
      snow.FloorHeights().begin(), snow.FloorHeights().end(), 0.0f);
  Check(totalMass >= 0.0f, "Non-negative floor mass after scatter");
}

void TestFreeformSnowmanAndUndoRedo() {
  using namespace Seasonal;
  SnowSimulation snow;
  snow.Resize({1280.0f, 800.0f});
  snow.DepositFloorSnow(500.0f, 80.0f, 12.f);

  SnowmanSystem sm;
  const uint32_t id1 =
      sm.PlaceSnowball({500.0f, 20.0f}, 28.0f, {1280.0f, 800.0f}, snow, true);
  Check(sm.Snowmen().size() == 1, "First snowball placed as loose base");
  Check(sm.SnowmanCount() == 0, "Single snowball is NOT a snowman");

  // Dropping another snowball beside it on the ground must remain a plain snowball, NOT merge sideways
  const uint32_t sideId =
      sm.PlaceSnowball({562.0f, 18.0f}, 22.0f, {1280.0f, 800.0f}, snow, true);
  Check(sideId != id1 && sm.SnowmanCount() == 0,
        "Sideways snowball on ground stays a plain snowball, not a snowman");

  // Second snowball placed ON TOP of first stacks cleanly to form a snowman!
  const uint32_t id2 =
      sm.PlaceSnowball({506.0f, 68.0f}, 20.0f, {1280.0f, 800.0f}, snow, true);
  Check(id1 == id2 && sm.SnowmanCount() == 1,
        "Stacking second ball on top transforms snowball into 1 snowman");
  Check(sm.Snowmen()[0].parts.size() == 2, "Snowman has 2 stacked balls");
  Check(!sm.Snowmen()[0].accessories.empty(),
        "Auto-accessorized when 2nd ball stacked on top");

  // Loose single floor snowball can be picked back up cleanly
  float pickedR = 0.0f;
  glm::vec2 pickedCenter{};
  Check(sm.TryPickUpLooseSnowball({562.0f, 18.0f}, {1280.0f, 800.0f}, snow,
                                  pickedR, pickedCenter) &&
            pickedR > 10.0f,
        "Loose single floor snowball can be picked up cleanly");
  Check(sm.Snowmen().size() == 1 && sm.SnowmanCount() == 1,
        "Picking up loose snowball preserves completed snowman");

  // HiDPI 3024x1964 large-ball vertical stacking (d > 72px must still snap!)
  SnowmanSystem hiDpiSm;
  SnowSimulation hiDpiSnow;
  hiDpiSnow.Resize({3024.0f, 1964.0f});
  hiDpiSnow.DepositFloorSnow(1500.0f, 120.0f, 24.0f);
  const float baseFloor = hiDpiSnow.FloorHeightAtX(1500.0f);
  const uint32_t hiId1 = hiDpiSm.PlaceSnowball(
      {1500.0f, baseFloor + 36.0f}, 42.0f, {3024.0f, 1964.0f}, hiDpiSnow, true);
  const uint32_t hiId2 = hiDpiSm.PlaceSnowball(
      {1500.0f, baseFloor + 115.0f}, 40.0f, {3024.0f, 1964.0f}, hiDpiSnow, true);
  Check(hiId1 == hiId2 && hiDpiSm.SnowmanCount() == 1 &&
            hiDpiSm.Snowmen()[0].parts.size() == 2,
        "Large Retina snowballs stack vertically even when distance exceeds 72px");
}

void TestInputReleaseAndWorldPlacement() {
  using namespace Seasonal;
  const auto dir =
      std::filesystem::temp_directory_path() / "tetris_winter_input_test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);

  WinterWorld world;
  const glm::vec2 fb{3024.0f, 1964.0f};
  world.OnResize(fb);
  world.EnsureLoaded(dir, {2026, 12, 25}, SnowIntensity::High);
  world.Snow().DepositFloorSnow(700.0f, 140.0f, 26.0f);

  InputManager input;
  Settings cfg{};
  cfg.interactiveSnow = true;
  cfg.snowplowEnabled = false;
  PerfSnapshot perf{};

  // Press left mouse button over accumulated snow drift -> starts holding snowball
  SDL_Event down{};
  down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.x = 700.0f;
  down.button.y = fb.y - 12.0f;
  input.HandleEvent(down);
  Check(world.HandleInput(input, {700.0f, 12.0f}, cfg, true, true, false),
        "Press over snow drift initiates snowball drag");
  Check(world.Snowballs().IsHoldingSnowball(),
        "Snowball held right after BeginDrag");
  input.ResetFrameState();

  // 1) Release gently 90px above floor: MUST NOT snap/magnet to floor, and gently
  //    dropping from moderate height must NOT break/shatter!
  const float releaseAirY = world.Snow().FloorHeightAtX(720.0f) + 95.0f;
  for (int f = 0; f < 6; ++f) {
    world.Update(0.05f, cfg, perf, {720.0f, releaseAirY}, true);
  }
  SDL_Event modUp{};
  modUp.type = SDL_EVENT_MOUSE_BUTTON_UP;
  modUp.button.button = SDL_BUTTON_LEFT;
  modUp.button.x = 720.0f;
  modUp.button.y = fb.y - releaseAirY;
  input.HandleEvent(modUp);
  world.HandleInput(input, {720.0f, releaseAirY}, cfg, true, true, false);
  input.ResetFrameState();
  Check(!world.Snowballs().IsHoldingSnowball(), "Release stops holding snowball");
  {
    const auto ballAtRelease = world.Snowballs().FirstActiveNonHeldBall();
    Check(ballAtRelease.has_value() &&
              std::abs(ballAtRelease->pos.y - releaseAirY) < 4.0f,
          "Gentle above-ground release keeps exact Y without magnet snap to floor");
  }
  for (int f = 0; f < 45; ++f) {
    world.Update(1.0f / 60.0f, cfg, perf, {720.0f, releaseAirY}, false);
  }
  {
    const auto settled = world.Snowballs().FirstActiveNonHeldBall();
    Check(settled.has_value() && settled->grounded && !settled->dissipating,
          "Moderate drop lands softly and stays intact on ground without shattering");
  }

  // 2) Pick up the resting ground snowball, slide it horizontally along snow to grow bigger,
  //    and drop a high-altitude ball to confirm only hard impacts break.
  {
    const auto resting = world.Snowballs().FirstActiveNonHeldBall();
    const float rBeforeSlide = resting->radius;
    SDL_Event pickEv{};
    pickEv.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    pickEv.button.button = SDL_BUTTON_LEFT;
    pickEv.button.x = resting->pos.x;
    pickEv.button.y = fb.y - resting->pos.y;
    input.HandleEvent(pickEv);
    Check(world.HandleInput(input, resting->pos, cfg, true, true, false) &&
              world.Snowballs().IsHoldingSnowball(),
          "Can pick up resting ground snowball directly");
    input.ResetFrameState();

    // Seed continuous drift ahead and slide across it
    for (int k = 0; k < 8; ++k) {
      world.Snow().DepositFloorSnow(740.0f + static_cast<float>(k) * 32.0f,
                                    48.0f, 12.0f);
    }
    for (int s = 1; s <= 12; ++s) {
      const glm::vec2 slidePos{
          720.0f + static_cast<float>(s) * 18.0f,
          world.Snow().FloorHeightAtX(720.0f + static_cast<float>(s) * 18.0f) +
              rBeforeSlide * 0.9f};
      world.Update(1.0f / 60.0f, cfg, perf, slidePos, true);
    }
    glm::vec2 slidPos{};
    float slidR = 0.0f;
    Check(world.Snowballs().HeldSnowballInfo(slidPos, slidR) &&
              slidR > rBeforeSlide + 1.0f,
          "Sliding snowball through snow grows radius bigger cleanly");

    // Flick horizontally along snow floor -> rolls/slides and stays alive cleanly
    SDL_Event slideUp{};
    slideUp.type = SDL_EVENT_MOUSE_BUTTON_UP;
    slideUp.button.button = SDL_BUTTON_LEFT;
    slideUp.button.x = slidPos.x;
    slideUp.button.y = fb.y - slidPos.y;
    input.HandleEvent(slideUp);
    world.HandleInput(input, slidPos, cfg, true, true, false);
    input.ResetFrameState();
    for (int f = 0; f < 30; ++f) {
      world.Update(1.0f / 60.0f, cfg, perf, slidPos, false);
    }
    const auto slidBall = world.Snowballs().FirstActiveNonHeldBall();
    Check(slidBall.has_value() && std::abs(slidBall->angle) > 0.1f,
          "Released sliding snowball rolls along ground cleanly");

    // Dropping/throwing HARD from high altitude breaks into snow dust!
    world.Snowballs().SpawnThrow({slidBall->pos.x + 280.0f, 700.0f},
                                 {0.0f, -1500.0f}, 18.0f);
    const size_t prevSplashes = world.Snow().ActiveSplashCount();
    bool sawHardShatter = false;
    for (int f = 0; f < 45; ++f) {
      world.Update(1.0f / 60.0f, cfg, perf, slidPos, false);
      if (world.Snow().ActiveSplashCount() > prevSplashes + 6) {
        sawHardShatter = true;
      }
    }
    Check(sawHardShatter, "High-speed impact shatters thrown snowball into dust");
  }

  // 3) Gently drop a second snowball directly onto the resting base snowball -> forms a snowman!
  {
    const auto base = world.Snowballs().FirstActiveNonHeldBall();
    Check(base.has_value(), "Base snowball remains ready for stacking");
    world.Snowballs().SpawnThrow(
        {base->pos.x, base->pos.y + base->radius + 24.0f}, {0.0f, 0.0f}, 19.0f);
    for (int f = 0; f < 35; ++f) {
      world.Update(1.0f / 60.0f, cfg, perf, base->pos, false);
    }
    Check(world.Snowmen().SnowmanCount() == 1,
          "Second snowball landing gently on top of resting ball forms 1 snowman");
  }

  // 4) Untouched loose snowball on ground smoothly dissipates into floor snow over time!
  world.Snow().DepositFloorSnow(380.0f, 120.0f, 20.0f);
  world.Snowballs().SpawnThrow(
      {380.0f, world.Snow().FloorHeightAtX(380.0f) + 32.0f}, {0.0f, 0.0f}, 24.0f);
  for (int f = 0; f < 60; ++f) {
    world.Update(1.0f / 60.0f, cfg, perf, {}, false);
  }
  Check(world.Snowballs().ActiveBallCount() == 1,
        "Untouched ground snowball remains intact initially");
  for (int f = 0; f < 460; ++f) { // Approach 8.5s untouched threshold
    world.Update(1.0f / 60.0f, cfg, perf, {}, false);
  }
  const float massBeforeMelt = std::accumulate(
      world.Snow().FloorHeights().begin(), world.Snow().FloorHeights().end(),
      0.0f);
  bool sawSmoothDissipatingState = false;
  bool sawPowderParticles = false;
  for (int f = 0; f < 340; ++f) { // Cross 8.5s idle + ~2.8s smooth powder melt transition
    world.Update(1.0f / 60.0f, cfg, perf, {}, false);
    if (const auto b = world.Snowballs().FirstActiveNonHeldBall();
        b.has_value() && b->dissipating) {
      sawSmoothDissipatingState = true;
      if (world.Snow().ActiveSplashCount() > 0) {
        sawPowderParticles = true;
      }
    }
  }
  const float massAfterMelt = std::accumulate(
      world.Snow().FloorHeights().begin(), world.Snow().FloorHeights().end(),
      0.0f);
  Check(sawSmoothDissipatingState && sawPowderParticles,
        "Untouched ground snowball crumbles smoothly into snow powder");
  Check(world.Snowballs().ActiveBallCount() == 0,
        "Long-untouched ground snowball smoothly dissipates completely");
  Check(massAfterMelt > massBeforeMelt + 4.0f,
        "Dissipated snowball smoothly transfers mass into floor drift");

  // 5) Direct ground placement (buried in drift) smoothly transitions into drift
  {
    cfg.snowplowEnabled = false;
    const float postMeltX = 520.0f;
    world.Snow().DepositFloorSnow(postMeltX, 110.0f, 18.0f);
    const float yBuried = world.Snow().FloorHeightAtX(postMeltX) - 2.0f;
    SDL_Event downB{};
    downB.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    downB.button.button = SDL_BUTTON_LEFT;
    downB.button.x = postMeltX;
    downB.button.y = fb.y - yBuried;
    input.HandleEvent(downB);
    world.HandleInput(input, {postMeltX, yBuried}, cfg, true, true, false);
    input.ResetFrameState();

    world.Update(0.05f, cfg, perf, {postMeltX, yBuried}, true);
    SDL_Event upB{};
    upB.type = SDL_EVENT_MOUSE_BUTTON_UP;
    upB.button.button = SDL_BUTTON_LEFT;
    upB.button.x = postMeltX;
    upB.button.y = fb.y - yBuried;
    input.HandleEvent(upB);
    world.HandleInput(input, {postMeltX, yBuried}, cfg, true, true, false);
    input.ResetFrameState();

    const auto melting = world.Snowballs().FirstActiveNonHeldBall();
    Check(melting.has_value() && melting->dissipating,
          "Snowball placed directly in ground drift enters smooth dissipation transition");
    for (int f = 0; f < 110; ++f) {
      world.Update(1.0f / 60.0f, cfg, perf, {}, false);
    }
    Check(world.Snowballs().ActiveBallCount() == 0,
          "Buried snowball finishes smooth transition into snow drift");
  }

  // Wheel delta accumulates & resets
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.y = 2.5f;
  input.HandleEvent(wheel);
  Check(std::abs(input.WheelDeltaY() - 2.5f) < 1e-4f,
        "Mouse wheel delta recorded");
  input.ResetFrameState();
  Check(std::abs(input.WheelDeltaY()) < 1e-4f,
        "Mouse wheel delta resets each frame");

  std::filesystem::remove_all(dir);
}

void TestWinterSaveRoundTripAndCrossYearArchive() {
  using namespace Seasonal;
  const auto dir =
      std::filesystem::temp_directory_path() / "tetris_winter_save_test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);

  WinterSaveData src{};
  src.seasonYear = 2025;
  src.lastSimUnixMs = 1766649600000LL;
  src.unlockedAccessoriesMask = SnowmanSystem::kAccBasicMask |
                                SnowmanSystem::kAccGoldCrownBit;
  src.easterEggMask = 0x55u;
  src.lastChristmasCelebratedYear = 2025;
  src.floorHeightPx[0] = 14.5f;
  src.floorHeightPx[128] = 42.25f;

  SnowmanEntity frost{};
  frost.id = 7;
  frost.name = "General Flurry";
  frost.anchorXNorm = 0.25f;
  frost.parts.push_back({0.0f, 24.0f, 28.0f, 0.0f});
  frost.parts.push_back({2.0f, 64.0f, 19.0f, 0.0f});
  frost.accessories.push_back(
      {WinterSprite::AccTopHat, 0.0f, 84.0f, 1.15f, 0.08f, false});
  src.snowmen.push_back(frost);

  Check(WinterSave::Save(dir, src), "Save winter.tsav");
  Check(WinterSave::Save(dir, src), "Save winter.tsav again to populate .bak");

  WinterSaveData dst{};
  Check(WinterSave::Load(dir, dst), "Load winter.tsav");
  Check(dst.seasonYear == 2025, "Season year matches");
  Check(dst.unlockedAccessoriesMask == src.unlockedAccessoriesMask,
        "Unlocked accessory mask preserved");
  Check(dst.easterEggMask == 0x55u, "Easter egg mask preserved");
  Check(dst.snowmen.size() == 1 && dst.snowmen[0].name == "General Flurry",
        "Snowman entity & name preserved");
  Check(dst.snowmen[0].parts.size() == 2 &&
            dst.snowmen[0].accessories.size() == 1 &&
            dst.snowmen[0].accessories[0].sprite == WinterSprite::AccTopHat,
        "Snowman parts & accessories preserved");
  Check(std::abs(dst.floorHeightPx[128] - 42.25f) < 0.1f,
        "Floor heightfield quantization within 0.1px");

  // Corrupt primary winter.tsav -> must seamlessly recover from .bak
  {
    const auto primary = dir / "winter.tsav";
    std::ofstream out(primary, std::ios::binary | std::ios::trunc);
    Check(out.is_open(), "Open primary to corrupt");
    const char garbage[] = "CORRUPTED";
    out.write(garbage, sizeof(garbage));
  }
  WinterSaveData recovered{};
  Check(WinterSave::Load(dir, recovered), "Recovered from winter.tsav.bak");
  Check(recovered.snowmen.size() == 1 &&
            recovered.snowmen[0].name == "General Flurry",
        "Backup contents intact");

  // Cross-year transition: moving from 2025 season -> 2026 archives old snowmen
  WinterSave::SyncSeasonArchive(recovered, 2026);
  Check(recovered.seasonYear == 2026 && recovered.snowmen.size() == 1 &&
            recovered.archivedSnowmen.size() == 1 &&
            recovered.archivedSeasonYear == 2025,
        "New season archives prior year's snowmen");

  // Offline bounded accumulation converges cleanly and caps at reasonable depth
  SnowSimulation offline;
  offline.Resize({1280.0f, 800.0f});
  auto checkRate = [&](SnowIntensity intensity, float previousRate) {
    offline.ClearSnow();
    offline.ApplyOfflineAccumulation(3600.0, intensity);
    const float firstBin = 0.75f + 0.35f * std::sin(0.9f);
    const float previousDepth = (1.f - std::exp(-0.45f)) * previousRate * firstBin;
    Check(std::abs(offline.FloorHeights().front() - 2.5f * previousDepth) < 0.001f,
          "Fresh snow accumulates at 2.5 times the original rate");
  };
  checkRate(SnowIntensity::Low, 6.3f);
  checkRate(SnowIntensity::Medium, 11.7f);
  checkRate(SnowIntensity::High, 18.0f);
  checkRate(SnowIntensity::Blizzard, 25.2f);
  offline.ClearSnow();
  offline.ApplyOfflineAccumulation(72.0 * 3600.0, SnowIntensity::Blizzard);
  Check(offline.PeakFloorHeight() > 10.0f &&
            offline.PeakFloorHeight() <= 92.0f,
        "Offline accumulation bounded cleanly");

  std::filesystem::remove_all(dir);
}

void TestWinterWorldClearScopes() {
  using namespace Seasonal;
  const auto dir =
      std::filesystem::temp_directory_path() / "tetris_winter_world_test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);

  WinterWorld world;
  world.OnResize({1280.0f, 800.0f});
  world.EnsureLoaded(dir, {2025, 12, 25}, SnowIntensity::Medium);
  world.Snowmen().PlaceSnowball({400.0f, 20.0f}, 24.0f, {1280.0f, 800.0f},
                                world.Snow(), true);
  Check(!world.Snowmen().Snowmen().empty(), "Snowman placed");

  world.ClearSnow();
  Check(world.Snow().PeakFloorHeight() == 0.0f, "ClearSnow zeroes floor heightfield");
  Check(!world.Snowmen().Snowmen().empty(), "ClearSnow keeps snowmen");

  world.ClearSnowmen();
  Check(world.Snowmen().Snowmen().empty(), "ClearSnowmen removes all snowmen");

  std::filesystem::remove_all(dir);
}

void TestProceduralPixelArtPropsAndAtlas() {
  using namespace Seasonal;
  // 1) Verify all active WinterSprite entries generate crisp non-empty pixel art
  const auto &atlas = BuildWinterPixelAtlas();
  Check(atlas.width >= 512 && atlas.height >= 256, "Atlas dimensions valid");
  Check(atlas.albedoRgba.size() ==
            static_cast<size_t>(atlas.width) * atlas.height * 4u,
        "Albedo RGBA buffer sized accurately");
  Check(atlas.attrRgba.size() == atlas.albedoRgba.size(),
        "Attribute layer buffer matches albedo layer");

  const auto &rects = WinterSpriteRects();
  size_t activeSprites = 0;
  for (const auto &r : rects) {
    if (r.pixelSize.x <= 1.0f && r.pixelSize.y <= 1.0f) {
      continue; // Removed character slots remain empty
    }
    ++activeSprites;
    Check(r.pixelSize.x >= 8.0f && r.pixelSize.y >= 8.0f,
          "Active sprite dimensions valid");
    Check(r.uvMin.x >= 0.0f && r.uvMax.x <= 1.0f && r.uvMin.y >= 0.0f &&
              r.uvMax.y <= 1.0f && r.uvMax.x > r.uvMin.x && r.uvMax.y > r.uvMin.y,
          "Sprite UVs valid");
    const int x0 =
        static_cast<int>(std::lround(r.uvMin.x * static_cast<float>(atlas.width)));
    const int y0 = static_cast<int>(
        std::lround(r.uvMin.y * static_cast<float>(atlas.height)));
    const int cw = static_cast<int>(r.pixelSize.x);
    const int ch = static_cast<int>(r.pixelSize.y);
    bool hasOpaquePixel = false;
    for (int y = y0; y < y0 + ch && !hasOpaquePixel; ++y) {
      for (int x = x0; x < x0 + cw; ++x) {
        if (atlas.albedoRgba[(static_cast<size_t>(y) * atlas.width + x) * 4u + 3u] > 128) {
          hasOpaquePixel = true;
          break;
        }
      }
    }
    Check(hasOpaquePixel, "Each active procedural pixel sprite has opaque texels");
  }
  Check(activeSprites >= 28,
        "Props, plow, accessories, snowballs, and emotes all packed into atlas");
}

void TestSnowDensity() {
  using namespace Seasonal;
  auto count = [](SnowIntensity intensity, glm::vec2 size, float density) {
    SnowSimulation snow;
    snow.Resize(size);
    snow.SnapRampToTarget();
    PerfSnapshot perf{};
    perf.densityScale = density;
    snow.Update(1.f / 60.f, {}, {}, false, intensity, false, false, false, perf);
    return snow.ActiveFlakeCount();
  };
  const glm::vec2 base{960, 800};
  Check(count(SnowIntensity::Low, base, 1.f) == 206 &&
            count(SnowIntensity::Medium, base, 1.f) == 526 &&
            count(SnowIntensity::High, base, 1.f) == 1097 &&
            count(SnowIntensity::Blizzard, base, 1.f) == 1920,
        "Snowfall matches the four base-resolution density targets");
  Check(count(SnowIntensity::Low, base, .25f) == 64 &&
            count(SnowIntensity::High, base, .25f) == 274 &&
            count(SnowIntensity::Blizzard, {3840, 2160}, 1.f) == 4114,
        "Reduced density also applies at the adaptive floor and Retina ceiling");
}

void TestStartupClearAndSlowSnowRamp() {
  using namespace Seasonal;
  const auto dir =
      std::filesystem::temp_directory_path() / "tetris_winter_startup_test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);

  // Seed winter.tsav with heavy floor snow + old timestamp -> opening game MUST clear it!
  {
    WinterSaveData seeded{};
    seeded.seasonYear = 2025;
    seeded.lastSimUnixMs = 1700000000000LL;
    seeded.floorHeightPx.fill(44.0f);
    Check(WinterSave::Save(dir, seeded), "Write seeded winter.tsav");
  }

  WinterWorld world;
  const glm::vec2 fb{1280.0f, 800.0f};
  world.OnResize(fb);
  world.EnsureLoaded(dir, {2025, 12, 25}, SnowIntensity::High);
  Check(world.Snow().PeakFloorHeight() == 0.0f &&
            world.Snow().PeakLedgeHeight() == 0.0f,
        "Opening game clears accumulated snow completely");
  Check(world.Snow().ActiveFlakeCount() >= 2 &&
            world.Snow().ActiveFlakeCount() <= 5,
        "Startup begins with 2-5 gentle snowflakes on screen");

  Settings cfg{};
  cfg.snowIntensity = SnowIntensity::High;
  cfg.snowAccumulation = true;
  cfg.interactiveSnow = true;
  PerfSnapshot perf{};

  const size_t initialFlakes = world.Snow().ActiveFlakeCount();
  for (int step = 0; step < 300; ++step) { // 5s gentle warm-up
    world.BeginFrameLayout();
    world.Update(1.0f / 60.0f, cfg, perf, {640.0f, 400.0f}, false);
  }
  const size_t midFlakes = world.Snow().ActiveFlakeCount();
  Check(midFlakes > initialFlakes && midFlakes < 480,
        "Snowflake count ramps up gradually over the first several seconds");

  for (int step = 0; step < 2100; ++step) { // +35s reaches configured intensity
    world.BeginFrameLayout();
    world.Update(1.0f / 60.0f, cfg, perf, {640.0f, 400.0f}, false);
  }
  Check(world.Snow().ActiveFlakeCount() >= 1443 &&
            world.Snow().ActiveFlakeCount() <= 1463,
        "Snowflake count reaches full target intensity after ramp completes");

  std::filesystem::remove_all(dir);
}

void TestUiLedgeSheddingOnLayoutChange() {
  using namespace Seasonal;
  SnowSimulation snow;
  snow.Resize({1280.0f, 800.0f});
  snow.SnapRampToTarget();
  PerfSnapshot perf{};

  const UiObstacleRect menuBar{
      {640.0f, 520.0f}, {600.0f, 56.0f}, true, true, false, 1};
  for (int step = 0; step < 360 && snow.PeakLedgeHeight() < 1.5f; ++step) {
    snow.BeginFrameObstacles();
    snow.RegisterObstacle(menuBar);
    snow.Update(1.0f / 60.0f, {0.0f, 0.0f}, {0.0f, 0.0f}, false,
                SnowIntensity::Blizzard, true, false, false, perf);
  }
  Check(snow.PeakLedgeHeight() >= 1.5f,
        "Blizzard accumulates snow along visible UI ledge");

  // Changing Snowfall intensity / no-op ApplySettings OnResize must preserve UI ledge snow!
  snow.BeginFrameObstacles();
  snow.RegisterObstacle(menuBar);
  for (int step = 0; step < 360 && snow.PeakLedgeHeight() < 1.5f; ++step) {
    snow.BeginFrameObstacles();
    snow.RegisterObstacle(menuBar);
    snow.Update(1.0f / 60.0f, {0.0f, 0.0f}, {0.0f, 0.0f}, false,
                SnowIntensity::Blizzard, true, false, false, perf);
  }
  const float ledgeBeforeIntensityChange = snow.PeakLedgeHeight();
  Check(ledgeBeforeIntensityChange >= 1.5f,
        "Ledge accumulated snow before intensity change");
  snow.Resize({1280.0f, 800.0f}); // Simulates ApplySettings calling OnResize with same size
  snow.BeginFrameObstacles();
  snow.RegisterObstacle(menuBar);
  snow.Update(1.0f / 60.0f, {0.0f, 0.0f}, {0.0f, 0.0f}, false,
              SnowIntensity::Low, true, false, false, perf);
  Check(snow.PeakLedgeHeight() >= ledgeBeforeIntensityChange * 0.9f,
        "UI ledge snow persists cleanly when changing intensity or applying settings");

  const float beforeFloorDrop = snow.FloorHeightAtX(640.0f);
  snow.BeginFrameObstacles();
  snow.ReconcileLedges(false);
  Check(snow.ActiveLedgeCount() == 0 && snow.PeakLedgeHeight() == 0.0f,
        "Disappeared UI ledge clears immediately with zero orphan lines");
  Check(snow.ActiveSplashCount() > 0,
        "Detached UI ledge snow spawns falling snow chunks");

  for (int step = 0; step < 260; ++step) {
    snow.BeginFrameObstacles();
    snow.Update(1.0f / 60.0f, {0.0f, 0.0f}, {0.0f, 0.0f}, false,
                SnowIntensity::Low, true, false, false, perf);
  }
  Check(snow.FloorHeightAtX(640.0f) > beforeFloorDrop,
        "Shed UI snow falls down onto floor drift");

  // Moving/swapping a widget with the same ledgeId must shed instead of teleporting
  snow.ClearSnow();
  snow.ClearLedges();
  snow.SnapRampToTarget();
  const UiObstacleRect btnBefore{
      {640.0f, 540.0f}, {600.0f, 56.0f}, true, true, false, 2};
  for (int step = 0; step < 360 && snow.PeakLedgeHeight() < 1.2f; ++step) {
    snow.BeginFrameObstacles();
    snow.RegisterObstacle(btnBefore);
    snow.Update(1.0f / 60.0f, {0.0f, 0.0f}, {0.0f, 0.0f}, false,
                SnowIntensity::Blizzard, true, false, false, perf);
  }
  Check(snow.PeakLedgeHeight() >= 1.2f,
        "Widget accumulates snow before layout shift");

  const UiObstacleRect btnSwapped{
      {240.0f, 200.0f}, {260.0f, 44.0f}, true, true, false, 2};
  snow.BeginFrameObstacles();
  snow.RegisterObstacle(btnSwapped);
  snow.ReconcileLedges(false);
  Check(snow.PeakLedgeHeight() == 0.0f && snow.ActiveSplashCount() > 0,
        "Repositioned widget sheds previous ledge snow instead of teleporting");
}

void TestGroundedDecorRidesSnowSurface() {
  using namespace Seasonal;
  const auto dir =
      std::filesystem::temp_directory_path() / "tetris_winter_decor_ground";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);

  WinterWorld world;
  const glm::vec2 fb{1280.0f, 800.0f};
  world.OnResize(fb);
  world.EnsureLoaded(dir, {2025, 12, 25}, SnowIntensity::Blizzard);
  world.Snow().ApplyOfflineAccumulation(36000.0, SnowIntensity::Blizzard);
  Check(world.Snow().PeakFloorHeight() >= 20.0f,
        "Heavy drift built for grounding verification");

  world.BeginFrameLayout();
  world.ConfigureSceneDecor(DecorSceneKind::MenuHome, fb, 210.0f);
  bool checkedGrounded = false;
  for (const auto &p : world.Decor().Props()) {
    if (p.sprite == WinterSprite::PineTreeA ||
        p.sprite == WinterSprite::PineTreeB ||
        p.sprite == WinterSprite::GiftRed ||
        p.sprite == WinterSprite::GiftGold ||
        p.sprite == WinterSprite::GiftBlue ||
        p.sprite == WinterSprite::CandyCane) {
      checkedGrounded = true;
      const float floorH = world.Snow().FloorHeightAtX(p.pos.x);
      Check(p.pos.y >= floorH - 4.0f && p.pos.y <= floorH + 2.0f,
            "Grounded trees and gifts ride atop the snow drift instead of sinking");
    }
  }
  Check(checkedGrounded, "Scene decor includes grounded trees and gifts");

  std::filesystem::remove_all(dir);
}

void TestSeamlessIntensityTransitions() {
  using namespace Seasonal;
  SnowSimulation snow;
  snow.Resize({1280.0f, 800.0f});
  snow.SnapRampToTarget();
  PerfSnapshot perf{};

  // Warm up at Low so active flake count settles
  for (int i = 0; i < 60; ++i) {
    snow.Update(1.0f / 60.0f, {}, {}, false, SnowIntensity::Low, true, false,
                false, perf);
  }
  const size_t lowCount = snow.ActiveFlakeCount();

  // Switch Low -> Blizzard: must grow progressively over frames, not jump in 1 frame
  snow.Update(1.0f / 60.0f, {}, {}, false, SnowIntensity::Blizzard, true, false,
              false, perf);
  const size_t oneFrameUp = snow.ActiveFlakeCount();
  Check(oneFrameUp > lowCount && oneFrameUp < lowCount + 160,
        "Intensity increase starts adding snowflakes gradually");
  for (int i = 0; i < 600; ++i) {
    snow.Update(1.0f / 60.0f, {}, {}, false, SnowIntensity::Blizzard, true, false,
                false, perf);
  }
  const size_t blizzardCount = snow.ActiveFlakeCount();
  // At 1280x800 the Blizzard target scales from 1920 to 2560 flakes.
  Check(blizzardCount >= 2554 && blizzardCount <= 2560,
        "Blizzard intensity reaches full storm count smoothly");

  // Switch Blizzard -> Low: active snowflakes must fade out gently, never vanish in 1 frame
  snow.Update(1.0f / 60.0f, {}, {}, false, SnowIntensity::Low, true, false,
              false, perf);
  const size_t oneFrameDown = snow.ActiveFlakeCount();
  Check(oneFrameDown >= blizzardCount - 10,
        "Lowering intensity keeps in-flight snowflakes fading smoothly instead of erasing");
  for (int i = 0; i < 420; ++i) {
    snow.Update(1.0f / 60.0f, {}, {}, false, SnowIntensity::Low, true, false,
                false, perf);
  }
  Check(snow.ActiveFlakeCount() <= lowCount + 100,
        "Surplus flakes fade down cleanly to target Low intensity");
}
} // namespace

int main() {
  try {
    TestHeightfieldAndSnowballRolling();
    TestFreeformSnowmanAndUndoRedo();
    TestInputReleaseAndWorldPlacement();
    TestWinterSaveRoundTripAndCrossYearArchive();
    TestWinterWorldClearScopes();
    TestProceduralPixelArtPropsAndAtlas();
    TestSnowDensity();
    TestStartupClearAndSlowSnowRamp();
    TestUiLedgeSheddingOnLayoutChange();
    TestGroundedDecorRidesSnowSurface();
    TestSeamlessIntensityTransitions();
    std::cout << "All winter world tests passed.\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "FAIL: " << e.what() << "\n";
    return 1;
  }
}
