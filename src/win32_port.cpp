#include "serial/port.hpp"

#ifdef _WIN32
  #define NOMINMAX
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>
  #include <string>
  #include <vector>
  #include <thread>
  #include <atomic>
  #include <cassert>
#endif

namespace serial {
inline namespace v1 {

#ifdef _WIN32

static std::wstring normalize_port_name(const std::wstring& in) {
  // COM1..COM9 can be opened as L"COMx"; COM10+ must be \\ . \\ COMx
  if (in.rfind(L"\\\\.\\", 0) == 0) return in; // already normalized
  // crude check for COM<number>
  if (in.rfind(L"COM", 0) == 0 && in.size() > 3) return L"\\\\.\\" + in;
  return in; // Let CreateFileW fail if weird
}

struct Port::impl {
  HANDLE h = INVALID_HANDLE_VALUE;
  HANDLE evt_read = NULL;      // event for OVERLAPPED read
  OVERLAPPED ov_read{};
  std::jthread reader;
  std::atomic<bool> reading{false};
  DWORD read_timeout_ms = 50;

  void reset_overlapped() {
    ZeroMemory(&ov_read, sizeof(ov_read));
    ov_read.hEvent = evt_read;
  }
};

Port::Port() : p_(std::make_unique<impl>()) {}
Port::~Port() { close(); }

Port::Port(Port&& other) noexcept : p_(std::move(other.p_)) {}
Port& Port::operator=(Port&& other) noexcept { p_ = std::move(other.p_); return *this; }

bool Port::is_open() const noexcept {
  return p_ && p_->h != INVALID_HANDLE_VALUE;
}

void Port::open(const OpenOptions& opts) { std::error_code ec; open(opts, ec); if (ec) throw std::system_error(ec); }

void Port::open(const OpenOptions& opts, std::error_code& ec) noexcept {
  close();
  ec.clear();

  std::wstring port = normalize_port_name(opts.port);
  HANDLE h = CreateFileW(
      port.c_str(),
      GENERIC_READ | GENERIC_WRITE,
      0, nullptr,
      OPEN_EXISTING,
      FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED,
      nullptr);

  if (h == INVALID_HANDLE_VALUE) { ec = std::error_code(GetLastError(), std::system_category()); return; }

  // Configure driver buffers
  SetupComm(h, static_cast<DWORD>(opts.rx_buffer), static_cast<DWORD>(opts.rx_buffer));

  // Clear old state
  PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR | PURGE_RXABORT | PURGE_TXABORT);

  // Timeouts
  COMMTIMEOUTS to{};
  to.ReadIntervalTimeout = opts.read_timeout.count();
  to.ReadTotalTimeoutMultiplier = 0;
  to.ReadTotalTimeoutConstant = opts.read_timeout.count();
  to.WriteTotalTimeoutMultiplier = 0;
  to.WriteTotalTimeoutConstant = 0;
  if (!SetCommTimeouts(h, &to)) { ec = std::error_code(GetLastError(), std::system_category()); CloseHandle(h); return; }

  // DCB (baud, parity, stop bits, etc.)
  DCB dcb{}; dcb.DCBlength = sizeof(DCB);
  if (!GetCommState(h, &dcb)) { ec = std::error_code(GetLastError(), std::system_category()); CloseHandle(h); return; }
  dcb.BaudRate = opts.baud;
  dcb.ByteSize = opts.data_bits;
  switch (opts.parity) {
    case Parity::none:  dcb.Parity = NOPARITY; dcb.fParity = FALSE; break;
    case Parity::odd:   dcb.Parity = ODDPARITY; dcb.fParity = TRUE; break;
    case Parity::even:  dcb.Parity = EVENPARITY; dcb.fParity = TRUE; break;
    case Parity::mark:  dcb.Parity = MARKPARITY; dcb.fParity = TRUE; break;
    case Parity::space: dcb.Parity = SPACEPARITY; dcb.fParity = TRUE; break;
  }
  switch (opts.stop_bits) {
    case StopBits::one:            dcb.StopBits = ONESTOPBIT; break;
    case StopBits::one_point_five: dcb.StopBits = ONE5STOPBITS; break;
    case StopBits::two:            dcb.StopBits = TWOSTOPBITS; break;
  }
  // Flow control
  dcb.fOutxCtsFlow = FALSE; dcb.fRtsControl = RTS_CONTROL_DISABLE;
  dcb.fInX = FALSE; dcb.fOutX = FALSE;
  if (opts.flow == FlowControl::rts_cts) { dcb.fOutxCtsFlow = TRUE; dcb.fRtsControl = RTS_CONTROL_HANDSHAKE; }
  else if (opts.flow == FlowControl::xon_xoff) { dcb.fInX = TRUE; dcb.fOutX = TRUE; }

  if (!SetCommState(h, &dcb)) { ec = std::error_code(GetLastError(), std::system_category()); CloseHandle(h); return; }

  // Save
  p_->h = h;
  p_->read_timeout_ms = static_cast<DWORD>(opts.read_timeout.count());

  // Create event for overlapped read
  p_->evt_read = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!p_->evt_read) { ec = std::error_code(GetLastError(), std::system_category()); close(); return; }
  p_->reset_overlapped();
}

void Port::close() noexcept {
  if (!p_) return;
  if (p_->reading.load()) {
    // Request stop and cancel I/O
    if (p_->reader.joinable()) p_->reader.request_stop();
    if (p_->h != INVALID_HANDLE_VALUE) CancelIoEx(p_->h, &p_->ov_read);
    if (p_->reader.joinable()) p_->reader.join();
    p_->reading.store(false);
  }
  if (p_->evt_read) { CloseHandle(p_->evt_read); p_->evt_read = NULL; }
  if (p_->h != INVALID_HANDLE_VALUE) { CloseHandle(p_->h); p_->h = INVALID_HANDLE_VALUE; }
}

std::size_t Port::read(std::span<std::byte> dst, std::error_code& ec) noexcept {
  ec.clear();
  if (!is_open()) { ec = make_error_code(errc::not_open); return 0; }
  if (dst.empty()) return 0;

  DWORD nread = 0;
  ResetEvent(p_->evt_read);
  p_->reset_overlapped();
  BOOL ok = ReadFile(p_->h, dst.data(), static_cast<DWORD>(dst.size()), &nread, &p_->ov_read);
  if (!ok) {
    DWORD le = GetLastError();
    if (le == ERROR_IO_PENDING) {
      DWORD wr = WaitForSingleObject(p_->evt_read, p_->read_timeout_ms);
      if (wr == WAIT_OBJECT_0) {
        if (!GetOverlappedResult(p_->h, &p_->ov_read, &nread, FALSE)) {
          ec = std::error_code(GetLastError(), std::system_category());
          return 0;
        }
      } else if (wr == WAIT_TIMEOUT) {
        // timeout → 0 bytes, no error
        return 0;
      } else {
        ec = std::error_code(GetLastError(), std::system_category());
        return 0;
      }
    } else {
      ec = std::error_code(le, std::system_category());
      return 0;
    }
  }
  return static_cast<std::size_t>(nread);
}

std::size_t Port::write(std::span<const std::byte> src, std::error_code& ec) noexcept {
  ec.clear();
  if (!is_open()) { ec = make_error_code(errc::not_open); return 0; }
  if (src.empty()) return 0;
  DWORD nwritten = 0;
  OVERLAPPED ov{}; ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!ov.hEvent) { ec = std::error_code(GetLastError(), std::system_category()); return 0; }
  BOOL ok = WriteFile(p_->h, src.data(), static_cast<DWORD>(src.size()), &nwritten, &ov);
  if (!ok) {
    DWORD le = GetLastError();
    if (le == ERROR_IO_PENDING) {
      DWORD wr = WaitForSingleObject(ov.hEvent, INFINITE);
      if (wr == WAIT_OBJECT_0) {
        if (!GetOverlappedResult(p_->h, &ov, &nwritten, FALSE)) {
          ec = std::error_code(GetLastError(), std::system_category());
          CloseHandle(ov.hEvent);
          return 0;
        }
      } else {
        ec = std::error_code(GetLastError(), std::system_category());
        CloseHandle(ov.hEvent);
        return 0;
      }
    } else {
      ec = std::error_code(le, std::system_category());
      CloseHandle(ov.hEvent);
      return 0;
    }
  }
  CloseHandle(ov.hEvent);
  return static_cast<std::size_t>(nwritten);
}

void Port::start_async_read(read_callback cb, std::stop_token st) {
  if (!is_open() || p_->reading.load()) return;
  p_->reading.store(true);
  p_->reader = std::jthread([this, cb](std::stop_token stoken){
    std::vector<std::byte> buf(4096);
    while (!stoken.stop_requested()) {
      std::error_code ec;
      auto n = this->read(std::span<std::byte>(buf.data(), buf.size()), ec);
      if (ec) { cb(std::span<const std::byte>(), ec); break; }
      if (n > 0) { cb(std::span<const std::byte>(buf.data(), n), {}); }
      // If n==0, it was a timeout → loop again
    }
    p_->reading.store(false);
  }, st);
}

void Port::configure(const OpenOptions& opts, std::error_code& ec) noexcept {
  ec.clear();
  if (!is_open()) { ec = make_error_code(errc::not_open); return; }
  DCB dcb{}; dcb.DCBlength = sizeof(DCB);
  if (!GetCommState(p_->h, &dcb)) { ec = std::error_code(GetLastError(), std::system_category()); return; }
  dcb.BaudRate = opts.baud;
  dcb.ByteSize = opts.data_bits;
  switch (opts.parity) {
    case Parity::none:  dcb.Parity = NOPARITY; dcb.fParity = FALSE; break;
    case Parity::odd:   dcb.Parity = ODDPARITY; dcb.fParity = TRUE; break;
    case Parity::even:  dcb.Parity = EVENPARITY; dcb.fParity = TRUE; break;
    case Parity::mark:  dcb.Parity = MARKPARITY; dcb.fParity = TRUE; break;
    case Parity::space: dcb.Parity = SPACEPARITY; dcb.fParity = TRUE; break;
  }
  switch (opts.stop_bits) {
    case StopBits::one:            dcb.StopBits = ONESTOPBIT; break;
    case StopBits::one_point_five: dcb.StopBits = ONE5STOPBITS; break;
    case StopBits::two:            dcb.StopBits = TWOSTOPBITS; break;
  }
  dcb.fOutxCtsFlow = FALSE; dcb.fRtsControl = RTS_CONTROL_DISABLE;
  dcb.fInX = FALSE; dcb.fOutX = FALSE;
  if (opts.flow == FlowControl::rts_cts) { dcb.fOutxCtsFlow = TRUE; dcb.fRtsControl = RTS_CONTROL_HANDSHAKE; }
  else if (opts.flow == FlowControl::xon_xoff) { dcb.fInX = TRUE; dcb.fOutX = TRUE; }

  if (!SetCommState(p_->h, &dcb)) { ec = std::error_code(GetLastError(), std::system_category()); return; }

  // Update timeouts too
  COMMTIMEOUTS to{};
  to.ReadIntervalTimeout = opts.read_timeout.count();
  to.ReadTotalTimeoutMultiplier = 0;
  to.ReadTotalTimeoutConstant = opts.read_timeout.count();
  to.WriteTotalTimeoutMultiplier = 0;
  to.WriteTotalTimeoutConstant = 0;
  if (!SetCommTimeouts(p_->h, &to)) { ec = std::error_code(GetLastError(), std::system_category()); return; }
  p_->read_timeout_ms = static_cast<DWORD>(opts.read_timeout.count());
}

#else
// Non-Windows placeholder
Port::Port() {}
Port::~Port() {}
Port::Port(Port&&) noexcept = default; Port& Port::operator=(Port&&) noexcept = default;
void Port::open(const OpenOptions&, std::error_code& ec) noexcept { ec = make_error_code(errc::io_error); }
void Port::open(const OpenOptions&) { throw std::system_error(make_error_code(errc::io_error)); }
bool Port::is_open() const noexcept { return false; }
void Port::close() noexcept {}
std::size_t Port::read(std::span<std::byte>, std::error_code& ec) noexcept { ec = make_error_code(errc::io_error); return 0; }
std::size_t Port::write(std::span<const std::byte>, std::error_code& ec) noexcept { ec = make_error_code(errc::io_error); return 0; }
void Port::start_async_read(read_callback, std::stop_token) {}
void Port::configure(const OpenOptions&, std::error_code& ec) noexcept { ec = make_error_code(errc::io_error); }
#endif

} // namespace v1
} // namespace serial