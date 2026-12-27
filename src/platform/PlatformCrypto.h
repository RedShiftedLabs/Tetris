#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Platform {

[[nodiscard]] std::array<uint8_t, 32> Sha256(std::span<const uint8_t> data);
[[nodiscard]] std::array<uint8_t, 32> Sha256(std::string_view text);
[[nodiscard]] std::string Sha256Hex(std::span<const uint8_t> data);
[[nodiscard]] std::string Sha256Hex(std::string_view text);

[[nodiscard]] bool RandomBytes(std::span<uint8_t> out);

[[nodiscard]] std::string Base64UrlEncode(std::span<const uint8_t> data);
[[nodiscard]] std::string Base64UrlEncode(std::string_view text);
[[nodiscard]] std::optional<std::vector<uint8_t>>
Base64UrlDecode(std::string_view encoded);

[[nodiscard]] bool CurlSupportsWebSockets();

} // namespace Platform
