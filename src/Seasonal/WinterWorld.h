#pragma once

#include "Core/InputManager.h"
#include "Core/Profile.h"
#include "Seasonal/EasterEggs.h"
#include "Seasonal/SeasonalClock.h"
#include "Seasonal/SeasonalPerfGovernor.h"
#include "Seasonal/SnowSimulation.h"
#include "Seasonal/SnowballSystem.h"
#include "Seasonal/SnowmanSystem.h"
#include "Seasonal/SnowplowAgent.h"
#include "Seasonal/WinterDecor.h"
#include "Seasonal/WinterSave.h"
#include "UI/Theme.h"
#include <filesystem>
#include <glm/glm.hpp>

class AudioManager;

namespace Seasonal {

  enum class DecorSceneKind { None, MenuHome, MenuSub, Gameplay, Versus };

  class WinterWorld {
  public:
    void EnsureLoaded(const std::filesystem::path &saveDir, SeasonalDate date,
                      SnowIntensity intensity);
    void ReleaseResources();
    void FlushSave();

    void OnResize(glm::vec2 fbSize);
    void BeginFrameLayout();
    void RegisterObstacle(const UiObstacleRect &rect);
    void ReconcileLayout(bool reducedMotion);
    void ConfigureSceneDecor(DecorSceneKind kind, glm::vec2 screen,
                             float contentHalfWidthPx = 300.0f);

    // Handles plow click, snowball dragging/throwing, and snowman reactions.
    bool HandleInput(const InputManager &input, glm::vec2 mouseFb,
                     const Settings &cfg, bool allowSnowInteraction,
                     bool allowSnowmanBuilder, bool isGameplayScreen);

    void Update(float dt, const Settings &cfg, const PerfSnapshot &perf,
                glm::vec2 mouseFb, bool mouseInsideWindow);

    // Split passes so snow drifts, plow, decor & props layer cleanly behind/around UI.
    void RenderBackdropSnow(Renderer &renderer, const glm::mat4 &proj,
                            const Settings &cfg) const;
    void RenderForeground(const Theme::Canvas &ui, const Settings &cfg,
                          const PerfSnapshot &perf) const;

    void ClearSnow();
    void ClearSnowmen();
    void ClearAll();

    [[nodiscard]] SnowSimulation &Snow() {
      return m_snow;
    }
    [[nodiscard]] SnowmanSystem &Snowmen() {
      return m_snowmen;
    }
    [[nodiscard]] SnowballSystem &Snowballs() {
      return m_snowballs;
    }
    [[nodiscard]] SnowplowAgent &Plow() {
      return m_plow;
    }
    [[nodiscard]] WinterDecor &Decor() {
      return m_decor;
    }
    [[nodiscard]] EasterEggs &Eggs() {
      return m_easterEggs;
    }
    [[nodiscard]] WinterSaveData &SaveData() {
      return m_saveData;
    }
    [[nodiscard]] const WinterSaveData &SaveData() const {
      return m_saveData;
    }
    [[nodiscard]] WinterSyncState &SyncState() {
      return m_syncState;
    }
    [[nodiscard]] const WinterSyncState &SyncState() const {
      return m_syncState;
    }
    void ApplyMergedWinter(WinterSaveData data, WinterSyncState sync,
                           bool persistToDisk = true);
    void MarkDirty() {
      m_dirty = true;
    }
    [[nodiscard]] bool HonkedPlow() const {
      return m_honkedPlow;
    }
    void DrainAudioEvents(::AudioManager &audio, float screenW);

  private:
    std::filesystem::path m_saveDir;
    WinterSaveData m_saveData;
    WinterSyncState m_syncState;
    std::vector<WinterUuid> m_pendingDeletedSnowmen;
    std::vector<std::pair<WinterUuid, WinterUuid>> m_pendingDeletedAccessories;
    SnowSimulation m_snow;
    SnowballSystem m_snowballs;
    SnowmanSystem m_snowmen;
    SnowplowAgent m_plow;
    WinterDecor m_decor;
    EasterEggs m_easterEggs;
    std::vector<WinterAudioCue> m_audioCues;

    bool m_loaded = false;
    bool m_dirty = false;
    bool m_allowAmbientEggs = true;
    bool m_isGameplayScreen = false;
    bool m_allowSnowmanBuilder = true;
    bool m_honkedPlow = false;
    float m_autosaveTimer = 0.0f;
    float m_frostTime = 0.0f;

    glm::vec2 m_lastMouseFb{};
    glm::vec2 m_mouseVel{};
    bool m_hasMouseSample = false;

    void SyncSaveFromRuntime();
  };

} // namespace Seasonal
