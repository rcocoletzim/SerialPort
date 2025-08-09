#pragma once
#include <system_error>

namespace serial {
inline namespace v1 {

enum class errc {
  ok = 0,
  not_open,
  invalid_option,
  io_error,
};

const std::error_category& error_category() noexcept;

inline std::error_code make_error_code(errc e) noexcept {
  return {static_cast<int>(e), error_category()};
}

} // namespace v1
} // namespace serial

namespace std {
  template<> struct is_error_code_enum<serial::v1::errc> : true_type {};
}