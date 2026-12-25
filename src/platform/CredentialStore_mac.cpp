#include "CredentialStore.h"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace Platform {

namespace {

constexpr std::string_view kServiceName = "com.redshiftedlabs.Tetris.online";

template <typename T> struct CFScoped {
  T ref = nullptr;
  CFScoped() = default;
  explicit CFScoped(T r) : ref(r) {}
  ~CFScoped() {
    if (ref) {
      CFRelease(ref);
    }
  }
  CFScoped(const CFScoped &) = delete;
  CFScoped &operator=(const CFScoped &) = delete;
  CFScoped(CFScoped &&other) noexcept : ref(other.ref) { other.ref = nullptr; }
  CFScoped &operator=(CFScoped &&other) noexcept {
    if (this != &other) {
      if (ref) {
        CFRelease(ref);
      }
      ref = other.ref;
      other.ref = nullptr;
    }
    return *this;
  }
  explicit operator bool() const { return ref != nullptr; }
};

CFScoped<CFStringRef> ToCFString(std::string_view s) {
  return CFScoped<CFStringRef>(CFStringCreateWithBytes(
      kCFAllocatorDefault, reinterpret_cast<const UInt8 *>(s.data()),
      static_cast<CFIndex>(s.size()), kCFStringEncodingUTF8, false));
}

std::optional<std::string> FromCFString(CFStringRef str) {
  if (!str) {
    return std::nullopt;
  }
  const CFIndex len = CFStringGetLength(str);
  const CFIndex maxSize =
      CFStringGetMaximumSizeForEncoding(len, kCFStringEncodingUTF8) + 1;
  std::string out(static_cast<size_t>(maxSize), '\0');
  if (!CFStringGetCString(str, out.data(), maxSize, kCFStringEncodingUTF8)) {
    return std::nullopt;
  }
  out.resize(std::char_traits<char>::length(out.c_str()));
  return out;
}

bool IsKeychainUnavailable(OSStatus st) {
  return st == errSecNoSuchKeychain || st == errSecInteractionNotAllowed ||
         st == errSecNotAvailable || st == errSecAuthFailed ||
         st == errSecMissingEntitlement;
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

class MacCredentialStore final : public ICredentialStore {
public:
  explicit MacCredentialStore(std::optional<std::filesystem::path> fallbackDir)
      : m_fallbackDir(std::move(fallbackDir)) {}

  bool SaveSecret(std::string_view key, std::string_view value) override {
    if (key.empty()) {
      return false;
    }
    std::scoped_lock lock(m_mutex);

    auto service = ToCFString(kServiceName);
    auto account = ToCFString(key);
    CFScoped<CFDataRef> data(CFDataCreate(
        kCFAllocatorDefault, reinterpret_cast<const UInt8 *>(value.data()),
        static_cast<CFIndex>(value.size())));
    if (!service || !account || !data) {
      return false;
    }

    CFScoped<CFMutableDictionaryRef> query(CFDictionaryCreateMutable(
        kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks));
    if (!query) {
      return false;
    }
    CFDictionarySetValue(query.ref, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query.ref, kSecAttrService, service.ref);
    CFDictionarySetValue(query.ref, kSecAttrAccount, account.ref);

    CFScoped<CFMutableDictionaryRef> addDict(
        CFDictionaryCreateMutableCopy(kCFAllocatorDefault, 0, query.ref));
    if (!addDict) {
      return false;
    }
    CFDictionarySetValue(addDict.ref, kSecValueData, data.ref);
    CFDictionarySetValue(addDict.ref, kSecAttrAccessible,
                         kSecAttrAccessibleAfterFirstUnlock);

    OSStatus st = SecItemAdd(addDict.ref, nullptr);
    if (st == errSecDuplicateItem) {
      CFScoped<CFMutableDictionaryRef> updateDict(CFDictionaryCreateMutable(
          kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
          &kCFTypeDictionaryValueCallBacks));
      if (!updateDict) {
        return false;
      }
      CFDictionarySetValue(updateDict.ref, kSecValueData, data.ref);
      st = SecItemUpdate(query.ref, updateDict.ref);
    }

    if (st == errSecSuccess) {
      DeleteFallback(key);
      return true;
    }
    if (IsKeychainUnavailable(st) && m_fallbackDir) {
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

    auto service = ToCFString(kServiceName);
    auto account = ToCFString(key);
    if (!service || !account) {
      return std::nullopt;
    }

    CFScoped<CFMutableDictionaryRef> query(CFDictionaryCreateMutable(
        kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks));
    if (!query) {
      return std::nullopt;
    }
    CFDictionarySetValue(query.ref, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query.ref, kSecAttrService, service.ref);
    CFDictionarySetValue(query.ref, kSecAttrAccount, account.ref);
    CFDictionarySetValue(query.ref, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(query.ref, kSecMatchLimit, kSecMatchLimitOne);

    CFTypeRef result = nullptr;
    const OSStatus st = SecItemCopyMatching(query.ref, &result);
    if (st == errSecSuccess && result) {
      CFScoped<CFTypeRef> scopedResult(result);
      if (CFGetTypeID(result) != CFDataGetTypeID()) {
        return std::nullopt;
      }
      auto data = static_cast<CFDataRef>(result);
      const auto *ptr = reinterpret_cast<const char *>(CFDataGetBytePtr(data));
      const auto len = static_cast<size_t>(CFDataGetLength(data));
      return std::string(ptr ? ptr : "", len);
    }

    if ((IsKeychainUnavailable(st) || m_reducedSecurityFallback) &&
        m_fallbackDir) {
      if (IsKeychainUnavailable(st)) {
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

    auto service = ToCFString(kServiceName);
    auto account = ToCFString(key);
    if (!service || !account) {
      return false;
    }

    CFScoped<CFMutableDictionaryRef> query(CFDictionaryCreateMutable(
        kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks));
    if (!query) {
      return false;
    }
    CFDictionarySetValue(query.ref, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query.ref, kSecAttrService, service.ref);
    CFDictionarySetValue(query.ref, kSecAttrAccount, account.ref);

    const OSStatus st = SecItemDelete(query.ref);
    if (st == errSecSuccess || st == errSecItemNotFound) {
      DeleteFallback(key);
      return true;
    }
    if (IsKeychainUnavailable(st) && m_fallbackDir) {
      m_reducedSecurityFallback = true;
      return DeleteFallback(key);
    }
    return false;
  }

  bool ClearPrefix(std::string_view prefix) override {
    std::scoped_lock lock(m_mutex);

    auto service = ToCFString(kServiceName);
    if (!service) {
      return false;
    }

    CFScoped<CFMutableDictionaryRef> query(CFDictionaryCreateMutable(
        kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks));
    if (!query) {
      return false;
    }
    CFDictionarySetValue(query.ref, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query.ref, kSecAttrService, service.ref);
    CFDictionarySetValue(query.ref, kSecReturnAttributes, kCFBooleanTrue);
    CFDictionarySetValue(query.ref, kSecMatchLimit, kSecMatchLimitAll);

    CFTypeRef result = nullptr;
    const OSStatus st = SecItemCopyMatching(query.ref, &result);
    if (st == errSecItemNotFound) {
      ClearFallbackPrefix(prefix);
      return true;
    }
    if (st != errSecSuccess) {
      if (IsKeychainUnavailable(st) && m_fallbackDir) {
        m_reducedSecurityFallback = true;
        return ClearFallbackPrefix(prefix);
      }
      return false;
    }

    CFScoped<CFTypeRef> scopedResult(result);
    if (!result || CFGetTypeID(result) != CFArrayGetTypeID()) {
      return false;
    }

    bool allOk = true;
    auto arr = static_cast<CFArrayRef>(result);
    const CFIndex count = CFArrayGetCount(arr);
    for (CFIndex i = 0; i < count; ++i) {
      const void *elem = CFArrayGetValueAtIndex(arr, i);
      if (!elem || CFGetTypeID(elem) != CFDictionaryGetTypeID()) {
        continue;
      }
      auto dict = static_cast<CFDictionaryRef>(elem);
      const void *acctVal = CFDictionaryGetValue(dict, kSecAttrAccount);
      if (!acctVal || CFGetTypeID(acctVal) != CFStringGetTypeID()) {
        continue;
      }
      auto acctStr = FromCFString(static_cast<CFStringRef>(acctVal));
      if (!acctStr || !acctStr->starts_with(prefix)) {
        continue;
      }
      auto acctCf = ToCFString(*acctStr);
      if (!acctCf) {
        allOk = false;
        continue;
      }
      CFScoped<CFMutableDictionaryRef> delQuery(CFDictionaryCreateMutable(
          kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
          &kCFTypeDictionaryValueCallBacks));
      if (!delQuery) {
        allOk = false;
        continue;
      }
      CFDictionarySetValue(delQuery.ref, kSecClass, kSecClassGenericPassword);
      CFDictionarySetValue(delQuery.ref, kSecAttrService, service.ref);
      CFDictionarySetValue(delQuery.ref, kSecAttrAccount, acctCf.ref);
      const OSStatus delSt = SecItemDelete(delQuery.ref);
      if (delSt != errSecSuccess && delSt != errSecItemNotFound) {
        allOk = false;
      }
    }

    ClearFallbackPrefix(prefix);
    return allOk;
  }

  bool IsReducedSecurityFallback() const override {
    std::scoped_lock lock(m_mutex);
    return m_reducedSecurityFallback;
  }

private:
  bool SaveFallback(std::string_view key, std::string_view value) {
    if (!m_fallbackDir) {
      return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(*m_fallbackDir, ec);
    if (ec) {
      return false;
    }
    ::chmod(m_fallbackDir->c_str(), 0700);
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
    ::chmod(tmp.c_str(), 0600);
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
  return std::make_unique<MacCredentialStore>(std::move(fallbackDir));
}

} // namespace Platform
