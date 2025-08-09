#pragma once
#include <memory>
#include <span>
#include <stop_token>
#include <system_error>
#include <vector>
#include <cstddef>
#include <functional>
#include <string_view>
#include "serial/types.hpp"
#include "serial/error.hpp"

namespace serial {
inline namespace v1 {

class Port {
public:
  Port();
  ~Port();

  Port(const Port&) = delete;
  Port& operator=(const Port&) = delete;
  Port(Port&&) noexcept;
  Port& operator=(Port&&) noexcept;

  void open(const OpenOptions& opts);                       // throws
  void open(const OpenOptions& opts, std::error_code& ec) noexcept; // no-throw

  bool is_open() const noexcept;
  void close() noexcept;

  // Blocking (bounded by timeouts)
  std::size_t read(std::span<std::byte> dst, std::error_code& ec) noexcept;
  std::size_t write(std::span<const std::byte> src, std::error_code& ec) noexcept;

  using read_callback = std::function<void(std::span<const std::byte>, std::error_code)>;
  void start_async_read(read_callback cb, std::stop_token st);

  void configure(const OpenOptions& opts, std::error_code& ec) noexcept;

  // Optional: later we can add static std::vector<std::wstring> list_ports(...)

private:
  struct impl;
  std::unique_ptr<impl> p_;
};

} // namespace v1
} // namespace serial