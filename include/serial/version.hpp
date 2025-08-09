#pragma once
#include <string_view>

namespace serial {
inline namespace v1 {
constexpr std::string_view version_string() noexcept { return "0.1.0"; }
} // namespace v1
} // namespace serial