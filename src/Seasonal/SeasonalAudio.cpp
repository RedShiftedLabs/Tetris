#include "SeasonalAudio.h"
#include "Core/Random.h"
#include "Seasonal/WinterWorld.h"
#include <algorithm>
#include <cmath>

namespace Seasonal {

void SeasonalAudio::Stop(AudioManager &audio) {
  audio.SetWinterAmbience(false, 0.0f, 0.0f);
  audio.SetPlowEngine(false, 0.5f, false);
}

void SeasonalAudio::Update(float dt, bool winterActive, bool windowVisible,
                           const Settings &cfg, WinterWorld &world,
                           AudioManager &audio) {
  if (!winterActive || !windowVisible) {
    Stop(audio);
    return;
  }

  audio.Update(dt);

  const glm::vec2 screen = world.Snow().ScreenSize();
  const float w = std::max(1.0f, screen.x);

  // Continuous gentle breeze ambience smoothly crossfaded with visual snowfall intensity
  const float intensityNorm = world.Snow().SmoothedIntensityNorm();
  const float windNorm =
      std::clamp(std::abs(world.Snow().WindVelocityX()) / 68.0f, 0.0f, 1.0f);
  audio.SetWinterAmbience(true, intensityNorm, windNorm);

  // Snowplow continuous hum + horn feedback
  const auto &plow = world.Plow();
  if (plow.WantsEngineAudio() && cfg.snowplowEnabled) {
    audio.SetPlowEngine(true, std::clamp(plow.PositionX() / w, 0.0f, 1.0f),
                        plow.State() == PlowState::Struggling);
  } else {
    audio.SetPlowEngine(false, 0.5f, false);
  }

  if (world.Plow().ConsumeHonkEvent()) {
    audio.PlaySpatial(SFX_ID::PlowHorn,
                      std::clamp(world.Plow().PositionX() / w, 0.0f, 1.0f),
                      1.0f, 1.0f);
  }
  if (world.Decor().ConsumeClinkEvent()) {
    audio.PlaySpatial(SFX_ID::OrnamentClink, 0.5f, Random::Float(0.95f, 1.08f),
                      0.85f);
  }

  // Consumes buffered discrete cues triggered inside WinterWorld / EasterEggs
  world.DrainAudioEvents(audio, w);

  // Rare distant atmospheric bells in intense storms/menus
  m_distantBellsTimer -= dt;
  if (m_distantBellsTimer <= 0.0f) {
    m_distantBellsTimer = Random::Float(32.0f, 64.0f);
    if (!cfg.reducedMotion && cfg.snowIntensity != SnowIntensity::Low) {
      audio.PlaySpatial(SFX_ID::DistantBells, Random::Float(0.12f, 0.88f),
                        Random::Float(0.94f, 1.04f), 0.7f);
    }
  }
}

} // namespace Seasonal
