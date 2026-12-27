#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace Platform {

// Keep this namespace stable across releases. Changing it hides existing
// device-bound guest sessions in all three desktop credential stores.
inline constexpr char kCredentialService[] = "com.redshiftedlabs.Tetris.online";

class ICredentialStore {
public:
  virtual ~ICredentialStore() = default;

  [[nodiscard]] virtual bool SaveSecret(std::string_view key,
                                        std::string_view value) = 0;
  [[nodiscard]] virtual std::optional<std::string>
  LoadSecret(std::string_view key) = 0;
  [[nodiscard]] virtual bool DeleteSecret(std::string_view key) = 0;
  [[nodiscard]] virtual bool ClearPrefix(std::string_view prefix) = 0;
  [[nodiscard]] virtual bool IsReducedSecurityFallback() const = 0;
};

class MemoryCredentialStore final : public ICredentialStore {
public:
  bool SaveSecret(std::string_view key, std::string_view value) override {
    if (key.empty()) {
      return false;
    }
    std::scoped_lock lock(m_mutex);
    m_items[std::string(key)] = std::string(value);
    return true;
  }

  std::optional<std::string> LoadSecret(std::string_view key) override {
    if (key.empty()) {
      return std::nullopt;
    }
    std::scoped_lock lock(m_mutex);
    auto it = m_items.find(std::string(key));
    if (it == m_items.end()) {
      return std::nullopt;
    }
    return it->second;
  }

  bool DeleteSecret(std::string_view key) override {
    if (key.empty()) {
      return false;
    }
    std::scoped_lock lock(m_mutex);
    m_items.erase(std::string(key));
    return true;
  }

  bool ClearPrefix(std::string_view prefix) override {
    std::scoped_lock lock(m_mutex);
    for (auto it = m_items.begin(); it != m_items.end();) {
      if (it->first.starts_with(prefix)) {
        it = m_items.erase(it);
      } else {
        ++it;
      }
    }
    return true;
  }

  bool IsReducedSecurityFallback() const override { return false; }

private:
  std::mutex m_mutex;
  std::unordered_map<std::string, std::string> m_items;
};

[[nodiscard]] std::unique_ptr<ICredentialStore> CreatePlatformCredentialStore(
    std::optional<std::filesystem::path> fallbackDir = std::nullopt);

} // namespace Platform
