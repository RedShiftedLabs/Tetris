#pragma once

#include "Profile.h"
#include <algorithm>
#include <array>

struct FramePacing {
  float limitHz;   // Effective ceiling, or zero for uncapped rendering.
  float effectsHz; // Budget for visible seasonal effects.

  static constexpr FramePacing For(FpsCapMode mode, float displayHz,
                                   bool vsync) {
    constexpr std::array rates{0.f,   30.f,  60.f,  90.f, 120.f,
                               144.f, 165.f, 240.f, 0.f};
    static_assert(rates.size() ==
                  static_cast<size_t>(FpsCapMode::Unlimited) + 1);
    const auto index = static_cast<size_t>(mode);
    const float requested = mode == FpsCapMode::Auto || index >= rates.size()
                                ? displayHz
                                : rates[index];
    const float visible =
        requested > 0 ? std::min(displayHz, requested) : displayHz;
    return {vsync ? visible : requested, visible};
  }
};
