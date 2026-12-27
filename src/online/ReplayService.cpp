#include "ReplayService.h"
#include "BinarySave.h"
#include "PlatformCrypto.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Online {

namespace {

constexpr uint32_t kMaxReplayBytes = 2u * 1024u * 1024u;
constexpr size_t kTsavHeaderSize = 24u;

bool IsValidReplayId(std::string_view id) noexcept {
  if (id.size() < 8 || id.size() > 64) {
    return false;
  }
  for (unsigned char c : id) {
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '-';
    if (!ok) {
      return false;
    }
  }
  return true;
}

std::optional<std::string> NormalizeSha256Hex(std::string_view sha) {
  if (sha.size() != 64) {
    return std::nullopt;
  }
  std::string out;
  out.reserve(64);
  for (unsigned char c : sha) {
    if (c >= '0' && c <= '9') {
      out.push_back(static_cast<char>(c));
    } else if (c >= 'a' && c <= 'f') {
      out.push_back(static_cast<char>(c));
    } else if (c >= 'A' && c <= 'F') {
      out.push_back(static_cast<char>(std::tolower(c)));
    } else {
      return std::nullopt;
    }
  }
  return out;
}

OnlineNotice NoticeFromResponse(const HttpResponse &resp,
                                std::string fallbackCode = "replay_fetch_failed") {
  OnlineNotice n;
  n.statusCode = resp.statusCode;
  n.errorCode =
      !resp.errorCode.empty() ? resp.errorCode : std::move(fallbackCode);
  n.message = resp.errorMessage;
  n.retryAfterSec = resp.retryAfterSec;
  return n;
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
  if (ec || size < kTsavHeaderSize ||
      size > kTsavHeaderSize + static_cast<uint64_t>(kMaxReplayBytes)) {
    return std::nullopt;
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return std::nullopt;
  }
  std::vector<uint8_t> buf(static_cast<size_t>(size));
  if (!in.read(reinterpret_cast<char *>(buf.data()),
               static_cast<std::streamsize>(size))) {
    return std::nullopt;
  }
  return buf;
}

} // namespace

struct ReplayService::Impl {
  HttpClient &http;
  OnlineConfig config;
  std::filesystem::path saveDir;
  Options options;
  std::shared_ptr<std::atomic<bool>> alive =
      std::make_shared<std::atomic<bool>>(true);

  uint64_t touchSeq = 0;
  std::unordered_map<std::string, uint64_t> lruSeqById;

  Impl(HttpClient &httpRef, OnlineConfig cfg, std::filesystem::path dir,
       Options opts)
      : http(httpRef), config(std::move(cfg)), saveDir(std::move(dir)),
        options(opts) {}

  ~Impl() { Shutdown(); }

  void Shutdown() { alive->store(false, std::memory_order_release); }

  std::filesystem::path CacheDir() const {
    if (saveDir.empty()) {
      return {};
    }
    return saveDir / "replay-cache";
  }

  std::filesystem::path CachePathForId(std::string_view replayId) const {
    const auto dir = CacheDir();
    if (dir.empty()) {
      return {};
    }
    return dir / (std::string(replayId) + ".tsav");
  }

  std::string BuildUrl(std::string_view path) const {
    return config.baseUrl + std::string(path);
  }

  void TouchLru(const std::string &id, const std::filesystem::path &filePath) {
    lruSeqById[id] = ++touchSeq;
    std::error_code ec;
    std::filesystem::last_write_time(
        filePath, std::filesystem::file_time_type::clock::now(), ec);
  }

  void PruneDiskCache(std::string_view keepId) {
    const auto dir = CacheDir();
    if (dir.empty()) {
      return;
    }
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || ec) {
      return;
    }
    if (options.maxDiskCacheFiles == 0) {
      ClearDiskCache();
      return;
    }

    struct Entry {
      std::filesystem::path path;
      std::string id;
      uint64_t seq = 0;
      std::filesystem::file_time_type mtime{};
      bool isKeep = false;
    };
    std::vector<Entry> files;
    for (const auto &de : std::filesystem::directory_iterator(dir, ec)) {
      if (ec) {
        break;
      }
      if (!de.is_regular_file(ec) || ec) {
        continue;
      }
      const auto p = de.path();
      if (p.extension() != ".tsav") {
        continue;
      }
      const std::string id = p.stem().string();
      const auto seqIt = lruSeqById.find(id);
      const uint64_t seq = (seqIt != lruSeqById.end()) ? seqIt->second : 0;
      const auto mtime = de.last_write_time(ec);
      files.push_back(Entry{p, id, seq, mtime, id == keepId});
    }

    if (files.size() <= options.maxDiskCacheFiles) {
      return;
    }

    std::sort(files.begin(), files.end(), [](const Entry &a, const Entry &b) {
      if (a.isKeep != b.isKeep) {
        return !a.isKeep; // Keep target last (never evict).
      }
      if (a.seq != b.seq) {
        return a.seq < b.seq;
      }
      if (a.mtime != b.mtime) {
        return a.mtime < b.mtime;
      }
      return a.id < b.id;
    });

    const size_t toRemove = files.size() - options.maxDiskCacheFiles;
    for (size_t i = 0; i < toRemove; ++i) {
      if (files[i].isKeep) {
        continue;
      }
      std::filesystem::remove(files[i].path, ec);
      lruSeqById.erase(files[i].id);
    }
  }

  void ClearDiskCache() {
    lruSeqById.clear();
    const auto dir = CacheDir();
    if (dir.empty()) {
      return;
    }
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || ec) {
      return;
    }
    for (const auto &de : std::filesystem::directory_iterator(dir, ec)) {
      if (ec) {
        break;
      }
      if (de.is_regular_file(ec) && de.path().extension() == ".tsav") {
        std::filesystem::remove(de.path(), ec);
      }
    }
  }
};

ReplayService::ReplayService(HttpClient &http, OnlineConfig config,
                             std::filesystem::path saveDir)
    : ReplayService(http, std::move(config), std::move(saveDir), Options{}) {}

ReplayService::ReplayService(HttpClient &http, OnlineConfig config,
                             std::filesystem::path saveDir, Options options)
    : m(std::make_unique<Impl>(http, std::move(config), std::move(saveDir),
                               options)) {}

ReplayService::~ReplayService() = default;

void ReplayService::UpdateConfig(OnlineConfig config) {
  m->config = std::move(config);
}

void ReplayService::ClearDiskCache() { m->ClearDiskCache(); }

void ReplayService::Shutdown() { m->Shutdown(); }

std::filesystem::path ReplayService::CacheDir() const { return m->CacheDir(); }

void ReplayService::FetchReplay(std::string_view replayId,
                                std::string_view expectedSha256,
                                ReplayCallback callback) {
  if (!IsValidReplayId(replayId)) {
    if (callback) {
      callback(false, std::nullopt, false,
               OnlineNotice{400, "invalid_replay_id", "Invalid replay ID", 0});
    }
    return;
  }

  std::string normalizedExpected;
  if (!expectedSha256.empty()) {
    auto norm = NormalizeSha256Hex(expectedSha256);
    if (!norm) {
      if (callback) {
        callback(false, std::nullopt, false,
                 OnlineNotice{400, "invalid_sha256",
                              "Invalid expected SHA-256 hex digest", 0});
      }
      return;
    }
    normalizedExpected = std::move(*norm);
  }

  const std::string idStr(replayId);
  const std::filesystem::path cachePath = m->CachePathForId(idStr);
  if (!cachePath.empty() && !normalizedExpected.empty()) {
    if (auto cachedBytes = ReadRawFileBytes(cachePath)) {
      const std::string cachedSha = Platform::Sha256Hex(*cachedBytes);
      if (cachedSha == normalizedExpected) {
        if (auto parsed = ReplayData::ParseBytes(*cachedBytes)) {
          m->TouchLru(idStr, cachePath);
          if (callback) {
            callback(true, std::move(parsed), true,
                     OnlineNotice{200, {}, {}, 0});
          }
          return;
        }
      }
      std::error_code ec;
      std::filesystem::remove(cachePath, ec);
    }
  }

  if (!m->config.IsConfigured()) {
    if (callback) {
      callback(false, std::nullopt, false,
               OnlineNotice{0, "not_configured",
                            "Online endpoint is not configured", 0});
    }
    return;
  }

  HttpRequest req;
  req.method = HttpMethod::Get;
  req.url = m->BuildUrl("/replays/" + idStr);
  req.headers = {"Accept: application/octet-stream"};

  const auto aliveFlag = m->alive;
  m->http.Enqueue(
      std::move(req),
      [this, aliveFlag, idStr, normalizedExpected = std::move(normalizedExpected),
       cachePath, cb = std::move(callback)](HttpResponse resp) mutable {
        if (!aliveFlag->load(std::memory_order_acquire)) {
          return;
        }
        if (!resp.Is2xx()) {
          if (cb) {
            cb(false, std::nullopt, false, NoticeFromResponse(resp));
          }
          return;
        }

        const std::span<const uint8_t> rawBytes(
            reinterpret_cast<const uint8_t *>(resp.body.data()),
            resp.body.size());
        const std::string actualSha = Platform::Sha256Hex(rawBytes);

        if (!normalizedExpected.empty() && actualSha != normalizedExpected) {
          if (cb) {
            cb(false, std::nullopt, false,
               OnlineNotice{resp.statusCode, "sha256_mismatch",
                            "Downloaded replay failed SHA-256 verification",
                            0});
          }
          return;
        }

        const std::string headerShaRaw = resp.Header("x-replay-sha256");
        if (!headerShaRaw.empty()) {
          const auto headerSha = NormalizeSha256Hex(headerShaRaw);
          if (!headerSha || *headerSha != actualSha) {
            if (cb) {
              cb(false, std::nullopt, false,
                 OnlineNotice{resp.statusCode, "sha256_mismatch",
                              "Downloaded replay X-Replay-Sha256 mismatch", 0});
            }
            return;
          }
        }

        auto parsed = ReplayData::ParseBytes(rawBytes);
        if (!parsed) {
          if (cb) {
            cb(false, std::nullopt, false,
               OnlineNotice{resp.statusCode, "invalid_replay",
                            "Downloaded replay failed binary validation", 0});
          }
          return;
        }

        if (!cachePath.empty() && m->options.maxDiskCacheFiles > 0) {
          std::error_code ec;
          std::filesystem::create_directories(cachePath.parent_path(), ec);
          if (!ec && BinarySave::WriteRawPacket(cachePath,
                                                BinarySave::SaveKind::Replay,
                                                rawBytes, kMaxReplayBytes,
                                                false)) {
            m->TouchLru(idStr, cachePath);
            m->PruneDiskCache(idStr);
          }
        }

        if (cb) {
          cb(true, std::move(parsed), false,
             OnlineNotice{resp.statusCode, {}, {}, 0});
        }
      });
}

} // namespace Online
