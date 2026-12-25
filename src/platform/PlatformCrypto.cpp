#include "PlatformCrypto.h"

#include <algorithm>
#include <curl/curl.h>
#include <limits>
#include <memory>

#if defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#include <Security/SecRandom.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif

namespace Platform {

namespace {
constexpr char kBase64UrlAlphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

constexpr int8_t kBase64UrlDecodeTable[256] = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, 62, -1, -1, 52, 53, 54, 55, 56, 57, 58, 59, 60,
    61, -1, -1, -1, -1, -1, -1, -1, 0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10,
    11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, -1, -1, -1, -1,
    63, -1, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42,
    43, 44, 45, 46, 47, 48, 49, 50, 51, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, -1, -1, -1, -1, -1, -1, -1};

std::span<const uint8_t> AsBytes(std::string_view text) {
  return {reinterpret_cast<const uint8_t *>(text.data()), text.size()};
}
} // namespace

std::array<uint8_t, 32> Sha256(std::span<const uint8_t> data) {
  std::array<uint8_t, 32> digest{};

#if defined(__APPLE__)
  CC_SHA256_CTX ctx{};
  CC_SHA256_Init(&ctx);
  size_t offset = 0;
  constexpr size_t kMaxChunk =
      static_cast<size_t>(std::numeric_limits<CC_LONG>::max());
  while (offset < data.size()) {
    const size_t chunk = std::min(data.size() - offset, kMaxChunk);
    CC_SHA256_Update(&ctx, data.data() + offset, static_cast<CC_LONG>(chunk));
    offset += chunk;
  }
  CC_SHA256_Final(digest.data(), &ctx);

#elif defined(_WIN32)
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >=
      0) {
    if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) >= 0) {
      size_t offset = 0;
      constexpr size_t kMaxChunk =
          static_cast<size_t>(std::numeric_limits<ULONG>::max());
      bool ok = true;
      while (offset < data.size() && ok) {
        const size_t chunk = std::min(data.size() - offset, kMaxChunk);
        ok = BCryptHashData(hash, const_cast<PUCHAR>(data.data() + offset),
                            static_cast<ULONG>(chunk), 0) >= 0;
        offset += chunk;
      }
      if (ok) {
        BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()),
                         0);
      }
      BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
  }

#else
  std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(
      EVP_MD_CTX_new(), EVP_MD_CTX_free);
  if (ctx && EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) == 1) {
    if (!data.empty()) {
      EVP_DigestUpdate(ctx.get(), data.data(), data.size());
    }
    unsigned int outLen = 0;
    EVP_DigestFinal_ex(ctx.get(), digest.data(), &outLen);
  }
#endif

  return digest;
}

std::array<uint8_t, 32> Sha256(std::string_view text) {
  return Sha256(AsBytes(text));
}

std::string Sha256Hex(std::span<const uint8_t> data) {
  static constexpr char kHex[] = "0123456789abcdef";
  const auto digest = Sha256(data);
  std::string out;
  out.resize(digest.size() * 2);
  for (size_t i = 0; i < digest.size(); ++i) {
    out[i * 2] = kHex[(digest[i] >> 4) & 0x0Fu];
    out[i * 2 + 1] = kHex[digest[i] & 0x0Fu];
  }
  return out;
}

std::string Sha256Hex(std::string_view text) {
  return Sha256Hex(AsBytes(text));
}

bool RandomBytes(std::span<uint8_t> out) {
  if (out.empty()) {
    return true;
  }

#if defined(__APPLE__)
  return SecRandomCopyBytes(kSecRandomDefault, out.size(), out.data()) ==
         errSecSuccess;

#elif defined(_WIN32)
  size_t offset = 0;
  constexpr size_t kMaxChunk =
      static_cast<size_t>(std::numeric_limits<ULONG>::max());
  while (offset < out.size()) {
    const size_t chunk = std::min(out.size() - offset, kMaxChunk);
    if (BCryptGenRandom(nullptr, out.data() + offset, static_cast<ULONG>(chunk),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
      return false;
    }
    offset += chunk;
  }
  return true;

#else
  size_t offset = 0;
  constexpr size_t kMaxChunk =
      static_cast<size_t>(std::numeric_limits<int>::max());
  while (offset < out.size()) {
    const size_t chunk = std::min(out.size() - offset, kMaxChunk);
    if (RAND_bytes(out.data() + offset, static_cast<int>(chunk)) != 1) {
      return false;
    }
    offset += chunk;
  }
  return true;
#endif
}

std::string Base64UrlEncode(std::span<const uint8_t> data) {
  if (data.empty()) {
    return {};
  }
  std::string out;
  out.reserve(((data.size() + 2) / 3) * 4);

  size_t i = 0;
  while (i + 3 <= data.size()) {
    const uint32_t triple = (static_cast<uint32_t>(data[i]) << 16) |
                            (static_cast<uint32_t>(data[i + 1]) << 8) |
                            static_cast<uint32_t>(data[i + 2]);
    out.push_back(kBase64UrlAlphabet[(triple >> 18) & 0x3Fu]);
    out.push_back(kBase64UrlAlphabet[(triple >> 12) & 0x3Fu]);
    out.push_back(kBase64UrlAlphabet[(triple >> 6) & 0x3Fu]);
    out.push_back(kBase64UrlAlphabet[triple & 0x3Fu]);
    i += 3;
  }

  const size_t rem = data.size() - i;
  if (rem == 1) {
    const uint32_t val = static_cast<uint32_t>(data[i]) << 16;
    out.push_back(kBase64UrlAlphabet[(val >> 18) & 0x3Fu]);
    out.push_back(kBase64UrlAlphabet[(val >> 12) & 0x3Fu]);
  } else if (rem == 2) {
    const uint32_t val = (static_cast<uint32_t>(data[i]) << 16) |
                         (static_cast<uint32_t>(data[i + 1]) << 8);
    out.push_back(kBase64UrlAlphabet[(val >> 18) & 0x3Fu]);
    out.push_back(kBase64UrlAlphabet[(val >> 12) & 0x3Fu]);
    out.push_back(kBase64UrlAlphabet[(val >> 6) & 0x3Fu]);
  }

  return out;
}

std::string Base64UrlEncode(std::string_view text) {
  return Base64UrlEncode(AsBytes(text));
}

std::optional<std::vector<uint8_t>> Base64UrlDecode(std::string_view encoded) {
  if (encoded.empty()) {
    return std::vector<uint8_t>{};
  }
  const size_t mod = encoded.size() % 4;
  if (mod == 1) {
    return std::nullopt;
  }

  std::vector<uint8_t> out;
  out.reserve((encoded.size() * 3) / 4);

  size_t i = 0;
  while (i + 4 <= encoded.size()) {
    const int8_t a =
        kBase64UrlDecodeTable[static_cast<uint8_t>(encoded[i])];
    const int8_t b =
        kBase64UrlDecodeTable[static_cast<uint8_t>(encoded[i + 1])];
    const int8_t c =
        kBase64UrlDecodeTable[static_cast<uint8_t>(encoded[i + 2])];
    const int8_t d =
        kBase64UrlDecodeTable[static_cast<uint8_t>(encoded[i + 3])];
    if (a < 0 || b < 0 || c < 0 || d < 0) {
      return std::nullopt;
    }
    const uint32_t triple = (static_cast<uint32_t>(a) << 18) |
                            (static_cast<uint32_t>(b) << 12) |
                            (static_cast<uint32_t>(c) << 6) |
                            static_cast<uint32_t>(d);
    out.push_back(static_cast<uint8_t>((triple >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((triple >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(triple & 0xFFu));
    i += 4;
  }

  if (mod == 2) {
    const int8_t a =
        kBase64UrlDecodeTable[static_cast<uint8_t>(encoded[i])];
    const int8_t b =
        kBase64UrlDecodeTable[static_cast<uint8_t>(encoded[i + 1])];
    if (a < 0 || b < 0 || (b & 0x0Fu) != 0) {
      return std::nullopt;
    }
    const uint32_t val =
        (static_cast<uint32_t>(a) << 6) | static_cast<uint32_t>(b);
    out.push_back(static_cast<uint8_t>((val >> 4) & 0xFFu));
  } else if (mod == 3) {
    const int8_t a =
        kBase64UrlDecodeTable[static_cast<uint8_t>(encoded[i])];
    const int8_t b =
        kBase64UrlDecodeTable[static_cast<uint8_t>(encoded[i + 1])];
    const int8_t c =
        kBase64UrlDecodeTable[static_cast<uint8_t>(encoded[i + 2])];
    if (a < 0 || b < 0 || c < 0 || (c & 0x03u) != 0) {
      return std::nullopt;
    }
    const uint32_t val = (static_cast<uint32_t>(a) << 12) |
                         (static_cast<uint32_t>(b) << 6) |
                         static_cast<uint32_t>(c);
    out.push_back(static_cast<uint8_t>((val >> 10) & 0xFFu));
    out.push_back(static_cast<uint8_t>((val >> 2) & 0xFFu));
  }

  return out;
}

bool CurlSupportsWebSockets() {
  const curl_version_info_data *info = curl_version_info(CURLVERSION_NOW);
  if (!info || !info->protocols) {
    return false;
  }
  bool hasWs = false;
  bool hasWss = false;
  bool hasHttps = false;
  for (const char *const *p = info->protocols; *p != nullptr; ++p) {
    const std::string_view proto(*p);
    if (proto == "ws") {
      hasWs = true;
    } else if (proto == "wss") {
      hasWss = true;
    } else if (proto == "https") {
      hasHttps = true;
    }
  }
  return hasWs && hasWss && hasHttps;
}

} // namespace Platform
