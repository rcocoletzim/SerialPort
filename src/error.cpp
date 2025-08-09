#include "serial/error.hpp"
#include <string>

namespace serial {
inline namespace v1 {

class serial_error_category : public std::error_category {
public:
  const char* name() const noexcept override { return "serial"; }
  std::string message(int ev) const override {
    switch (static_cast<errc>(ev)) {
      case errc::ok: return "ok";
      case errc::not_open: return "port not open";
      case errc::invalid_option: return "invalid option";
      case errc::io_error: return "I/O error";
    }
    return "unknown serial error";
  }
};

const std::error_category& error_category() noexcept {
  static serial_error_category cat;
  return cat;
}

} // namespace v1
} // namespace serial