#pragma once
#include <chrono>
#include <cstdint>
#include <span>
#include <string>

namespace serial {
inline namespace v1 {

enum class Parity { none, odd, even, mark, space };
enum class StopBits { one, one_point_five, two };
enum class FlowControl { none, rts_cts, xon_xoff };

struct OpenOptions {
  std::wstring port;                 // L"COM3" or L"\\\\.\\COM12"
  std::uint32_t baud = 115200;
  Parity parity = Parity::none;
  std::uint8_t data_bits = 8;        // 5..8
  StopBits stop_bits = StopBits::one;
  FlowControl flow = FlowControl::none;
  std::chrono::milliseconds read_timeout{50}; // SetCommTimeouts
  std::size_t rx_buffer = 64 * 1024;          // SetupComm driver buffer
};

} // namespace v1
} // namespace serial