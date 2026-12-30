#pragma once

#include <stdexcept>
#include <string_view>

namespace imfw::detail {

[[nodiscard]] inline bool IsValidIniIdentifier(std::string_view id) noexcept {
    return !id.empty() && id.find_first_of("=\r\n") == std::string_view::npos;
}

inline void RequireValidIniIdentifier(std::string_view id, const char* invalidMsg) {
    if (!IsValidIniIdentifier(id)) {
        throw std::invalid_argument(invalidMsg);
    }
}

} // namespace imfw::detail
