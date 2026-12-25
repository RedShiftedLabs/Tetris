#pragma once

#include "Audio/AudioManager.h"
#include "Profile.h"
#include "Seasonal/SnowSimulation.h"
#include "Seasonal/SnowplowAgent.h"
#include "Seasonal/WinterDecor.h"
#include <glm/glm.hpp>

namespace Seasonal {

class WinterWorld;

class SeasonalAudio {
public:
  void Update(float dt, bool winterActive, bool windowVisible,
              const Settings &cfg, WinterWorld &world, AudioManager &audio);
  static void Stop(AudioManager &audio);

private:
  float m_distantBellsTimer = 28.0f;
};

} // namespace Seasonal
