#include <iostream>
#include <vector>
#include <string>
#include <system_error>
#include <span>
#include "serial/port.hpp"

using namespace serial::v1;

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "Usage: serial_echo <COMx> [baud]\n";
    return 1;
  }
  std::wstring port;
  {
    // quick convert ASCII argv to wide
    std::string s(argv[1]);
    port.assign(s.begin(), s.end());
  }
  OpenOptions opts;
  opts.port = port;
  if (argc >= 3) opts.baud = static_cast<unsigned>(std::stoul(argv[2]));

  Port p;
  try {
    p.open(opts);
  } catch (const std::system_error& e) {
    std::cerr << "open failed: " << e.what() << "\n";
    return 2;
  }

  std::cout << "Opened. Type lines; Ctrl+C to exit.\n";
  std::string line;
  std::vector<std::byte> rx(4096);

  // async reader that prints incoming bytes as hex-size and also as text
  std::stop_source stop;
  p.start_async_read([&](std::span<const std::byte> data, std::error_code ec){
    if (ec) { std::cerr << "read error: " << ec.message() << "\n"; return; }
    if (!data.empty()) {
      std::string s(reinterpret_cast<const char*>(data.data()), data.size());
      std::cout << "[RX] " << s << std::flush;
    }
  }, stop.get_token());

  while (std::getline(std::cin, line)) {
    line.push_back('\n');
    std::error_code ec;
    p.write(std::as_bytes(std::span(line.data(), line.size())), ec);
    if (ec) { std::cerr << "write error: " << ec.message() << "\n"; break; }
  }

  stop.request_stop();
  p.close();
  return 0;
}