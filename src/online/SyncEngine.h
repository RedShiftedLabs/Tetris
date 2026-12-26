#pragma once

#include "AuthService.h"
#include "HttpClient.h"
#include "OnlineTypes.h"
#include "SaveMerge.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Online {

class SyncEngine {
public:
  using SlotAppliedCallback = std::function<void(const std::string &slotKey)>;
  using StatusObserverFn =
      std::function<void(const SyncStatusSummary &status)>;
  using SyncCompleteFn = std::function<void(bool ok, OnlineNotice notice)>;

  struct Options {
    int debounceMs = 60000;
    int maxConflictRetries = 3;
    int maxEventsPerBatch = 50;
  };

  SyncEngine(HttpClient &http, AuthService &auth, OnlineConfig config,
             std::filesystem::path saveDir);
  SyncEngine(HttpClient &http, AuthService &auth, OnlineConfig config,
             std::filesystem::path saveDir, Options options);
  ~SyncEngine();

  SyncEngine(const SyncEngine &) = delete;
  SyncEngine &operator=(const SyncEngine &) = delete;

  // Main-thread frame tick (invoked by OnlineClient::DrainCallbacks).
  void Tick();
  void Shutdown();

  void UpdateConfig(OnlineConfig config);
  void SetSlotAppliedCallback(SlotAppliedCallback cb);
  void SetStatusObserver(StatusObserverFn cb);

  // Sync triggers.
  void RequestSyncNow(SyncCompleteFn onComplete = {});
  void QueueStatsEvent(const Statistics &delta, bool immediateFlush = false);
  void NotifySettingsSaved(const Settings &settings, bool immediateFlush = true);
  void NotifyRecordsChanged(bool clearOccurred = false,
                            bool immediateFlush = true);
  void NotifyWinterChanged(bool immediateFlush = false);
  void NotifyCheckpointChanged(GameMode mode, bool immediateFlush = false);
  void NotifyBestReplayChanged(std::string_view slotKey,
                               bool immediateFlush = false);

  // Status & conflict resolution (main thread).
  [[nodiscard]] SyncStatusSummary Status() const;
  [[nodiscard]] int64_t LastSyncUnixMs() const noexcept;
  [[nodiscard]] std::vector<SyncConflict> PendingConflicts() const;
  void ResolveConflict(std::string_view slotKey,
                       ConflictResolution resolution,
                       SyncCompleteFn onComplete = {});

  [[nodiscard]] const LocalSyncState &State() const noexcept;

private:
  struct Impl;
  std::unique_ptr<Impl> m;
};

} // namespace Online
