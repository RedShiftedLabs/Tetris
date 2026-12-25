#include "CredentialStore.h"

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#ifdef TETRIS_HAVE_LIBSECRET
#include <libsecret/secret.h>
#endif

namespace Platform {

namespace {

#ifdef TETRIS_HAVE_LIBSECRET
const SecretSchema kTetrisSecretSchema = {
    "com.redshiftedlabs.Tetris.online",
    SECRET_SCHEMA_NONE,
    {
        {"account", SECRET_SCHEMA_ATTRIBUTE_STRING},
        {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING},
    },
    0,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
};
#endif

std::filesystem::path ResolveDefaultFallbackDir() {
  if (const char *xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg != '\0') {
    return std::filesystem::path(xdg) / "RedShiftedLabs" / "Tetris" /
           "credentials";
  }
  if (const char *home = std::getenv("HOME"); home && *home != '\0') {
    return std::filesystem::path(home) / ".local" / "share" /
           "RedShiftedLabs" / "Tetris" / "credentials";
  }
  return std::filesystem::temp_directory_path() / "tetris-credentials";
}

std::string EncodeKeyFilename(std::string_view key) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(key.size() * 2 + 4);
  for (unsigned char c : key) {
    out.push_back(kHex[(c >> 4) & 0x0Fu]);
    out.push_back(kHex[c & 0x0Fu]);
  }
  out += ".sec";
  return out;
}

std::optional<std::string> DecodeKeyFilename(std::string_view name) {
  if (name.size() < 4 || !name.ends_with(".sec")) {
    return std::nullopt;
  }
  const std::string_view hex = name.substr(0, name.size() - 4);
  if (hex.size() % 2 != 0) {
    return std::nullopt;
  }
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') {
      return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
      return 10 + (c - 'a');
    }
    return -1;
  };
  std::string out;
  out.reserve(hex.size() / 2);
  for (size_t i = 0; i < hex.size(); i += 2) {
    const int hi = nibble(hex[i]);
    const int lo = nibble(hex[i + 1]);
    if (hi < 0 || lo < 0) {
      return std::nullopt;
    }
    out.push_back(static_cast<char>((hi << 4) | lo));
  }
  return out;
}

class LinuxCredentialStore final : public ICredentialStore {
public:
  explicit LinuxCredentialStore(
      std::optional<std::filesystem::path> fallbackDir)
      : m_fallbackDir(fallbackDir ? std::move(*fallbackDir)
                                  : ResolveDefaultFallbackDir()) {
#ifdef TETRIS_HAVE_LIBSECRET
    const char *dbus = std::getenv("DBUS_SESSION_BUS_ADDRESS");
    if (dbus && *dbus != '\0') {
      GError *err = nullptr;
      SecretService *svc =
          secret_service_get_sync(SECRET_SERVICE_NONE, nullptr, &err);
      if (svc) {
        g_object_unref(svc);
        m_useLibsecret = true;
      }
      if (err) {
        g_error_free(err);
      }
    }
#endif
    m_reducedSecurityFallback = !m_useLibsecret;
  }

  bool SaveSecret(std::string_view key, std::string_view value) override {
    if (key.empty()) {
      return false;
    }
    std::scoped_lock lock(m_mutex);

#ifdef TETRIS_HAVE_LIBSECRET
    if (m_useLibsecret) {
      const std::string keyStr(key);
      const std::string valStr(value);
      const std::string label = "Tetris Online (" + keyStr + ")";
      GError *err = nullptr;
      const gboolean ok = secret_password_store_sync(
          &kTetrisSecretSchema, SECRET_COLLECTION_DEFAULT, label.c_str(),
          valStr.c_str(), nullptr, &err, "account", keyStr.c_str(), nullptr);
      if (!err && ok) {
        DeleteFallback(key);
        return true;
      }
      if (err) {
        g_error_free(err);
      }
      m_useLibsecret = false;
      m_reducedSecurityFallback = true;
    }
#endif
    return SaveFallback(key, value);
  }

  std::optional<std::string> LoadSecret(std::string_view key) override {
    if (key.empty()) {
      return std::nullopt;
    }
    std::scoped_lock lock(m_mutex);

#ifdef TETRIS_HAVE_LIBSECRET
    if (m_useLibsecret) {
      const std::string keyStr(key);
      GError *err = nullptr;
      gchar *secret = secret_password_lookup_sync(
          &kTetrisSecretSchema, nullptr, &err, "account", keyStr.c_str(),
          nullptr);
      if (!err) {
        if (!secret) {
          return std::nullopt;
        }
        std::string out(secret);
        secret_password_free(secret);
        return out;
      }
      g_error_free(err);
      m_useLibsecret = false;
      m_reducedSecurityFallback = true;
    }
#endif
    return LoadFallback(key);
  }

  bool DeleteSecret(std::string_view key) override {
    if (key.empty()) {
      return false;
    }
    std::scoped_lock lock(m_mutex);

#ifdef TETRIS_HAVE_LIBSECRET
    if (m_useLibsecret) {
      const std::string keyStr(key);
      GError *err = nullptr;
      secret_password_clear_sync(&kTetrisSecretSchema, nullptr, &err, "account",
                                 keyStr.c_str(), nullptr);
      if (!err) {
        DeleteFallback(key);
        return true;
      }
      g_error_free(err);
      m_useLibsecret = false;
      m_reducedSecurityFallback = true;
    }
#endif
    return DeleteFallback(key);
  }

  bool ClearPrefix(std::string_view prefix) override {
    std::scoped_lock lock(m_mutex);

#ifdef TETRIS_HAVE_LIBSECRET
    if (m_useLibsecret) {
      GError *err = nullptr;
      GHashTable *attrs =
          g_hash_table_new_full(g_str_hash, g_str_equal, nullptr, nullptr);
      GList *items = secret_service_search_sync(
          nullptr, &kTetrisSecretSchema, attrs, SECRET_SEARCH_ALL, nullptr,
          &err);
      g_hash_table_unref(attrs);
      if (!err) {
        for (GList *it = items; it != nullptr; it = it->next) {
          auto *item = SECRET_ITEM(it->data);
          GHashTable *itemAttrs = secret_item_get_attributes(item);
          if (itemAttrs) {
            const auto *acct = static_cast<const char *>(
                g_hash_table_lookup(itemAttrs, "account"));
            if (acct && std::string_view(acct).starts_with(prefix)) {
              GError *delErr = nullptr;
              secret_item_delete_sync(item, nullptr, &delErr);
              if (delErr) {
                g_error_free(delErr);
              }
            }
            g_hash_table_unref(itemAttrs);
          }
        }
        g_list_free_full(items, g_object_unref);
        ClearFallbackPrefix(prefix);
        return true;
      }
      g_error_free(err);
      m_useLibsecret = false;
      m_reducedSecurityFallback = true;
    }
#endif
    return ClearFallbackPrefix(prefix);
  }

  bool IsReducedSecurityFallback() const override {
    std::scoped_lock lock(m_mutex);
    return m_reducedSecurityFallback;
  }

private:
  bool SaveFallback(std::string_view key, std::string_view value) {
    std::error_code ec;
    std::filesystem::create_directories(m_fallbackDir, ec);
    if (ec) {
      return false;
    }
    ::chmod(m_fallbackDir.c_str(), 0700);
    const auto dst = m_fallbackDir / EncodeKeyFilename(key);
    auto tmp = dst;
    tmp += ".tmp";

    const int fd =
        ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
    if (fd < 0) {
      return false;
    }
    size_t written = 0;
    while (written < value.size()) {
      const ssize_t n =
          ::write(fd, value.data() + written, value.size() - written);
      if (n < 0) {
        if (errno == EINTR) {
          continue;
        }
        ::close(fd);
        std::filesystem::remove(tmp, ec);
        return false;
      }
      written += static_cast<size_t>(n);
    }
    ::fchmod(fd, S_IRUSR | S_IWUSR);
    ::close(fd);

    std::filesystem::rename(tmp, dst, ec);
    if (ec) {
      std::filesystem::remove(tmp, ec);
      return false;
    }
    return true;
  }

  std::optional<std::string> LoadFallback(std::string_view key) {
    const auto src = m_fallbackDir / EncodeKeyFilename(key);
    std::ifstream in(src, std::ios::binary);
    if (!in) {
      return std::nullopt;
    }
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
  }

  bool DeleteFallback(std::string_view key) {
    std::error_code ec;
    std::filesystem::remove(m_fallbackDir / EncodeKeyFilename(key), ec);
    return !ec;
  }

  bool ClearFallbackPrefix(std::string_view prefix) {
    std::error_code ec;
    if (!std::filesystem::exists(m_fallbackDir, ec)) {
      return true;
    }
    std::vector<std::filesystem::path> toRemove;
    for (const auto &entry :
         std::filesystem::directory_iterator(m_fallbackDir, ec)) {
      if (!entry.is_regular_file()) {
        continue;
      }
      const auto decoded =
          DecodeKeyFilename(entry.path().filename().string());
      if (decoded && decoded->starts_with(prefix)) {
        toRemove.push_back(entry.path());
      }
    }
    for (const auto &p : toRemove) {
      std::filesystem::remove(p, ec);
    }
    return true;
  }

  mutable std::mutex m_mutex;
  std::filesystem::path m_fallbackDir;
  bool m_useLibsecret = false;
  bool m_reducedSecurityFallback = true;
};

} // namespace

std::unique_ptr<ICredentialStore>
CreatePlatformCredentialStore(std::optional<std::filesystem::path> fallbackDir) {
  return std::make_unique<LinuxCredentialStore>(std::move(fallbackDir));
}

} // namespace Platform
