#pragma once

#include "Core/BinarySave.h"
#include "Core/HighScoreManager.h"
#include "Core/Profile.h"
#include "OnlineTypes.h"
#include "Seasonal/WinterSave.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Online {

using RecordsBucketKey = std::pair<uint8_t, uint32_t>;
using RecordsBucketMap = std::map<RecordsBucketKey, std::vector<ScoreEntry>>;

struct LocalSyncState {
  static constexpr uint16_t kSchemaVersion = 1;

  std::string userId;
  std::string deviceId;
  int64_t lastSyncUnixMs = 0;

  uint64_t recordsClearGen = 0;
  int64_t recordsClearUpdatedMs = 0;

  bool initialStatsSeeded = false;
  Statistics lastSyncedStats{};

  bool hasLastObservedSettings = false;
  Settings lastObservedSettings{};
  std::unordered_map<std::string, int64_t> settingsFieldTimestamps;
  int64_t playerBindingsTimestamp = 0;

  std::unordered_map<std::string, SyncSlotMeta> slots;
  std::vector<std::string> dirtySlots;
  std::vector<SyncEventRecord> outboxEvents;
  std::vector<std::string> acknowledgedEventIds;
  int64_t lastEventsCursorMs = 0;
};

struct RemoteStatsSummary {
  size_t eventCount = 0;
  int runs = 0;
  int lines = 0;
  int pieces = 0;
  int quads = 0;
  int spins = 0;
  int perfects = 0;
  int combo = 0;
  int sprints = 0;
  int wins = 0;
  int doubles = 0;
  int triples = 0;
  int tSpinDoubles = 0;
  int holds = 0;
  int drops = 0;
  int flips180 = 0;
  int garbageCanceled = 0;
  int64_t timeMs = 0;
  std::array<uint64_t, 2> unlockedBits{};
  uint64_t recordsClearGen = 0;
};

struct MergedProfileResult {
  Profile profile;
  std::vector<uint8_t> bytes;
  std::unordered_map<std::string, int64_t> fieldTimestamps;
  int64_t bindingsTimestamp = 0;
};

struct MergedRecordsResult {
  RecordsBucketMap buckets;
  std::vector<uint8_t> bytes;
  uint64_t clearGen = 0;
  int64_t clearUpdatedMs = 0;
};

struct MergedWinterResult {
  Seasonal::WinterSaveData data;
  Seasonal::WinterSyncState sync;
  std::vector<uint8_t> bytes;
};

struct ReplaySummaryInfo {
  GameMode mode = GameMode::Sprint;
  int targetLines = 40;
  int finalScore = 0;
  int finalLines = 0;
  int elapsedMs = 0;
  uint32_t totalTicks = 0;
};

class SaveMerge {
public:
  // Stable device UUIDv4 generator.
  [[nodiscard]] static std::string GenerateUuidV4String();

  // sync-state.tsav persistence.
  [[nodiscard]] static LocalSyncState
  LoadLocalSyncState(const std::filesystem::path &saveDir);
  [[nodiscard]] static bool
  SaveLocalSyncState(const std::filesystem::path &saveDir,
                     const LocalSyncState &state);

  // In-memory TSAV framing helpers (matching BinarySave frame CRC32).
  [[nodiscard]] static std::vector<uint8_t>
  BuildTsavPacket(BinarySave::SaveKind kind, std::span<const uint8_t> payload,
                  uint64_t savedUnixMs = 0);
  [[nodiscard]] static std::optional<BinarySave::SavePacket>
  ParseTsavPacket(std::span<const uint8_t> bytes,
                  BinarySave::SaveKind expectedKind, uint32_t maxPayloadBytes);

  // Profile serialization, binding validation & merge.
  [[nodiscard]] static bool
  ValidatePlayerBindings(const std::array<Bindings, 2> &players);
  [[nodiscard]] static std::vector<uint8_t>
  SerializeProfileBytes(const Profile &profile, uint64_t savedUnixMs = 0);
  [[nodiscard]] static bool
  ParseProfileBytes(std::span<const uint8_t> bytes, Profile &outProfile,
                    uint64_t *outSavedUnixMs = nullptr);

  static void ObserveSettingsChanges(const Settings &current,
                                     LocalSyncState &state, int64_t nowUnixMs);
  [[nodiscard]] static SyncEventRecord
  BuildSettingsLwwEvent(const LocalSyncState &state, std::string_view eventId,
                        int64_t nowUnixMs);
  [[nodiscard]] static SyncEventRecord
  MakeStatsDeltaEvent(const Statistics &delta, std::string_view eventId,
                      int64_t nowUnixMs);
  [[nodiscard]] static std::optional<MergedProfileResult>
  MergeProfile(const Profile &localProfile, const LocalSyncState &localState,
               std::span<const uint8_t> remoteProfileBytes,
               const std::vector<SyncEventRecord> &remoteEvents,
               const RemoteStatsSummary *remoteSummary = nullptr);

  // Records serialization & merge.
  [[nodiscard]] static bool
  ParseRecordsBytes(std::span<const uint8_t> bytes,
                    RecordsBucketMap &outBuckets,
                    uint64_t *outSavedUnixMs = nullptr);
  [[nodiscard]] static std::vector<uint8_t>
  SerializeRecordsBytes(const RecordsBucketMap &buckets,
                        uint64_t savedUnixMs = 0);
  [[nodiscard]] static std::optional<MergedRecordsResult>
  MergeRecords(std::span<const uint8_t> localRecordsBytes,
               uint64_t localClearGen, int64_t localClearTs,
               std::span<const uint8_t> remoteRecordsBytes,
               uint64_t remoteClearGen, int64_t remoteClearTs);

  // Winter serialization, event generation & merge.
  [[nodiscard]] static std::vector<uint8_t>
  SerializeWinterBytes(const Seasonal::WinterSaveData &data,
                       uint64_t savedUnixMs = 0);
  [[nodiscard]] static bool
  ParseWinterBytes(std::span<const uint8_t> bytes,
                   Seasonal::WinterSaveData &outData,
                   uint64_t *outSavedUnixMs = nullptr);
  [[nodiscard]] static std::vector<SyncEventRecord>
  BuildWinterEvents(const Seasonal::WinterSaveData &data,
                    const Seasonal::WinterSyncState &sync, int64_t nowUnixMs);
  [[nodiscard]] static std::optional<MergedWinterResult>
  MergeWinter(const Seasonal::WinterSaveData &localData,
              const Seasonal::WinterSyncState &localSync,
              std::span<const uint8_t> remoteWinterBytes,
              const std::vector<SyncEventRecord> &remoteEvents,
              const Seasonal::WinterSyncState *remoteSyncOverride = nullptr,
              int64_t nowUnixMs = 0);

  // Run checkpoint inspection & conflict detection (never auto-overwrites).
  [[nodiscard]] static bool
  ParseCheckpointSummary(std::span<const uint8_t> bytes,
                         SyncCheckpointSummary &outSummary);
  [[nodiscard]] static std::optional<SyncConflict>
  DetectCheckpointConflict(std::string_view slotKey,
                           std::span<const uint8_t> localBytes,
                           uint64_t lastSyncedRevision,
                           uint64_t remoteRevision,
                           std::string_view remoteSha256,
                           std::span<const uint8_t> remoteBytes);

  // Personal-best replay inspection & merge.
  [[nodiscard]] static bool
  ParseReplaySummary(std::span<const uint8_t> bytes,
                     ReplaySummaryInfo &outSummary);
  [[nodiscard]] static std::optional<std::vector<uint8_t>>
  MergeBestReplay(std::span<const uint8_t> localReplayBytes,
                  std::span<const uint8_t> remoteReplayBytes, bool isSprint);
};

} // namespace Online
