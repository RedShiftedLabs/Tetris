#pragma once

#include <string_view>

namespace Platform {

[[nodiscard]] bool IsAllowedExternalUrl(std::string_view url,
                                        bool allowLocalhostHttp);
[[nodiscard]] bool IsAllowedExternalUrl(std::string_view url);
[[nodiscard]] bool OpenExternalUrl(std::string_view url);

} // namespace Platform
