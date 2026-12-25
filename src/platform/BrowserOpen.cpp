#include "BrowserOpen.h"

#include <SDL3/SDL_misc.h>

#include <cctype>
#include <cstdint>
#include <string>

namespace Platform {

namespace {

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (size_t i = 0; i < a.size(); ++i) {
    const unsigned char ca = static_cast<unsigned char>(a[i]);
    const unsigned char cb = static_cast<unsigned char>(b[i]);
    if (std::tolower(ca) != std::tolower(cb)) {
      return false;
    }
  }
  return true;
}

bool IsValidPort(std::string_view portStr) {
  if (portStr.empty() || portStr.size() > 5) {
    return false;
  }
  uint32_t port = 0;
  for (unsigned char c : portStr) {
    if (c < '0' || c > '9') {
      return false;
    }
    port = port * 10u + static_cast<uint32_t>(c - '0');
  }
  return port >= 1u && port <= 65535u;
}

bool IsSafeUrlChars(std::string_view url) {
  if (url.empty() || url.size() > 8192) {
    return false;
  }
  for (unsigned char c : url) {
    // Reject control characters, whitespace, quotes, and angle brackets.
    if (c <= 0x20 || c == 0x7F || c == '"' || c == '<' || c == '>' ||
        c == '\\') {
      return false;
    }
  }
  return true;
}

bool ValidateLocalhostAuthority(std::string_view authority) {
  std::string_view host;
  std::string_view rest;
  if (authority.starts_with("127.0.0.1")) {
    host = "127.0.0.1";
    rest = authority.substr(host.size());
  } else if (authority.starts_with("[::1]")) {
    host = "[::1]";
    rest = authority.substr(host.size());
  } else {
    return false;
  }

  if (rest.empty()) {
    return true;
  }
  if (!rest.starts_with(':')) {
    return false;
  }
  return IsValidPort(rest.substr(1));
}

bool ValidateHttpsAuthority(std::string_view authority) {
  if (authority.empty() || authority.find('@') != std::string_view::npos) {
    return false;
  }

  std::string_view host = authority;
  if (authority.starts_with('[')) {
    const size_t closeBracket = authority.find(']');
    if (closeBracket == std::string_view::npos || closeBracket <= 1) {
      return false;
    }
    const std::string_view after = authority.substr(closeBracket + 1);
    if (!after.empty()) {
      if (!after.starts_with(':') || !IsValidPort(after.substr(1))) {
        return false;
      }
    }
    return true;
  }

  const size_t colon = authority.find(':');
  if (colon != std::string_view::npos) {
    host = authority.substr(0, colon);
    if (!IsValidPort(authority.substr(colon + 1))) {
      return false;
    }
  }

  if (host.empty() || host.starts_with('.') || host.ends_with('.')) {
    return false;
  }
  for (unsigned char c : host) {
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '.';
    if (!ok) {
      return false;
    }
  }
  return true;
}

} // namespace

bool IsAllowedExternalUrl(std::string_view url, bool allowLocalhostHttp) {
  if (!IsSafeUrlChars(url)) {
    return false;
  }

  const size_t schemeEnd = url.find("://");
  if (schemeEnd == std::string_view::npos || schemeEnd == 0) {
    return false;
  }

  const std::string_view scheme = url.substr(0, schemeEnd);
  const std::string_view afterScheme = url.substr(schemeEnd + 3);
  const size_t authEnd = afterScheme.find_first_of("/?#");
  const std::string_view authority =
      authEnd == std::string_view::npos ? afterScheme
                                        : afterScheme.substr(0, authEnd);

  if (EqualsIgnoreCase(scheme, "https")) {
    return ValidateHttpsAuthority(authority);
  }
  if (allowLocalhostHttp && EqualsIgnoreCase(scheme, "http")) {
    return ValidateLocalhostAuthority(authority);
  }
  return false;
}

bool IsAllowedExternalUrl(std::string_view url) {
#ifdef TETRIS_ALLOW_LOCALHOST_OAUTH
  return IsAllowedExternalUrl(url, true);
#else
  return IsAllowedExternalUrl(url, false);
#endif
}

bool OpenExternalUrl(std::string_view url) {
  if (!IsAllowedExternalUrl(url)) {
    return false;
  }
  const std::string owned(url);
  return SDL_OpenURL(owned.c_str());
}

} // namespace Platform
