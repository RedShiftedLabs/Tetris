#include "SyncEngine.h"
#include "PlatformCrypto.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Online {

namespace {

using SteadyClock = std::chrono::steady_clock;

struct SlotDescriptor {
  std::string slotKey;
  std::string filename;
  BinarySave::SaveKind kind = BinarySave::SaveKind::Profile;
  uint32_t maxPayloadBytes = 32 * 1024;
  bool rotateBackup = false;
};

std::optional<SlotDescriptor> DescribeSlot(std::string_view slotKey) {
  if (slotKey == "profile") {
    return SlotDescriptor{"profile", "profile.tsav",
                          BinarySave::SaveKind::Profile, 32u * 1024u, true};
  }
  if (slotKey == "records") {
    return SlotDescriptor{"records", "records.tsav",
                          BinarySave::SaveKind::Records, 512u * 1024u, true};
  }
  if (slotKey == "winter") {
    return SlotDescriptor{"winter", "winter.tsav",
                          BinarySave::SaveKind::Seasonal, 256u * 1024u, true};
  }
  if (slotKey == "run-marathon" || slotKey == "run-sprint" ||
      slotKey == "run-ultra" || slotKey == "run-zen" ||
      slotKey == "run-daily") {
    return SlotDescriptor{std::string(slotKey), std::string(slotKey) + ".tsav",
                          BinarySave::SaveKind::RunCheckpoint, 8u * 1024u,
                          false};
  }
  if (slotKey.starts_with("replay-best-") && slotKey.size() > 12 &&
      slotKey.size() <= 44) {
    for (size_t i = 12; i < slotKey.size(); ++i) {
      const char c = slotKey[i];
      const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                      c == '-';
      if (!ok) {
        return std::nullopt;
      }
    }
    return SlotDescriptor{std::string(slotKey), std::string(slotKey) + ".tsav",
                          BinarySave::SaveKind::Replay, 2u * 1024u * 1024u,
                          false};
  }
  return std::nullopt;
}

std::string RunSlotKeyForMode(GameMode mode) {
  switch (mode) {
  case GameMode::Marathon:
    return "run-marathon";
  case GameMode::Sprint:
    return "run-sprint";
  case GameMode::Ultra:
    return "run-ultra";
  case GameMode::Zen:
    return "run-zen";
  case GameMode::Daily:
    return "run-daily";
  default:
    return {};
  }
}

std::optional<std::vector<uint8_t>>
ReadRawFileBytes(const std::filesystem::path &path) {
  if (path.empty()) {
    return std::nullopt;
  }
  std::error_code ec;
  if (!std::filesystem::exists(path, ec) || ec) {
    return std::nullopt;
  }
  const uint64_t size = std::filesystem::file_size(path, ec);
  if (ec || size > 4u * 1024u * 1024u) {
    return std::nullopt;
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return std::nullopt;
  }
  std::vector<uint8_t> buf(static_cast<size_t>(size));
  if (size > 0 && !in.read(reinterpret_cast<char *>(buf.data()),
                           static_cast<std::streamsize>(size))) {
    return std::nullopt;
  }
  return buf;
}

std::string SanitizeEventId(std::string raw) {
  std::string out;
  out.reserve(raw.size());
  for (unsigned char c : raw) {
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '.' || c == '_' ||
                    c == ':' || c == '-';
    if (ok) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('_');
    }
    if (out.size() >= 128) {
      break;
    }
  }
  if (out.empty()) {
    out = "evt";
  }
  return out;
}

OnlineNotice NoticeFromResponse(const HttpResponse &resp,
                                std::string fallbackCode = "sync_failed") {
  OnlineNotice n;
  n.statusCode = resp.statusCode;
  n.errorCode =
      !resp.errorCode.empty() ? resp.errorCode : std::move(fallbackCode);
  n.message = resp.errorMessage;
  n.retryAfterSec = resp.retryAfterSec;
  return n;
}

std::optional<SyncSlotMeta> ParseSlotMetaJson(const nlohmann::json &j) {
  if (!j.is_object() || !j.contains("slot_key") ||
      !j["slot_key"].is_string() || !j.contains("revision") ||
      !j["revision"].is_number_unsigned() || !j.contains("sha256") ||
      !j["sha256"].is_string()) {
    return std::nullopt;
  }
  SyncSlotMeta m;
  m.slotKey = j["slot_key"].get<std::string>();
  m.revision = j["revision"].get<uint64_t>();
  m.sha256 = j["sha256"].get<std::string>();
  if (j.contains("size_bytes") && j["size_bytes"].is_number_unsigned()) {
    m.sizeBytes = j["size_bytes"].get<uint64_t>();
  }
  if (j.contains("updated_at") && j["updated_at"].is_number_integer()) {
    m.updatedAtMs = j["updated_at"].get<int64_t>();
  }
  if (j.contains("updated_device_id") &&
      j["updated_device_id"].is_string()) {
    m.updatedDeviceId = j["updated_device_id"].get<std::string>();
  }
  return m;
}

std::optional<RemoteStatsSummary>
ParseStatsSummaryJson(const nlohmann::json &j) {
  if (!j.is_object()) {
    return std::nullopt;
  }
  RemoteStatsSummary s;
  if (j.contains("event_count") && j["event_count"].is_number_unsigned()) {
    s.eventCount = j["event_count"].get<size_t>();
  }
  auto readInt = [&](const char *k, int &out) {
    if (j.contains(k) && j[k].is_number_integer()) {
      out = static_cast<int>(
          std::clamp<int64_t>(j[k].get<int64_t>(), 0, 1000000000LL));
    }
  };
  readInt("runs", s.runs);
  readInt("lines", s.lines);
  readInt("pieces", s.pieces);
  readInt("quads", s.quads);
  readInt("spins", s.spins);
  readInt("perfects", s.perfects);
  readInt("combo", s.combo);
  readInt("sprints", s.sprints);
  readInt("wins", s.wins);
  readInt("doubles", s.doubles);
  readInt("triples", s.triples);
  readInt("tSpinDoubles", s.tSpinDoubles);
  readInt("holds", s.holds);
  readInt("drops", s.drops);
  readInt("flips180", s.flips180);
  readInt("garbageCanceled", s.garbageCanceled);
  if (j.contains("timeMs") && j["timeMs"].is_number_integer()) {
    s.timeMs = std::max<int64_t>(0, j["timeMs"].get<int64_t>());
  }
  if (j.contains("records_clear_gen") &&
      j["records_clear_gen"].is_number_unsigned()) {
    s.recordsClearGen = j["records_clear_gen"].get<uint64_t>();
  }
  if (j.contains("unlockedBits") && j["unlockedBits"].is_array() &&
      j["unlockedBits"].size() == 2) {
    for (size_t idx = 0; idx < 2; ++idx) {
      const auto &el = j["unlockedBits"][idx];
      if (el.is_number_unsigned()) {
        s.unlockedBits[idx] = el.get<uint64_t>();
      } else if (el.is_string()) {
        const std::string str = el.get<std::string>();
        try {
          size_t parsedLen = 0;
          const int base =
              (str.rfind("0x", 0) == 0 || str.rfind("0X", 0) == 0) ? 16 : 10;
          const uint64_t val = std::stoull(str, &parsedLen, base);
          if (parsedLen == str.size()) {
            s.unlockedBits[idx] = val;
          }
        } catch (...) {
        }
      }
    }
  }
  return s;
}

} // namespace

struct SyncEngine::Impl {
  HttpClient &http;
  AuthService &auth;
  OnlineConfig config;
  std::filesystem::path saveDir;
  Options options;
  std::shared_ptr<std::atomic<bool>> alive =
      std::make_shared<std::atomic<bool>>(true);

  LocalSyncState state;
  SlotAppliedCallback slotAppliedCb;
  StatusObserverFn statusObserver;

  bool syncInFlight = false;
  bool resyncRequested = false;
  bool debouncePending = false;
  SteadyClock::time_point debounceDueAt{};
  uint64_t activeCycleId = 0;
  uint64_t eventSeq = 0;

  SyncStatusSummary status;
  std::vector<SyncConflict> pendingConflicts;
  std::vector<SyncCompleteFn> cycleWaiters;

  // Active cycle transient state (strictly accessed on main thread).
  struct CycleContext {
    uint64_t cycleId = 0;
    std::string accessToken;
    bool refreshedAfter401 = false;
    CloudManifest manifest;
    std::unordered_map<std::string, SyncSlotMeta> cloudSlots;
    std::vector<SyncEventRecord> remoteEvents;
    std::optional<RemoteStatsSummary> remoteSummary;
    int64_t eventsSinceCursor = 0;
    std::vector<std::string> slotsQueue;
    size_t slotIndex = 0;
    int conflictRetryCount = 0;
  };
  std::unique_ptr<CycleContext> cycle;

  Impl(HttpClient &httpRef, AuthService &authRef, OnlineConfig cfg,
       std::filesystem::path dir, Options opts)
      : http(httpRef), auth(authRef), config(std::move(cfg)),
        saveDir(std::move(dir)), options(opts) {
    state = SaveMerge::LoadLocalSyncState(saveDir);
    if (state.deviceId.empty()) {
      state.deviceId = SaveMerge::GenerateUuidV4String();
    }
    status.lastSyncUnixMs = state.lastSyncUnixMs;
    status.pendingOutboxCount = state.outboxEvents.size();
    status.pendingUploadCount = state.dirtySlots.size();
  }

  ~Impl() { Shutdown(); }

  void Shutdown() {
    alive->store(false, std::memory_order_release);
    ++activeCycleId;
    syncInFlight = false;
    resyncRequested = false;
    debouncePending = false;
    cycle.reset();
    auto waiters = std::move(cycleWaiters);
    cycleWaiters.clear();
    for (auto &w : waiters) {
      if (w) {
        w(false, OnlineNotice{0, "cancelled", "SyncEngine shut down", 0});
      }
    }
  }

  std::string BuildUrl(std::string_view path) const {
    return config.baseUrl + std::string(path);
  }

  void PersistState() {
    if (!saveDir.empty()) {
      (void)SaveMerge::SaveLocalSyncState(saveDir, state);
    }
  }

  void MarkSlotDirty(std::string_view slotKey) {
    if (std::find(state.dirtySlots.begin(), state.dirtySlots.end(), slotKey) ==
        state.dirtySlots.end()) {
      state.dirtySlots.emplace_back(slotKey);
    }
  }

  void ClearSlotDirty(std::string_view slotKey) {
    std::erase(state.dirtySlots, slotKey);
  }

  bool HasAckedOrQueuedEvent(std::string_view eventId) const {
    for (const auto &ev : state.outboxEvents) {
      if (ev.eventId == eventId) {
        return true;
      }
    }
    for (const auto &id : state.acknowledgedEventIds) {
      if (id == eventId) {
        return true;
      }
    }
    return false;
  }

  void RecordAckedEventId(const std::string &id) {
    if (std::find(state.acknowledgedEventIds.begin(),
                  state.acknowledgedEventIds.end(),
                  id) == state.acknowledgedEventIds.end()) {
      state.acknowledgedEventIds.push_back(id);
      if (state.acknowledgedEventIds.size() > 2048) {
        state.acknowledgedEventIds.erase(state.acknowledgedEventIds.begin(),
                                         state.acknowledgedEventIds.begin() +
                                             512);
      }
    }
  }

  void UpdateStatus(SyncPhase phase,
                    std::optional<OnlineNotice> notice = std::nullopt) {
    status.phase = phase;
    status.syncing = syncInFlight;
    status.lastSyncUnixMs = state.lastSyncUnixMs;
    status.pendingOutboxCount = state.outboxEvents.size();
    status.pendingUploadCount = state.dirtySlots.size();
    status.conflictCount = pendingConflicts.size();
    if (notice) {
      status.lastNotice = std::move(notice);
    } else if (phase == SyncPhase::Synced || phase == SyncPhase::Idle) {
      status.lastNotice.reset();
    }
    if (statusObserver) {
      statusObserver(status);
    }
  }

  void FinishCycle(bool ok, OnlineNotice notice) {
    syncInFlight = false;
    cycle.reset();
    if (ok) {
      state.lastSyncUnixMs = CurrentUnixMs();
      PersistState();
      UpdateStatus(pendingConflicts.empty() ? SyncPhase::Synced
                                            : SyncPhase::Conflict);
    } else if (notice.IsQuotaShed()) {
      PersistState();
      UpdateStatus(SyncPhase::QuotaShed, notice);
    } else if (notice.statusCode == 0) {
      PersistState();
      UpdateStatus(SyncPhase::Offline, notice);
    } else {
      PersistState();
      UpdateStatus(SyncPhase::Error, notice);
    }

    auto waiters = std::move(cycleWaiters);
    cycleWaiters.clear();
    for (auto &w : waiters) {
      if (w) {
        w(ok, notice);
      }
    }

    if (resyncRequested && !notice.IsQuotaShed()) {
      resyncRequested = false;
      StartSyncCycle();
    }
  }

  void ScheduleDebouncedSync() {
    if (!config.IsConfigured() || !auth.IsAuthenticated()) {
      return;
    }
    if (!debouncePending) {
      debouncePending = true;
      debounceDueAt = SteadyClock::now() +
                      std::chrono::milliseconds(std::max(0, options.debounceMs));
    }
  }

  void EnqueueOutboxEvent(SyncEventRecord ev) {
    ev.eventId = SanitizeEventId(std::move(ev.eventId));
    if (HasAckedOrQueuedEvent(ev.eventId)) {
      return;
    }
    if (state.outboxEvents.size() >= 2048) {
      state.outboxEvents.erase(state.outboxEvents.begin());
    }
    state.outboxEvents.push_back(std::move(ev));
  }

  void CollectLocalDerivedEvents() {
    const int64_t nowMs = CurrentUnixMs();
    if (saveDir.empty()) {
      return;
    }

    // 1. Ensure pre-online Profile stats are seeded once if non-zero.
    if (!state.initialStatsSeeded) {
      const auto profBytes = ReadRawFileBytes(saveDir / "profile.tsav");
      Profile p;
      if (profBytes && SaveMerge::ParseProfileBytes(*profBytes, p)) {
        const auto &t = p.stats;
        if (t.runs > 0 || t.lines > 0 || t.pieces > 0 || t.combo > 0 ||
            t.unlockedBits[0] != 0 || t.unlockedBits[1] != 0) {
          // Only seed stats not already covered by unsent outbox events.
          Statistics covered{};
          for (const auto &ev : state.outboxEvents) {
            if (ev.kind == "stats_delta") {
              const auto j = nlohmann::json::parse(ev.payloadJson, nullptr, false);
              if (j.is_object()) {
                covered.runs += j.value("runs", 0);
                covered.lines += j.value("lines", 0);
                covered.pieces += j.value("pieces", 0);
                covered.quads += j.value("quads", 0);
                covered.spins += j.value("spins", 0);
                covered.perfects += j.value("perfects", 0);
                covered.combo = std::max(covered.combo, j.value("combo", 0));
                covered.sprints += j.value("sprints", 0);
                covered.wins += j.value("wins", 0);
                covered.doubles += j.value("doubles", 0);
                covered.triples += j.value("triples", 0);
                covered.tSpinDoubles += j.value("tSpinDoubles", 0);
                covered.holds += j.value("holds", 0);
                covered.drops += j.value("drops", 0);
                covered.flips180 += j.value("flips180", 0);
                covered.garbageCanceled += j.value("garbageCanceled", 0);
                covered.timeMs += j.value("timeMs", int64_t{0});
              }
            }
          }
          Statistics delta{};
          delta.runs = std::max(0, t.runs - covered.runs);
          delta.lines = std::max(0, t.lines - covered.lines);
          delta.pieces = std::max(0, t.pieces - covered.pieces);
          delta.quads = std::max(0, t.quads - covered.quads);
          delta.spins = std::max(0, t.spins - covered.spins);
          delta.perfects = std::max(0, t.perfects - covered.perfects);
          delta.combo = std::max(0, t.combo);
          delta.sprints = std::max(0, t.sprints - covered.sprints);
          delta.wins = std::max(0, t.wins - covered.wins);
          delta.doubles = std::max(0, t.doubles - covered.doubles);
          delta.triples = std::max(0, t.triples - covered.triples);
          delta.tSpinDoubles =
              std::max(0, t.tSpinDoubles - covered.tSpinDoubles);
          delta.holds = std::max(0, t.holds - covered.holds);
          delta.drops = std::max(0, t.drops - covered.drops);
          delta.flips180 = std::max(0, t.flips180 - covered.flips180);
          delta.garbageCanceled =
              std::max(0, t.garbageCanceled - covered.garbageCanceled);
          delta.timeMs = std::max<int64_t>(0, t.timeMs - covered.timeMs);
          delta.unlockedBits = t.unlockedBits;
          if (delta.runs > 0 || delta.lines > 0 || delta.pieces > 0 ||
              delta.combo > 0 || delta.unlockedBits[0] != 0 ||
              delta.unlockedBits[1] != 0) {
            EnqueueOutboxEvent(SaveMerge::MakeStatsDeltaEvent(
                delta, "seed_" + state.deviceId, nowMs));
          }
        }
      }
      state.initialStatsSeeded = true;
    }

    // 2. Collect winter_entity / winter_tombstone events from winter-sync.tsav.
    Seasonal::WinterSaveData winterData{};
    Seasonal::WinterSyncState winterSync{};
    const bool hasWinter =
        Seasonal::WinterSave::LoadWithSync(saveDir, winterData, winterSync);
    const bool hasWinterSync =
        hasWinter || Seasonal::WinterSave::LoadSyncState(saveDir, winterSync);
    if (hasWinterSync) {
      auto wEvents = SaveMerge::BuildWinterEvents(winterData, winterSync, nowMs);
      for (auto &we : wEvents) {
        EnqueueOutboxEvent(std::move(we));
      }
    }
  }

  struct LocalReadResult {
    std::vector<uint8_t> bytes;
    std::string sha256;
    bool exists = false;
    bool corrupt = false;
    bool recoveredFromBackup = false;
  };

  LocalReadResult ReadLocalSlotWithRecovery(const SlotDescriptor &desc) {
    LocalReadResult res;
    if (saveDir.empty()) {
      return res;
    }
    const auto primary = saveDir / desc.filename;
    std::error_code ec;
    const bool primaryOnDisk = std::filesystem::exists(primary, ec) && !ec;
    if (primaryOnDisk) {
      if (auto raw = ReadRawFileBytes(primary)) {
        if (SaveMerge::ParseTsavPacket(*raw, desc.kind, desc.maxPayloadBytes)) {
          res.sha256 = Platform::Sha256Hex(*raw);
          res.bytes = std::move(*raw);
          res.exists = true;
          return res;
        }
      }
    }

    // Primary missing or corrupt: try .bak recovery if supported for this slot.
    if (desc.rotateBackup) {
      const auto bak = BinarySave::BackupPath(primary);
      if (auto rawBak = ReadRawFileBytes(bak)) {
        if (SaveMerge::ParseTsavPacket(*rawBak, desc.kind,
                                       desc.maxPayloadBytes)) {
          // Restore primary file atomically from valid .bak!
          if (BinarySave::WriteRawPacket(primary, desc.kind, *rawBak,
                                         desc.maxPayloadBytes, false)) {
            if (auto restored = ReadRawFileBytes(primary)) {
              res.sha256 = Platform::Sha256Hex(*restored);
              res.bytes = std::move(*restored);
              res.exists = true;
              res.recoveredFromBackup = true;
              if (slotAppliedCb) {
                slotAppliedCb(desc.slotKey);
              }
              return res;
            }
          }
          res.sha256 = Platform::Sha256Hex(*rawBak);
          res.bytes = std::move(*rawBak);
          res.exists = true;
          res.recoveredFromBackup = true;
          return res;
        }
      }
    }

    if (primaryOnDisk) {
      res.corrupt = true;
    }
    return res;
  }

  bool WriteLocalSlotBytes(const SlotDescriptor &desc,
                           std::span<const uint8_t> tsavBytes) {
    if (saveDir.empty()) {
      return false;
    }
    if (!SaveMerge::ParseTsavPacket(tsavBytes, desc.kind,
                                    desc.maxPayloadBytes)) {
      return false;
    }
    return BinarySave::WriteRawPacket(saveDir / desc.filename, desc.kind,
                                      tsavBytes, desc.maxPayloadBytes,
                                      desc.rotateBackup);
  }

  void StartSyncCycle() {
    if (syncInFlight) {
      resyncRequested = true;
      return;
    }
    if (!config.IsConfigured() || !auth.IsAuthenticated() || saveDir.empty()) {
      return;
    }

    debouncePending = false;
    syncInFlight = true;
    const uint64_t cid = ++activeCycleId;
    cycle = std::make_unique<CycleContext>();
    cycle->cycleId = cid;

    if (const auto user = auth.CurrentUser()) {
      if (!state.userId.empty() && state.userId != user->id) {
        // Switched account: clear cloud slot tracking for the new account.
        state.slots.clear();
        state.lastSyncUnixMs = 0;
        state.lastEventsCursorMs = 0;
        state.acknowledgedEventIds.clear();
      }
      state.userId = user->id;
    }

    CollectLocalDerivedEvents();
    PersistState();
    UpdateStatus(SyncPhase::Syncing);

    auto aliveTok = alive;
    auth.EnsureValidToken(
        [this, aliveTok, cid](bool ok, const std::string &token,
                              OnlineNotice notice) {
          if (!aliveTok->load(std::memory_order_acquire) || !cycle ||
              cycle->cycleId != cid) {
            return;
          }
          if (!ok || token.empty()) {
            FinishCycle(false, std::move(notice));
            return;
          }
          cycle->accessToken = token;
          FlushNextOutboxBatch(cid);
        });
  }

  void HandleAuthOrRetry(uint64_t cid, std::function<void()> retryFn,
                         const HttpResponse &resp) {
    if (resp.statusCode == 401 && cycle && !cycle->refreshedAfter401) {
      cycle->refreshedAfter401 = true;
      auto aliveTok = alive;
      auth.EnsureValidToken(
          [this, aliveTok, cid, retry = std::move(retryFn)](
              bool ok, const std::string &token, OnlineNotice notice) {
            if (!aliveTok->load(std::memory_order_acquire) || !cycle ||
                cycle->cycleId != cid) {
              return;
            }
            if (!ok || token.empty()) {
              FinishCycle(false, std::move(notice));
              return;
            }
            cycle->accessToken = token;
            retry();
          },
          true);
      return;
    }
    FinishCycle(false, NoticeFromResponse(resp));
  }

  void FlushNextOutboxBatch(uint64_t cid) {
    if (!cycle || cycle->cycleId != cid) {
      return;
    }
    if (state.outboxEvents.empty()) {
      FetchManifest(cid);
      return;
    }

    const size_t batchSize = std::min<size_t>(
        state.outboxEvents.size(),
        static_cast<size_t>(std::max(1, options.maxEventsPerBatch)));

    nlohmann::json eventsArr = nlohmann::json::array();
    std::vector<std::string> batchIds;
    batchIds.reserve(batchSize);

    for (size_t i = 0; i < batchSize; ++i) {
      const auto &ev = state.outboxEvents[i];
      auto parsedPayload = nlohmann::json::parse(ev.payloadJson, nullptr, false);
      if (!parsedPayload.is_object()) {
        parsedPayload = nlohmann::json::object();
      }
      eventsArr.push_back({
          {"event_id", ev.eventId},
          {"kind", ev.kind},
          {"payload", std::move(parsedPayload)},
      });
      batchIds.push_back(ev.eventId);
    }

    HttpRequest req;
    req.method = HttpMethod::Post;
    req.url = BuildUrl("/sync/events");
    req.headers = {
        "Authorization: Bearer " + cycle->accessToken,
        "Content-Type: application/json",
        "Accept: application/json",
    };
    req.body = nlohmann::json({{"events", std::move(eventsArr)}}).dump();

    auto aliveTok = alive;
    http.Enqueue(std::move(req), [this, aliveTok, cid, batchIds](
                                     HttpResponse resp) {
      if (!aliveTok->load(std::memory_order_acquire) || !cycle ||
          cycle->cycleId != cid) {
        return;
      }
      if (!resp.Is2xx()) {
        if (resp.statusCode == 401) {
          HandleAuthOrRetry(cid, [this, cid]() { FlushNextOutboxBatch(cid); },
                            resp);
          return;
        }
        FinishCycle(false, NoticeFromResponse(resp, "events_upload_failed"));
        return;
      }

      std::unordered_set<std::string> sentSet(batchIds.begin(), batchIds.end());
      std::erase_if(state.outboxEvents, [&](const SyncEventRecord &ev) {
        return sentSet.contains(ev.eventId);
      });
      for (const auto &id : batchIds) {
        RecordAckedEventId(id);
      }

      const auto j = nlohmann::json::parse(resp.body, nullptr, false);
      if (j.is_object() && j.contains("summary")) {
        if (auto sum = ParseStatsSummaryJson(j["summary"])) {
          cycle->remoteSummary = *sum;
          if (sum->recordsClearGen > state.recordsClearGen) {
            state.recordsClearGen = sum->recordsClearGen;
          }
        }
      }

      PersistState();
      FlushNextOutboxBatch(cid);
    });
  }

  void FetchManifest(uint64_t cid) {
    if (!cycle || cycle->cycleId != cid) {
      return;
    }

    HttpRequest req;
    req.method = HttpMethod::Get;
    req.url = BuildUrl("/sync/manifest");
    req.headers = {
        "Authorization: Bearer " + cycle->accessToken,
        "Accept: application/json",
    };

    auto aliveTok = alive;
    http.Enqueue(std::move(req), [this, aliveTok, cid](HttpResponse resp) {
      if (!aliveTok->load(std::memory_order_acquire) || !cycle ||
          cycle->cycleId != cid) {
        return;
      }
      if (!resp.Is2xx()) {
        if (resp.statusCode == 401) {
          HandleAuthOrRetry(cid, [this, cid]() { FetchManifest(cid); }, resp);
          return;
        }
        FinishCycle(false, NoticeFromResponse(resp, "manifest_failed"));
        return;
      }

      const auto j = nlohmann::json::parse(resp.body, nullptr, false);
      if (!j.is_object() || !j.contains("slots") || !j["slots"].is_array()) {
        FinishCycle(false, OnlineNotice{resp.statusCode, "invalid_json",
                                        "Malformed /sync/manifest response", 0});
        return;
      }

      cycle->manifest = CloudManifest{};
      cycle->cloudSlots.clear();
      for (const auto &sj : j["slots"]) {
        if (auto meta = ParseSlotMetaJson(sj)) {
          cycle->cloudSlots[meta->slotKey] = *meta;
          cycle->manifest.slots.push_back(std::move(*meta));
        }
      }
      if (j.contains("used_bytes") && j["used_bytes"].is_number_unsigned()) {
        cycle->manifest.usedBytes = j["used_bytes"].get<uint64_t>();
      }
      if (j.contains("max_bytes") && j["max_bytes"].is_number_unsigned()) {
        cycle->manifest.maxBytes = j["max_bytes"].get<uint64_t>();
      }
      if (j.contains("events_cursor") &&
          j["events_cursor"].is_number_integer()) {
        cycle->manifest.eventsCursorMs = j["events_cursor"].get<int64_t>();
      }

      cycle->eventsSinceCursor = 0;
      cycle->remoteEvents.clear();
      FetchEventsPage(cid);
    });
  }

  void FetchEventsPage(uint64_t cid) {
    if (!cycle || cycle->cycleId != cid) {
      return;
    }

    HttpRequest req;
    req.method = HttpMethod::Get;
    req.url = BuildUrl("/sync/events?since=" +
                       std::to_string(cycle->eventsSinceCursor) + "&limit=200");
    req.headers = {
        "Authorization: Bearer " + cycle->accessToken,
        "Accept: application/json",
    };

    auto aliveTok = alive;
    http.Enqueue(std::move(req), [this, aliveTok, cid](HttpResponse resp) {
      if (!aliveTok->load(std::memory_order_acquire) || !cycle ||
          cycle->cycleId != cid) {
        return;
      }
      if (!resp.Is2xx()) {
        if (resp.statusCode == 401) {
          HandleAuthOrRetry(cid, [this, cid]() { FetchEventsPage(cid); }, resp);
          return;
        }
        FinishCycle(false, NoticeFromResponse(resp, "events_fetch_failed"));
        return;
      }

      const auto j = nlohmann::json::parse(resp.body, nullptr, false);
      if (!j.is_object() || !j.contains("events") || !j["events"].is_array()) {
        FinishCycle(false, OnlineNotice{resp.statusCode, "invalid_json",
                                        "Malformed /sync/events response", 0});
        return;
      }

      if (j.contains("summary")) {
        if (auto sum = ParseStatsSummaryJson(j["summary"])) {
          cycle->remoteSummary = *sum;
        }
      }

      std::unordered_set<std::string> existingIds;
      existingIds.reserve(cycle->remoteEvents.size());
      for (const auto &ev : cycle->remoteEvents) {
        existingIds.insert(ev.eventId);
      }

      size_t rawPageCount = j["events"].size();
      size_t added = 0;
      int64_t maxSeenTs = cycle->eventsSinceCursor;

      for (const auto &ej : j["events"]) {
        if (!ej.is_object() || !ej.contains("event_id") ||
            !ej["event_id"].is_string() || !ej.contains("kind") ||
            !ej["kind"].is_string()) {
          continue;
        }
        SyncEventRecord ev;
        ev.eventId = ej["event_id"].get<std::string>();
        ev.kind = ej["kind"].get<std::string>();
        ev.createdAtMs = ej.value("created_at", int64_t{0});
        maxSeenTs = std::max(maxSeenTs, ev.createdAtMs);
        if (ej.contains("payload") && ej["payload"].is_object()) {
          ev.payloadJson = ej["payload"].dump();
        } else {
          ev.payloadJson = "{}";
        }
        if (existingIds.insert(ev.eventId).second) {
          cycle->remoteEvents.push_back(std::move(ev));
          ++added;
        }
      }

      if (rawPageCount >= 200 && added > 0) {
        cycle->eventsSinceCursor = maxSeenTs;
        FetchEventsPage(cid);
        return;
      }

      BuildSlotQueueAndProcess(cid);
    });
  }

  void BuildSlotQueueAndProcess(uint64_t cid) {
    if (!cycle || cycle->cycleId != cid) {
      return;
    }
    std::vector<std::string> ordered = {
        "profile",    "records",   "winter",    "run-marathon",
        "run-sprint", "run-ultra", "run-zen", "run-daily",
    };
    std::unordered_set<std::string> seen(ordered.begin(), ordered.end());

    // Add any replay-best-* files on local disk.
    if (!saveDir.empty()) {
      std::error_code ec;
      for (const auto &entry :
           std::filesystem::directory_iterator(saveDir, ec)) {
        if (ec || !entry.is_regular_file()) {
          continue;
        }
        const std::string fname = entry.path().filename().string();
        if (fname.starts_with("replay-best-") && fname.ends_with(".tsav")) {
          const std::string key = fname.substr(0, fname.size() - 5);
          if (DescribeSlot(key) && seen.insert(key).second) {
            ordered.push_back(key);
          }
        }
      }
    }

    // Add any replay-best-* or other valid slots present in cloud manifest.
    for (const auto &meta : cycle->manifest.slots) {
      if (DescribeSlot(meta.slotKey) && seen.insert(meta.slotKey).second) {
        ordered.push_back(meta.slotKey);
      }
    }

    cycle->slotsQueue = std::move(ordered);
    cycle->slotIndex = 0;
    ProcessNextSlot(cid);
  }

  void AdvanceToNextSlot(uint64_t cid) {
    if (!cycle || cycle->cycleId != cid) {
      return;
    }
    ++cycle->slotIndex;
    cycle->conflictRetryCount = 0;
    ProcessNextSlot(cid);
  }

  void ProcessNextSlot(uint64_t cid) {
    if (!cycle || cycle->cycleId != cid) {
      return;
    }
    while (cycle->slotIndex < cycle->slotsQueue.size()) {
      const std::string &slotKey = cycle->slotsQueue[cycle->slotIndex];
      const auto descOpt = DescribeSlot(slotKey);
      if (!descOpt) {
        ++cycle->slotIndex;
        continue;
      }
      const SlotDescriptor desc = *descOpt;
      const LocalReadResult local = ReadLocalSlotWithRecovery(desc);

      const auto cloudIt = cycle->cloudSlots.find(slotKey);
      const bool hasCloud = (cloudIt != cycle->cloudSlots.end());
      const SyncSlotMeta cloudMeta =
          hasCloud ? cloudIt->second : SyncSlotMeta{};

      const auto syncedIt = state.slots.find(slotKey);
      const bool hasSynced = (syncedIt != state.slots.end());
      const uint64_t lastRev = hasSynced ? syncedIt->second.revision : 0;
      const std::string lastSha =
          hasSynced ? syncedIt->second.sha256 : std::string{};

      // Nothing locally and nothing in cloud -> skip.
      if (!local.exists && !hasCloud) {
        ClearSlotDirty(slotKey);
        ++cycle->slotIndex;
        continue;
      }

      // Unchanged SHA-256 & revision -> skip network transfer completely!
      if (local.exists && hasCloud && local.sha256 == cloudMeta.sha256 &&
          cloudMeta.revision == lastRev) {
        state.slots[slotKey] = cloudMeta;
        ClearSlotDirty(slotKey);
        ++cycle->slotIndex;
        continue;
      }

      // Cloud has a slot, local is missing/corrupt or locally unmodified -> download.
      const bool localUnmodified =
          !local.exists || local.corrupt ||
          (hasSynced && local.sha256 == lastSha);
      if (hasCloud && localUnmodified &&
          (!local.exists || local.corrupt || cloudMeta.revision > lastRev)) {
        DownloadAndApplySlot(cid, desc, local, cloudMeta, false);
        return;
      }

      // Only local changed (or cloud slot does not exist yet) -> conditional PUT.
      if (local.exists && (!hasCloud || cloudMeta.revision == lastRev)) {
        const uint64_t ifMatchRev = hasCloud ? cloudMeta.revision : 0;
        UploadSlot(cid, desc, local.bytes, ifMatchRev);
        return;
      }

      // Both local and cloud diverged -> download cloud version & resolve/merge.
      if (local.exists && hasCloud) {
        DownloadAndApplySlot(cid, desc, local, cloudMeta, true);
        return;
      }

      ++cycle->slotIndex;
    }

    // All slots processed!
    FinishCycle(true, OnlineNotice{200, {}, {}, 0});
  }

  void UploadSlot(uint64_t cid, const SlotDescriptor &desc,
                  std::vector<uint8_t> bytes, uint64_t ifMatchRev) {
    if (!cycle || cycle->cycleId != cid) {
      return;
    }
    HttpRequest req;
    req.method = HttpMethod::Put;
    req.url = BuildUrl("/sync/upload/" + desc.slotKey);
    req.headers = {
        "Authorization: Bearer " + cycle->accessToken,
        "Content-Type: application/octet-stream",
        "If-Match: " + std::to_string(ifMatchRev),
        "Accept: application/json",
    };
    req.body.assign(reinterpret_cast<const char *>(bytes.data()), bytes.size());

    auto aliveTok = alive;
    http.Enqueue(std::move(req), [this, aliveTok, cid, desc, ifMatchRev,
                                     uploadedBytes = std::move(bytes)](
                                     HttpResponse resp) mutable {
      if (!aliveTok->load(std::memory_order_acquire) || !cycle ||
          cycle->cycleId != cid) {
        return;
      }
      if (resp.statusCode == 401) {
        HandleAuthOrRetry(
            cid,
            [this, cid, desc, b = std::move(uploadedBytes),
             rev = ifMatchRev]() mutable {
              UploadSlot(cid, desc, std::move(b), rev);
            },
            resp);
        return;
      }

      if (resp.statusCode == 409) {
        if (cycle->conflictRetryCount >= options.maxConflictRetries) {
          FinishCycle(false, NoticeFromResponse(resp, "revision_conflict"));
          return;
        }
        ++cycle->conflictRetryCount;

        // Parse updated cloud meta from 409 response if present.
        SyncSlotMeta latestCloud{};
        const auto j = nlohmann::json::parse(resp.body, nullptr, false);
        if (j.is_object() && j.contains("current") &&
            j["current"].is_object()) {
          if (auto meta = ParseSlotMetaJson(j["current"])) {
            latestCloud = *meta;
            cycle->cloudSlots[desc.slotKey] = latestCloud;
          }
        }
        if (latestCloud.slotKey.empty()) {
          latestCloud.slotKey = desc.slotKey;
        }

        LocalReadResult local;
        local.sha256 = Platform::Sha256Hex(uploadedBytes);
        local.bytes = std::move(uploadedBytes);
        local.exists = true;
        DownloadAndApplySlot(cid, desc, std::move(local), latestCloud, true);
        return;
      }

      if (!resp.Is2xx()) {
        FinishCycle(false, NoticeFromResponse(resp, "upload_failed"));
        return;
      }

      const auto j = nlohmann::json::parse(resp.body, nullptr, false);
      if (auto meta = ParseSlotMetaJson(j)) {
        state.slots[desc.slotKey] = *meta;
        cycle->cloudSlots[desc.slotKey] = *meta;
      } else {
        SyncSlotMeta fallback;
        fallback.slotKey = desc.slotKey;
        fallback.revision = ifMatchRev + 1;
        fallback.sha256 = Platform::Sha256Hex(uploadedBytes);
        fallback.sizeBytes = uploadedBytes.size();
        fallback.updatedAtMs = CurrentUnixMs();
        state.slots[desc.slotKey] = fallback;
      }
      ClearSlotDirty(desc.slotKey);
      PersistState();
      AdvanceToNextSlot(cid);
    });
  }

  void DownloadAndApplySlot(uint64_t cid, const SlotDescriptor &desc,
                            LocalReadResult local, SyncSlotMeta cloudMeta,
                            bool hasDiverged) {
    if (!cycle || cycle->cycleId != cid) {
      return;
    }

    HttpRequest req;
    req.method = HttpMethod::Get;
    req.url = BuildUrl("/sync/download/" + desc.slotKey);
    req.headers = {
        "Authorization: Bearer " + cycle->accessToken,
        "Accept: application/octet-stream",
    };

    auto aliveTok = alive;
    http.Enqueue(std::move(req), [this, aliveTok, cid, desc,
                                     local = std::move(local),
                                     cloudMeta = std::move(cloudMeta),
                                     hasDiverged](HttpResponse resp) mutable {
      if (!aliveTok->load(std::memory_order_acquire) || !cycle ||
          cycle->cycleId != cid) {
        return;
      }
      if (resp.statusCode == 401) {
        HandleAuthOrRetry(
            cid,
            [this, cid, desc, loc = std::move(local), cm = std::move(cloudMeta),
             div = hasDiverged]() mutable {
              DownloadAndApplySlot(cid, desc, std::move(loc), std::move(cm),
                                   div);
            },
            resp);
        return;
      }
      if (!resp.Is2xx()) {
        FinishCycle(false, NoticeFromResponse(resp, "download_failed"));
        return;
      }

      std::vector<uint8_t> remoteBytes(resp.body.begin(), resp.body.end());
      if (!SaveMerge::ParseTsavPacket(remoteBytes, desc.kind,
                                      desc.maxPayloadBytes)) {
        FinishCycle(false, OnlineNotice{resp.statusCode, "invalid_remote_tsav",
                                        "Downloaded cloud save failed validation",
                                        0});
        return;
      }

      if (cloudMeta.sha256.empty()) {
        cloudMeta.sha256 = Platform::Sha256Hex(remoteBytes);
      }
      if (const std::string revHdr = resp.Header("x-sync-revision");
          !revHdr.empty()) {
        try {
          cloudMeta.revision = std::stoull(revHdr);
        } catch (...) {
        }
      }
      cloudMeta.slotKey = desc.slotKey;
      cloudMeta.sizeBytes = remoteBytes.size();

      // Main-thread merge / apply!
      if (desc.slotKey == "profile") {
        ApplyOrMergeProfile(cid, desc, local, cloudMeta, remoteBytes,
                            hasDiverged);
      } else if (desc.slotKey == "records") {
        ApplyOrMergeRecords(cid, desc, local, cloudMeta, remoteBytes,
                            hasDiverged);
      } else if (desc.slotKey == "winter") {
        ApplyOrMergeWinter(cid, desc, local, cloudMeta, remoteBytes,
                           hasDiverged);
      } else if (desc.slotKey.starts_with("run-")) {
        ApplyOrDetectCheckpoint(cid, desc, local, cloudMeta, remoteBytes,
                                hasDiverged);
      } else if (desc.slotKey.starts_with("replay-best-")) {
        ApplyOrMergeReplay(cid, desc, local, cloudMeta, remoteBytes,
                           hasDiverged);
      } else {
        AdvanceToNextSlot(cid);
      }
    });
  }

  void ApplyOrMergeProfile(uint64_t cid, const SlotDescriptor &desc,
                           const LocalReadResult &local,
                           const SyncSlotMeta &cloudMeta,
                           const std::vector<uint8_t> &remoteBytes,
                           bool hasDiverged) {
    Profile localProfile;
    const bool localValid =
        local.exists && SaveMerge::ParseProfileBytes(local.bytes, localProfile);
    if (!localValid || !hasDiverged) {
      // Even on clean pull, merge remote stats events & achievements if local
      // was empty or unmodified so stats_summary is always reflected!
      Profile baseLocal = localValid ? localProfile : Profile{};
      if (auto merged = SaveMerge::MergeProfile(
              baseLocal, state, remoteBytes, cycle->remoteEvents,
              cycle->remoteSummary ? &*cycle->remoteSummary : nullptr)) {
        state.settingsFieldTimestamps = std::move(merged->fieldTimestamps);
        state.playerBindingsTimestamp = merged->bindingsTimestamp;
        state.lastObservedSettings = merged->profile.settings;
        state.hasLastObservedSettings = true;
        const auto remotePkt = SaveMerge::ParseTsavPacket(
            remoteBytes, desc.kind, desc.maxPayloadBytes);
        const auto mergedPkt = SaveMerge::ParseTsavPacket(
            merged->bytes, desc.kind, desc.maxPayloadBytes);
        const bool samePayload =
            remotePkt && mergedPkt && remotePkt->payload == mergedPkt->payload;
        const std::vector<uint8_t> &bytesToWrite =
            samePayload ? remoteBytes : merged->bytes;
        if (!WriteLocalSlotBytes(desc, bytesToWrite)) {
          FinishCycle(false, OnlineNotice{0, "disk_write_failed",
                                          "Failed to write profile.tsav", 0});
          return;
        }
        if (slotAppliedCb) {
          slotAppliedCb(desc.slotKey);
        }
        if (!samePayload &&
            Platform::Sha256Hex(merged->bytes) != cloudMeta.sha256) {
          UploadSlot(cid, desc, std::move(merged->bytes), cloudMeta.revision);
          return;
        }
        state.slots[desc.slotKey] = cloudMeta;
        ClearSlotDirty(desc.slotKey);
        PersistState();
      }
      AdvanceToNextSlot(cid);
      return;
    }

    auto merged = SaveMerge::MergeProfile(
        localProfile, state, remoteBytes, cycle->remoteEvents,
        cycle->remoteSummary ? &*cycle->remoteSummary : nullptr);
    if (!merged) {
      FinishCycle(false, OnlineNotice{0, "merge_failed",
                                      "Failed to merge profile.tsav", 0});
      return;
    }

    state.settingsFieldTimestamps = std::move(merged->fieldTimestamps);
    state.playerBindingsTimestamp = merged->bindingsTimestamp;
    state.lastObservedSettings = merged->profile.settings;
    state.hasLastObservedSettings = true;

    if (!WriteLocalSlotBytes(desc, merged->bytes)) {
      FinishCycle(false, OnlineNotice{0, "disk_write_failed",
                                      "Failed to write merged profile.tsav", 0});
      return;
    }
    if (slotAppliedCb) {
      slotAppliedCb(desc.slotKey);
    }

    const std::string mergedSha = Platform::Sha256Hex(merged->bytes);
    if (mergedSha == cloudMeta.sha256) {
      state.slots[desc.slotKey] = cloudMeta;
      ClearSlotDirty(desc.slotKey);
      PersistState();
      AdvanceToNextSlot(cid);
      return;
    }

    UploadSlot(cid, desc, std::move(merged->bytes), cloudMeta.revision);
  }

  void ApplyOrMergeRecords(uint64_t cid, const SlotDescriptor &desc,
                           const LocalReadResult &local,
                           const SyncSlotMeta &cloudMeta,
                           const std::vector<uint8_t> &remoteBytes,
                           bool hasDiverged) {
    uint64_t remoteClearGen =
        cycle->remoteSummary ? cycle->remoteSummary->recordsClearGen : 0;
    int64_t remoteClearTs = 0;
    for (const auto &ev : cycle->remoteEvents) {
      if (ev.kind == "records_clear") {
        const auto j = nlohmann::json::parse(ev.payloadJson, nullptr, false);
        if (j.is_object() && j.contains("generation") &&
            j["generation"].is_number_unsigned()) {
          const uint64_t gen = j["generation"].get<uint64_t>();
          if (gen >= remoteClearGen) {
            remoteClearGen = gen;
            remoteClearTs = std::max(remoteClearTs, ev.createdAtMs);
          }
        }
      }
    }

    if (!local.exists || (!hasDiverged && state.recordsClearGen <= remoteClearGen)) {
      if (!WriteLocalSlotBytes(desc, remoteBytes)) {
        FinishCycle(false, OnlineNotice{0, "disk_write_failed",
                                        "Failed to write records.tsav", 0});
        return;
      }
      state.recordsClearGen = std::max(state.recordsClearGen, remoteClearGen);
      state.recordsClearUpdatedMs =
          std::max(state.recordsClearUpdatedMs, remoteClearTs);
      state.slots[desc.slotKey] = cloudMeta;
      ClearSlotDirty(desc.slotKey);
      PersistState();
      if (slotAppliedCb) {
        slotAppliedCb(desc.slotKey);
      }
      AdvanceToNextSlot(cid);
      return;
    }

    auto merged = SaveMerge::MergeRecords(
        local.bytes, state.recordsClearGen, state.recordsClearUpdatedMs,
        remoteBytes, remoteClearGen, remoteClearTs);
    if (!merged) {
      FinishCycle(false, OnlineNotice{0, "merge_failed",
                                      "Failed to merge records.tsav", 0});
      return;
    }

    state.recordsClearGen = merged->clearGen;
    state.recordsClearUpdatedMs = merged->clearUpdatedMs;
    if (!WriteLocalSlotBytes(desc, merged->bytes)) {
      FinishCycle(false, OnlineNotice{0, "disk_write_failed",
                                      "Failed to write merged records.tsav", 0});
      return;
    }
    if (slotAppliedCb) {
      slotAppliedCb(desc.slotKey);
    }

    const std::string mergedSha = Platform::Sha256Hex(merged->bytes);
    if (mergedSha == cloudMeta.sha256) {
      state.slots[desc.slotKey] = cloudMeta;
      ClearSlotDirty(desc.slotKey);
      PersistState();
      AdvanceToNextSlot(cid);
      return;
    }

    UploadSlot(cid, desc, std::move(merged->bytes), cloudMeta.revision);
  }

  void ApplyOrMergeWinter(uint64_t cid, const SlotDescriptor &desc,
                          const LocalReadResult &local,
                          const SyncSlotMeta &cloudMeta,
                          const std::vector<uint8_t> &remoteBytes,
                          bool hasDiverged) {
    Seasonal::WinterSaveData localData{};
    Seasonal::WinterSyncState localSync{};
    const bool hasLocalData =
        local.exists && SaveMerge::ParseWinterBytes(local.bytes, localData);
    (void)Seasonal::WinterSave::LoadSyncState(saveDir, localSync);

    if (!hasLocalData && !hasDiverged && localSync.records.empty()) {
      // Rebuild winter.tsav + winter-sync.tsav cleanly from remote bytes & events.
      if (auto merged = SaveMerge::MergeWinter(
              Seasonal::WinterSaveData{}, localSync, remoteBytes,
              cycle->remoteEvents, nullptr, CurrentUnixMs())) {
        const auto remotePkt = SaveMerge::ParseTsavPacket(
            remoteBytes, desc.kind, desc.maxPayloadBytes);
        const auto mergedPkt = SaveMerge::ParseTsavPacket(
            merged->bytes, desc.kind, desc.maxPayloadBytes);
        const bool samePayload =
            remotePkt && mergedPkt && remotePkt->payload == mergedPkt->payload;
        const std::vector<uint8_t> &bytesToWrite =
            samePayload ? remoteBytes : merged->bytes;
        if (!WriteLocalSlotBytes(desc, bytesToWrite)) {
          FinishCycle(false, OnlineNotice{0, "disk_write_failed",
                                          "Failed to write winter.tsav", 0});
          return;
        }
        (void)Seasonal::WinterSave::SaveSyncState(saveDir, merged->sync);
        if (!samePayload &&
            Platform::Sha256Hex(merged->bytes) != cloudMeta.sha256) {
          if (slotAppliedCb) {
            slotAppliedCb(desc.slotKey);
          }
          UploadSlot(cid, desc, std::move(merged->bytes), cloudMeta.revision);
          return;
        }
      } else {
        Seasonal::WinterSaveData remoteData{};
        if (!SaveMerge::ParseWinterBytes(remoteBytes, remoteData) ||
            !WriteLocalSlotBytes(desc, remoteBytes)) {
          FinishCycle(false, OnlineNotice{0, "disk_write_failed",
                                          "Failed to write winter.tsav", 0});
          return;
        }
      }
      state.slots[desc.slotKey] = cloudMeta;
      ClearSlotDirty(desc.slotKey);
      PersistState();
      if (slotAppliedCb) {
        slotAppliedCb(desc.slotKey);
      }
      AdvanceToNextSlot(cid);
      return;
    }

    auto merged = SaveMerge::MergeWinter(
        localData, localSync, remoteBytes, cycle->remoteEvents, nullptr,
        CurrentUnixMs());
    if (!merged) {
      FinishCycle(false, OnlineNotice{0, "merge_failed",
                                      "Failed to merge winter.tsav", 0});
      return;
    }

    if (!WriteLocalSlotBytes(desc, merged->bytes)) {
      FinishCycle(false, OnlineNotice{0, "disk_write_failed",
                                      "Failed to write merged winter.tsav", 0});
      return;
    }
    (void)Seasonal::WinterSave::SaveSyncState(saveDir, merged->sync);
    if (slotAppliedCb) {
      slotAppliedCb(desc.slotKey);
    }

    const std::string mergedSha = Platform::Sha256Hex(merged->bytes);
    if (mergedSha == cloudMeta.sha256) {
      state.slots[desc.slotKey] = cloudMeta;
      ClearSlotDirty(desc.slotKey);
      PersistState();
      AdvanceToNextSlot(cid);
      return;
    }

    UploadSlot(cid, desc, std::move(merged->bytes), cloudMeta.revision);
  }

  void ApplyOrDetectCheckpoint(uint64_t cid, const SlotDescriptor &desc,
                               const LocalReadResult &local,
                               const SyncSlotMeta &cloudMeta,
                               const std::vector<uint8_t> &remoteBytes,
                               bool hasDiverged) {
    if (!local.exists || !hasDiverged) {
      if (!WriteLocalSlotBytes(desc, remoteBytes)) {
        FinishCycle(false, OnlineNotice{0, "disk_write_failed",
                                        "Failed to write checkpoint", 0});
        return;
      }
      state.slots[desc.slotKey] = cloudMeta;
      ClearSlotDirty(desc.slotKey);
      PersistState();
      if (slotAppliedCb) {
        slotAppliedCb(desc.slotKey);
      }
      AdvanceToNextSlot(cid);
      return;
    }

    const auto syncedIt = state.slots.find(desc.slotKey);
    const uint64_t lastRev =
        syncedIt != state.slots.end() ? syncedIt->second.revision : 0;
    if (auto conflict = SaveMerge::DetectCheckpointConflict(
            desc.slotKey, local.bytes, lastRev, cloudMeta.revision,
            cloudMeta.sha256, remoteBytes)) {
      // Replace any previous pending conflict for the same slot; never auto-overwrite!
      std::erase_if(pendingConflicts, [&](const SyncConflict &c) {
        return c.slotKey == desc.slotKey;
      });
      pendingConflicts.push_back(std::move(*conflict));
      UpdateStatus(SyncPhase::Conflict);
    }
    AdvanceToNextSlot(cid);
  }

  void ApplyOrMergeReplay(uint64_t cid, const SlotDescriptor &desc,
                          const LocalReadResult &local,
                          const SyncSlotMeta &cloudMeta,
                          const std::vector<uint8_t> &remoteBytes,
                          bool hasDiverged) {
    if (!local.exists || !hasDiverged) {
      if (!WriteLocalSlotBytes(desc, remoteBytes)) {
        FinishCycle(false, OnlineNotice{0, "disk_write_failed",
                                        "Failed to write replay", 0});
        return;
      }
      state.slots[desc.slotKey] = cloudMeta;
      ClearSlotDirty(desc.slotKey);
      PersistState();
      if (slotAppliedCb) {
        slotAppliedCb(desc.slotKey);
      }
      AdvanceToNextSlot(cid);
      return;
    }

    const bool isSprint = desc.slotKey.starts_with("replay-best-sprint");
    auto winner = SaveMerge::MergeBestReplay(local.bytes, remoteBytes, isSprint);
    if (!winner) {
      AdvanceToNextSlot(cid);
      return;
    }

    const std::string winSha = Platform::Sha256Hex(*winner);
    if (winSha == cloudMeta.sha256) {
      if (!WriteLocalSlotBytes(desc, *winner)) {
        FinishCycle(false, OnlineNotice{0, "disk_write_failed",
                                        "Failed to write winning replay", 0});
        return;
      }
      state.slots[desc.slotKey] = cloudMeta;
      ClearSlotDirty(desc.slotKey);
      PersistState();
      if (slotAppliedCb) {
        slotAppliedCb(desc.slotKey);
      }
      AdvanceToNextSlot(cid);
      return;
    }

    UploadSlot(cid, desc, std::move(*winner), cloudMeta.revision);
  }
};

SyncEngine::SyncEngine(HttpClient &http, AuthService &auth, OnlineConfig config,
                       std::filesystem::path saveDir)
    : SyncEngine(http, auth, std::move(config), std::move(saveDir),
                 Options{}) {}

SyncEngine::SyncEngine(HttpClient &http, AuthService &auth, OnlineConfig config,
                       std::filesystem::path saveDir, Options options)
    : m(std::make_unique<Impl>(http, auth, std::move(config),
                               std::move(saveDir), options)) {}

SyncEngine::~SyncEngine() = default;

void SyncEngine::Tick() {
  if (m->debouncePending && !m->syncInFlight &&
      SteadyClock::now() >= m->debounceDueAt) {
    m->debouncePending = false;
    m->StartSyncCycle();
  }
}

void SyncEngine::Shutdown() { m->Shutdown(); }

void SyncEngine::UpdateConfig(OnlineConfig config) {
  m->config = std::move(config);
  if (!m->config.IsConfigured()) {
    m->UpdateStatus(SyncPhase::Offline);
  }
}

void SyncEngine::SetSlotAppliedCallback(SlotAppliedCallback cb) {
  m->slotAppliedCb = std::move(cb);
}

void SyncEngine::SetStatusObserver(StatusObserverFn cb) {
  m->statusObserver = std::move(cb);
}

void SyncEngine::RequestSyncNow(SyncCompleteFn onComplete) {
  if (!m->config.IsConfigured()) {
    if (onComplete) {
      onComplete(false, OnlineNotice{0, "not_configured",
                                     "Online endpoint is not configured", 0});
    }
    return;
  }
  if (!m->auth.IsAuthenticated()) {
    if (onComplete) {
      onComplete(false, OnlineNotice{401, "not_authenticated",
                                     "Sign in to sync saves", 0});
    }
    return;
  }
  if (onComplete) {
    m->cycleWaiters.push_back(std::move(onComplete));
  }
  m->StartSyncCycle();
}

void SyncEngine::QueueStatsEvent(const Statistics &delta, bool immediateFlush) {
  const int64_t nowMs = CurrentUnixMs();
  const std::string evId = "sd_" + m->state.deviceId + "_" +
                           std::to_string(nowMs) + "_" +
                           std::to_string(++m->eventSeq);
  m->EnqueueOutboxEvent(SaveMerge::MakeStatsDeltaEvent(delta, evId, nowMs));
  m->MarkSlotDirty("profile");
  m->PersistState();
  m->UpdateStatus(m->status.phase);
  if (immediateFlush) {
    RequestSyncNow();
  } else {
    m->ScheduleDebouncedSync();
  }
}

void SyncEngine::NotifySettingsSaved(const Settings &settings,
                                     bool immediateFlush) {
  const int64_t nowMs = CurrentUnixMs();
  SaveMerge::ObserveSettingsChanges(settings, m->state, nowMs);
  const std::string evId = "slww_" + m->state.deviceId + "_" +
                           std::to_string(nowMs) + "_" +
                           std::to_string(++m->eventSeq);
  m->EnqueueOutboxEvent(SaveMerge::BuildSettingsLwwEvent(m->state, evId, nowMs));
  m->MarkSlotDirty("profile");
  m->PersistState();
  m->UpdateStatus(m->status.phase);
  if (immediateFlush) {
    RequestSyncNow();
  } else {
    m->ScheduleDebouncedSync();
  }
}

void SyncEngine::NotifyRecordsChanged(bool clearOccurred, bool immediateFlush) {
  const int64_t nowMs = CurrentUnixMs();
  if (clearOccurred) {
    m->state.recordsClearGen += 1;
    m->state.recordsClearUpdatedMs = nowMs;
    const std::string evId =
        "rc_" + m->state.deviceId + "_g" +
        std::to_string(m->state.recordsClearGen) + "_" +
        std::to_string(++m->eventSeq);
    nlohmann::json payload = {{"generation", m->state.recordsClearGen}};
    m->EnqueueOutboxEvent(
        SyncEventRecord{evId, "records_clear", payload.dump(), nowMs});
  }
  m->MarkSlotDirty("records");
  m->PersistState();
  m->UpdateStatus(m->status.phase);
  if (immediateFlush) {
    RequestSyncNow();
  } else {
    m->ScheduleDebouncedSync();
  }
}

void SyncEngine::NotifyWinterChanged(bool immediateFlush) {
  m->MarkSlotDirty("winter");
  m->CollectLocalDerivedEvents();
  m->PersistState();
  m->UpdateStatus(m->status.phase);
  if (immediateFlush) {
    RequestSyncNow();
  } else {
    m->ScheduleDebouncedSync();
  }
}

void SyncEngine::NotifyCheckpointChanged(GameMode mode, bool immediateFlush) {
  const std::string key = RunSlotKeyForMode(mode);
  if (key.empty()) {
    return;
  }
  m->MarkSlotDirty(key);
  m->PersistState();
  m->UpdateStatus(m->status.phase);
  if (immediateFlush) {
    RequestSyncNow();
  } else {
    m->ScheduleDebouncedSync();
  }
}

void SyncEngine::NotifyBestReplayChanged(std::string_view slotKey,
                                         bool immediateFlush) {
  if (!DescribeSlot(slotKey)) {
    return;
  }
  m->MarkSlotDirty(slotKey);
  m->PersistState();
  m->UpdateStatus(m->status.phase);
  if (immediateFlush) {
    RequestSyncNow();
  } else {
    m->ScheduleDebouncedSync();
  }
}

SyncStatusSummary SyncEngine::Status() const { return m->status; }

int64_t SyncEngine::LastSyncUnixMs() const noexcept {
  return m->state.lastSyncUnixMs;
}

std::vector<SyncConflict> SyncEngine::PendingConflicts() const {
  return m->pendingConflicts;
}

void SyncEngine::ResolveConflict(std::string_view slotKey,
                                 ConflictResolution resolution,
                                 SyncCompleteFn onComplete) {
  auto it = std::find_if(m->pendingConflicts.begin(), m->pendingConflicts.end(),
                         [&](const SyncConflict &c) {
                           return c.slotKey == slotKey;
                         });
  if (it == m->pendingConflicts.end()) {
    if (onComplete) {
      onComplete(false, OnlineNotice{404, "conflict_not_found",
                                     "No pending conflict for slot", 0});
    }
    return;
  }

  const auto descOpt = DescribeSlot(slotKey);
  if (!descOpt) {
    if (onComplete) {
      onComplete(false, OnlineNotice{400, "invalid_slot",
                                     "Invalid checkpoint slot", 0});
    }
    return;
  }

  SyncConflict conflict = *it;
  const SlotDescriptor desc = *descOpt;

  if (resolution == ConflictResolution::UseCloud) {
    if (!m->WriteLocalSlotBytes(desc, conflict.remoteBytes)) {
      if (onComplete) {
        onComplete(false, OnlineNotice{0, "disk_write_failed",
                                       "Failed to apply cloud checkpoint", 0});
      }
      return;
    }
    SyncSlotMeta meta;
    meta.slotKey = conflict.slotKey;
    meta.revision = conflict.remoteRevision;
    meta.sha256 = conflict.remoteSha256;
    meta.sizeBytes = conflict.remoteBytes.size();
    meta.updatedAtMs = CurrentUnixMs();
    m->state.slots[conflict.slotKey] = meta;
    m->ClearSlotDirty(conflict.slotKey);
    m->pendingConflicts.erase(it);
    m->PersistState();
    m->UpdateStatus(m->pendingConflicts.empty() ? SyncPhase::Synced
                                                : SyncPhase::Conflict);
    if (m->slotAppliedCb) {
      m->slotAppliedCb(conflict.slotKey);
    }
    if (onComplete) {
      onComplete(true, OnlineNotice{200, {}, {}, 0});
    }
    return;
  }

  if (resolution == ConflictResolution::KeepBoth) {
    // Keep local active checkpoint untouched; write cloud copy to <slotKey>-cloud.tsav for inspection.
    if (!SaveMerge::ParseTsavPacket(conflict.remoteBytes, desc.kind,
                                    desc.maxPayloadBytes) ||
        !BinarySave::WriteRawPacket(
            m->saveDir / (conflict.slotKey + "-cloud.tsav"), desc.kind,
            conflict.remoteBytes, desc.maxPayloadBytes, false)) {
      if (onComplete) {
        onComplete(false, OnlineNotice{0, "disk_write_failed",
                                       "Failed to save cloud checkpoint copy",
                                       0});
      }
      return;
    }
    // Update tracked revision so the exact same cloud revision doesn't immediately re-conflict.
    SyncSlotMeta meta;
    meta.slotKey = conflict.slotKey;
    meta.revision = conflict.remoteRevision;
    meta.sha256 = conflict.remoteSha256;
    meta.sizeBytes = conflict.remoteBytes.size();
    meta.updatedAtMs = CurrentUnixMs();
    m->state.slots[conflict.slotKey] = meta;
    m->ClearSlotDirty(conflict.slotKey);
    m->pendingConflicts.erase(it);
    m->PersistState();
    m->UpdateStatus(m->pendingConflicts.empty() ? SyncPhase::Synced
                                                : SyncPhase::Conflict);
    if (onComplete) {
      onComplete(true, OnlineNotice{200, {}, {}, 0});
    }
    return;
  }

  // ConflictResolution::KeepLocal: upload local bytes conditionally with If-Match: remoteRevision.
  if (!m->config.IsConfigured() || !m->auth.IsAuthenticated()) {
    if (onComplete) {
      onComplete(false, OnlineNotice{401, "not_authenticated",
                                     "Sign in to push local checkpoint", 0});
    }
    return;
  }

  auto aliveTok = m->alive;
  m->auth.EnsureValidToken(
      [this, aliveTok, desc, conflict = std::move(conflict),
       cb = std::move(onComplete)](bool ok, const std::string &token,
                                   OnlineNotice notice) mutable {
        if (!aliveTok->load(std::memory_order_acquire)) {
          return;
        }
        if (!ok || token.empty()) {
          if (cb) {
            cb(false, std::move(notice));
          }
          return;
        }

        HttpRequest req;
        req.method = HttpMethod::Put;
        req.url = m->BuildUrl("/sync/upload/" + conflict.slotKey);
        req.headers = {
            "Authorization: Bearer " + token,
            "Content-Type: application/octet-stream",
            "If-Match: " + std::to_string(conflict.remoteRevision),
            "Accept: application/json",
        };
        req.body.assign(
            reinterpret_cast<const char *>(conflict.localBytes.data()),
            conflict.localBytes.size());

        m->http.Enqueue(
            std::move(req),
            [this, aliveTok, conflict = std::move(conflict),
             cb = std::move(cb)](HttpResponse resp) mutable {
              if (!aliveTok->load(std::memory_order_acquire)) {
                return;
              }
              if (!resp.Is2xx()) {
                OnlineNotice err = NoticeFromResponse(resp, "keep_local_failed");
                if (resp.statusCode == 409) {
                  const auto j =
                      nlohmann::json::parse(resp.body, nullptr, false);
                  if (j.is_object() && j.contains("current") &&
                      j["current"].is_object()) {
                    if (auto latest = ParseSlotMetaJson(j["current"])) {
                      for (auto &c : m->pendingConflicts) {
                        if (c.slotKey == conflict.slotKey) {
                          c.remoteRevision = latest->revision;
                          c.remoteSha256 = latest->sha256;
                        }
                      }
                    }
                  }
                }
                if (cb) {
                  cb(false, std::move(err));
                }
                return;
              }

              const auto j = nlohmann::json::parse(resp.body, nullptr, false);
              if (auto meta = ParseSlotMetaJson(j)) {
                m->state.slots[conflict.slotKey] = *meta;
              } else {
                SyncSlotMeta fallback;
                fallback.slotKey = conflict.slotKey;
                fallback.revision = conflict.remoteRevision + 1;
                fallback.sha256 = Platform::Sha256Hex(conflict.localBytes);
                fallback.sizeBytes = conflict.localBytes.size();
                fallback.updatedAtMs = CurrentUnixMs();
                m->state.slots[conflict.slotKey] = fallback;
              }
              m->ClearSlotDirty(conflict.slotKey);
              std::erase_if(m->pendingConflicts, [&](const SyncConflict &c) {
                return c.slotKey == conflict.slotKey;
              });
              m->PersistState();
              m->UpdateStatus(m->pendingConflicts.empty()
                                  ? SyncPhase::Synced
                                  : SyncPhase::Conflict);
              if (cb) {
                cb(true, OnlineNotice{resp.statusCode, {}, {}, 0});
              }
            });
      });
}

const LocalSyncState &SyncEngine::State() const noexcept { return m->state; }

} // namespace Online
