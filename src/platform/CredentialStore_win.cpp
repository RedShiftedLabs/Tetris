#include "CredentialStore.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <string>
#include <vector>

namespace Platform {

namespace {

std::wstring Utf8ToWide(std::string_view text) {
  if (text.empty() ||
      text.size() > static_cast<size_t>(std::numeric_limits<int>::max())) {
    return {};
  }
  const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr,
                                         0);
  if (needed <= 0) {
    return {};
  }
  std::wstring out(static_cast<size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                      out.data(), needed);
  return out;
}

std::wstring MakeTargetName(std::string_view key) {
  static const std::wstring prefix = Utf8ToWide(kCredentialService) + L"/";
  const auto suffix = Utf8ToWide(key);
  if (!key.empty() && suffix.empty()) {
    return {};
  }
  return prefix + suffix;
}

class WinCredentialStore final : public ICredentialStore {
public:
  explicit WinCredentialStore(std::optional<std::filesystem::path> fallbackDir)
      : m_fallbackDir(std::move(fallbackDir)) {}

  bool SaveSecret(std::string_view key, std::string_view value) override {
    if (key.empty() || value.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) {
      return false;
    }
    std::scoped_lock lock(m_mutex);

    std::wstring target = MakeTargetName(key);
    if (target.empty()) {
      return false;
    }
    std::wstring user = L"TetrisOnline";

    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = target.data();
    cred.CredentialBlobSize = static_cast<DWORD>(value.size());
    cred.CredentialBlob =
        value.empty()
            ? nullptr
            : reinterpret_cast<LPBYTE>(const_cast<char *>(value.data()));
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    cred.UserName = user.data();

    if (CredWriteW(&cred, 0) == TRUE) {
      DeleteFallback(key);
      return true;
    }

    const DWORD err = GetLastError();
    if (m_fallbackDir && (err == ERROR_NO_SUCH_LOGON_SESSION ||
                          err == ERROR_NOT_SUPPORTED)) {
      m_reducedSecurityFallback = true;
      return SaveFallback(key, value);
    }
    return false;
  }

  std::optional<std::string> LoadSecret(std::string_view key) override {
    if (key.empty()) {
      return std::nullopt;
    }
    std::scoped_lock lock(m_mutex);

    std::wstring target = MakeTargetName(key);
    PCREDENTIALW cred = nullptr;
    if (CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &cred) == TRUE) {
      std::string out;
      if (cred->CredentialBlob && cred->CredentialBlobSize > 0) {
        out.assign(reinterpret_cast<const char *>(cred->CredentialBlob),
                   static_cast<size_t>(cred->CredentialBlobSize));
      }
      CredFree(cred);
      return out;
    }

    const DWORD err = GetLastError();
    if (m_fallbackDir &&
        ((err == ERROR_NO_SUCH_LOGON_SESSION || err == ERROR_NOT_SUPPORTED) ||
         (err == ERROR_NOT_FOUND && m_reducedSecurityFallback))) {
      if (err == ERROR_NO_SUCH_LOGON_SESSION || err == ERROR_NOT_SUPPORTED) {
        m_reducedSecurityFallback = true;
      }
      return LoadFallback(key);
    }
    return std::nullopt;
  }

  bool DeleteSecret(std::string_view key) override {
    if (key.empty()) {
      return false;
    }
    std::scoped_lock lock(m_mutex);

    std::wstring target = MakeTargetName(key);
    if (CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) == TRUE ||
        GetLastError() == ERROR_NOT_FOUND) {
      DeleteFallback(key);
      return true;
    }

    const DWORD err = GetLastError();
    if (m_fallbackDir && (err == ERROR_NO_SUCH_LOGON_SESSION ||
                          err == ERROR_NOT_SUPPORTED)) {
      m_reducedSecurityFallback = true;
      return DeleteFallback(key);
    }
    return false;
  }

  bool ClearPrefix(std::string_view prefix) override {
    std::scoped_lock lock(m_mutex);

    std::wstring filter = MakeTargetName(prefix);
    if (filter.empty()) {
      return false;
    }
    filter.push_back(L'*');

    DWORD count = 0;
    PCREDENTIALW *creds = nullptr;
    if (CredEnumerateW(filter.c_str(), 0, &count, &creds) == FALSE) {
      const DWORD err = GetLastError();
      if (err == ERROR_NOT_FOUND) {
        ClearFallbackPrefix(prefix);
        return true;
      }
      if (m_fallbackDir && (err == ERROR_NO_SUCH_LOGON_SESSION ||
                            err == ERROR_NOT_SUPPORTED)) {
        m_reducedSecurityFallback = true;
        return ClearFallbackPrefix(prefix);
      }
      return false;
    }

    bool allOk = true;
    for (DWORD i = 0; i < count; ++i) {
      if (creds[i] && creds[i]->TargetName) {
        if (CredDeleteW(creds[i]->TargetName, CRED_TYPE_GENERIC, 0) == FALSE &&
            GetLastError() != ERROR_NOT_FOUND) {
          allOk = false;
        }
      }
    }
    CredFree(creds);
    ClearFallbackPrefix(prefix);
    return allOk;
  }

  bool IsReducedSecurityFallback() const override {
    std::scoped_lock lock(m_mutex);
    return m_reducedSecurityFallback;
  }

private:
  static std::string EncodeKeyFilename(std::string_view key) {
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

  static std::optional<std::string> DecodeKeyFilename(std::string_view name) {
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

  bool SaveFallback(std::string_view key, std::string_view value) {
    if (!m_fallbackDir) {
      return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(*m_fallbackDir, ec);
    if (ec) {
      return false;
    }
    const auto dst = *m_fallbackDir / EncodeKeyFilename(key);
    auto tmp = dst;
    tmp += ".tmp";
    {
      std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
      if (!out) {
        return false;
      }
      out.write(value.data(), static_cast<std::streamsize>(value.size()));
      if (!out.good()) {
        std::filesystem::remove(tmp, ec);
        return false;
      }
    }
    std::filesystem::rename(tmp, dst, ec);
    if (ec) {
      std::filesystem::remove(tmp, ec);
      return false;
    }
    return true;
  }

  std::optional<std::string> LoadFallback(std::string_view key) {
    if (!m_fallbackDir) {
      return std::nullopt;
    }
    const auto src = *m_fallbackDir / EncodeKeyFilename(key);
    std::ifstream in(src, std::ios::binary);
    if (!in) {
      return std::nullopt;
    }
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
  }

  bool DeleteFallback(std::string_view key) {
    if (!m_fallbackDir) {
      return true;
    }
    std::error_code ec;
    std::filesystem::remove(*m_fallbackDir / EncodeKeyFilename(key), ec);
    return !ec;
  }

  bool ClearFallbackPrefix(std::string_view prefix) {
    if (!m_fallbackDir) {
      return true;
    }
    std::error_code ec;
    if (!std::filesystem::exists(*m_fallbackDir, ec)) {
      return true;
    }
    std::vector<std::filesystem::path> toRemove;
    for (const auto &entry :
         std::filesystem::directory_iterator(*m_fallbackDir, ec)) {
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
  std::optional<std::filesystem::path> m_fallbackDir;
  bool m_reducedSecurityFallback = false;
};

} // namespace

std::unique_ptr<ICredentialStore>
CreatePlatformCredentialStore(std::optional<std::filesystem::path> fallbackDir) {
  return std::make_unique<WinCredentialStore>(std::move(fallbackDir));
}

} // namespace Platform
