#pragma once

#include "imfw/ui/feedback.h"

#include <imgui.h>

namespace imfw::detail {

[[nodiscard]] ImVec4 StatusColor(ui::Status status) noexcept;

} // namespace imfw::detail
