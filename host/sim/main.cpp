// SPDX-License-Identifier: GPL-3.0-or-later
//
// osc_sim: the firmware's OSC core on the host, listening on TCP, so a
// host such as SlotPilot can be tried without a board. Pins are simulated;
// commands typed on stdin change the inputs:
//
//   p <pin>        a car passes: the pin goes low for 3 ms
//   l <pin>        the pin goes low (and stays)
//   h <pin>        the pin goes high
//   b              the board's button: someone acts at the device
//   q              quit
//
// A line typed that begins with `C` or `A` goes to the device as on a
// serial link, its checksum added, and its answers are printed: e.g.
// `C1 HELLO 1`, or `UPDATE …`, which only a serial link may send. The
// device has OSC's radio settings and own operation, keeps up to two TCP
// connections, and takes firmware images into memory; RESTART and
// UPDATE APPLY start it afresh (a new boot; name, settings and the own
// operation's configuration kept; an applied image runs on trial).
//
// Usage: osc_sim [port]   (default 7350)

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "osc/device.hpp"
#include "osc/fakes.hpp"
#include "osc/line.hpp"
#include "osc/line_reader.hpp"
#include "osc/settings.hpp"

using osc::Level;
using osc::Micros;

namespace {

Micros now_us() {
  static const auto start = std::chrono::steady_clock::now();
  return static_cast<Micros>(std::chrono::duration_cast<std::chrono::microseconds>(
                                 std::chrono::steady_clock::now() - start)
                                 .count());
}

const char* text(Level level) {
  return level == Level::High ? "H" : "L";
}

/// Pins as wired on the bench: inputs idle high (pull-ups), outputs printed
/// when they change.
class SimHardware : public osc::fakes::FakeHardware {
 public:
  void make_output(uint8_t pin, Level level) override {
    show(pin, level);
    FakeHardware::make_output(pin, level);
  }
  void write(uint8_t pin, Level level) override {
    show(pin, level);
    FakeHardware::write(pin, level);
  }

 private:
  void show(uint8_t pin, Level level) {
    auto found = outputs.find(pin);
    if (found != outputs.end() && found->second == level) return;
    std::cout << "  output " << int(pin) << " = " << text(level) << std::endl;
  }
};

/// The simulator's own pins, 1 to 16, each able to do everything.
std::vector<osc::PinInfo> pins() {
  std::vector<osc::PinInfo> all;
  for (uint8_t id = 1; id <= 16; ++id) {
    all.push_back({id, "GPIO" + std::to_string(id), true, true, true, true});
  }
  return all;
}

bool send_all(int fd, const std::string& text) {
  std::size_t sent = 0;
  while (sent < text.size()) {
    const ssize_t n = ::send(fd, text.data() + sent, text.size() - sent, MSG_NOSIGNAL);
    if (n <= 0) return false;
    sent += static_cast<std::size_t>(n);
  }
  return true;
}

/// A TCP connection and the bytes it has given.
struct Client {
  int fd;
  osc::ConnId id;
  osc::LineReader reader;
};

constexpr osc::ConnId kSerial = 1;
/// TCP connections the simulator keeps at once (the specification asks
/// for at least two).
constexpr std::size_t kMaxClients = 2;

}  // namespace

int main(int argc, char** argv) {
  const int port = argc > 1 ? std::atoi(argv[1]) : osc::kTcpPort;
  const int server = ::socket(AF_INET, SOCK_STREAM, 0);
  const int yes = 1;
  ::setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_ANY);
  address.sin_port = htons(static_cast<uint16_t>(port));
  if (::bind(server, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 ||
      ::listen(server, 4) != 0) {
    std::perror("osc_sim: listen");
    return 1;
  }

  SimHardware hardware;
  osc::fakes::MemoryStorage storage;
  osc::fakes::MemoryUpdater updater(1 << 20, 128);
  osc::RadioSettingsPort settings_port;
  osc::Features features;
  features.settings = osc::radio_settings(true, true);
  features.settings_port = &settings_port;
  features.updater = &updater;
  std::random_device random;
  auto make_device = [&](osc::Start start) {
    const uint32_t boot = random();
    auto made = std::make_unique<osc::Device>(
        osc::Identity{OSC_VERSION "-sim", "host-sim", "05C0510A70", boot}, pins(), hardware, storage,
        features);
    made->begin(now_us(), start);
    made->opened(kSerial, osc::Transport::Serial, now_us());
    return made;
  };
  std::unique_ptr<osc::Device> device = make_device(osc::Start::PowerUp);
  std::cout << "osc_sim: OSRP on TCP port " << port
            << "; p/l/h <pin>, b, q to quit, C… as a serial link" << std::endl;

  std::vector<Client> clients;
  osc::ConnId next_id = kSerial + 1;
  std::vector<std::pair<Micros, uint8_t>> releases;  // pins going high again
  auto drop = [&](std::size_t index, const char* why) {
    ::close(clients[index].fd);
    std::cout << "osc_sim: TCP connection " << clients[index].id << " " << why << std::endl;
    clients.erase(clients.begin() + static_cast<std::ptrdiff_t>(index));
  };
  for (;;) {
    std::vector<pollfd> watched = {{server, POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}};
    for (const Client& client : clients) watched.push_back({client.fd, POLLIN, 0});
    ::poll(watched.data(), watched.size(), 2);
    const Micros now = now_us();

    if (watched[0].revents & POLLIN) {
      const int accepted = ::accept(server, nullptr, nullptr);
      if (accepted >= 0) {
        if (clients.size() >= kMaxClients) {
          // No room: the oldest connection that is not active goes.
          const auto oldest = device->oldest_inactive(osc::Transport::Tcp);
          for (std::size_t i = 0; oldest && i < clients.size(); ++i) {
            if (clients[i].id != *oldest) continue;
            device->closed(clients[i].id, now);
            drop(i, "closed for a new one");
            break;
          }
        }
        if (clients.size() >= kMaxClients) {
          ::close(accepted);
        } else {
          ::setsockopt(accepted, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
          clients.push_back(Client{accepted, next_id++, {}});
          device->opened(clients.back().id, osc::Transport::Tcp, now);
          std::cout << "osc_sim: TCP connection " << clients.back().id << " opened" << std::endl;
        }
      }
    }
    if (watched[1].revents & POLLIN) {
      std::string line;
      if (!std::getline(std::cin, line) || line == "q") break;
      if (!line.empty() && (line[0] == 'C' || line[0] == 'A')) {
        device->receive(kSerial, line + " *" + [&line] {
          static const char kHex[] = "0123456789ABCDEF";
          const uint16_t crc = osc::crc16(line);
          return std::string{kHex[crc >> 12], kHex[(crc >> 8) & 15], kHex[(crc >> 4) & 15], kHex[crc & 15]};
        }(), now);
      } else if (line == "b") {
        device->act(now);
      } else {
        std::istringstream words(line);
        std::string what;
        int pin = 0;
        words >> what >> pin;
        if (pin < 1 || pin > 128) {
          std::cout << "p|l|h <pin>, b, q, or a line C<n> …" << std::endl;
        } else {
          const uint8_t id = static_cast<uint8_t>(pin);
          const Level level = what == "h" ? Level::High : Level::Low;
          hardware.levels[id] = level;
          device->edge(id, level, now);
          if (what == "p") releases.emplace_back(now + 3000, id);
        }
      }
    }
    auto ready = [&watched](int fd) {
      for (std::size_t k = 2; k < watched.size(); ++k) {
        if (watched[k].fd == fd) return (watched[k].revents & (POLLIN | POLLHUP | POLLERR)) != 0;
      }
      return false;
    };
    for (std::size_t i = clients.size(); i-- > 0;) {
      if (!ready(clients[i].fd)) continue;
      char buffer[512];
      const ssize_t n = ::recv(clients[i].fd, buffer, sizeof buffer, 0);
      if (n <= 0) {
        device->closed(clients[i].id, now);
        drop(i, "gone");
      } else {
        const osc::ConnId id = clients[i].id;
        clients[i].reader.feed(buffer, static_cast<std::size_t>(n),
                               [&](std::string_view text) { device->receive(id, text, now); });
      }
    }
    for (auto it = releases.begin(); it != releases.end();) {
      if (now >= it->first) {
        hardware.levels[it->second] = Level::High;
        device->edge(it->second, Level::High, it->first);
        it = releases.erase(it);
      } else {
        ++it;
      }
    }
    device->poll(now);
    // The device ended these: a HELLO on another connection took over.
    for (osc::ConnId ended : device->take_ended()) {
      for (std::size_t i = 0; i < clients.size(); ++i) {
        if (clients[i].id == ended) {
          drop(i, "closed: another connection took over");
          break;
        }
      }
    }
    for (std::size_t i = clients.size(); i-- > 0;) {
      const std::string output = device->take_output(clients[i].id);
      if (!output.empty() && !send_all(clients[i].fd, output)) {
        device->closed(clients[i].id, now);
        drop(i, "broke");
      }
    }
    const std::string serial = device->take_output(kSerial);
    for (std::size_t start = 0; start < serial.size();) {
      const std::size_t end = serial.find('\n', start);
      const std::string one = serial.substr(start, end - start);
      if (!one.empty() && one[0] != 'T') std::cout << "  " << one << std::endl;
      start = end + 1;
    }
    const osc::Request request = device->take_request();
    if (request != osc::Request::None) {
      std::cout << "osc_sim: the device restarts" << std::endl;
      for (std::size_t i = clients.size(); i-- > 0;) drop(i, "closed by the restart");
      hardware.outputs.clear();
      hardware.mode.clear();
      // An applied image runs on trial; one on trial not kept is gone.
      updater.trial = request == osc::Request::Apply;
      device = make_device(osc::Start::Other);
    }
  }
  for (const Client& client : clients) ::close(client.fd);
  ::close(server);
  return 0;
}
