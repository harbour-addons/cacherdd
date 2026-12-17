// Experimental read-only Caché / IRIS probe. See NOTICE and LICENSE.
// Windows build instructions are in README.md.
// Localhost only by default. Define CACHE_TLS for verified TLS to a DNS host.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#ifdef _WIN32
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <csignal>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>
#endif
#ifdef CACHE_TLS
#include <memory>
#include <openssl/ssl.h>
#endif

using Bytes = std::vector<uint8_t>;
using std::string;

static void require(bool ok, const char *reason) {
  if (!ok)
    throw std::runtime_error(reason);
}
template <class Buffer> static void wipe(Buffer &v) {
  volatile auto *p = v.data();
  for (size_t i = 0; i < v.size(); ++i)
    p[i] = 0;
}
template <class Buffer> struct ClearOnExit {
  Buffer &v;
  ~ClearOnExit() { wipe(v); }
};

static void put32(uint8_t *p, uint32_t n) {
  for (unsigned i = 0; i < 4; i++)
    p[i] = uint8_t(n >> (8 * i));
}
static uint32_t readLE(const uint8_t *p, unsigned count) {
  uint32_t n = 0;
  for (unsigned i = 0; i < count; i++)
    n |= uint32_t(p[i]) << (8 * i);
  return n;
}
static void text(Bytes &b, const string &v, bool credential = false) {
  require(v.size() <= 253, "field too long");
  b.push_back(uint8_t(v.size() + 2));
  b.push_back(1);
  if (!credential) {
    b.insert(b.end(), v.begin(), v.end());
    return;
  }
  // Reversible wire encoding only. Transport protection is separate.
  for (size_t i = 0; i < v.size(); ++i) {
    uint8_t x = uint8_t((uint8_t(v[v.size() - 1 - i]) ^ 0xa7) + i);
    b.push_back(uint8_t((x << 5) | (x >> 3)));
  }
}
static void number(Bytes &b, uint8_t n) {
  b.push_back(n ? 3 : 2);
  b.push_back(4);
  if (n)
    b.push_back(n);
}
static Bytes method(const char *name) {
  Bytes b;
  text(b, "Vouch.XhbRdd");
  text(b, name);
  number(b, 1); // one argument
  number(b, 1); // argument value
  return b;
}
static string scalar(const Bytes &b) {
  require(b.size() >= 2 && b[0] == b.size(), "unexpected scalar length");
  if (b[1] == 4) {
    require(b.size() <= 10, "oversized integer");
    uint64_t n = 0;
    for (size_t i = b.size(); i > 2; --i)
      n = (n << 8) | b[i - 1];
    return std::to_string(n);
  }
  require(b[1] == 1 || (b[1] == 2 && b.size() % 2 == 0),
          "unexpected scalar type");
  string value;
  for (size_t i = 2; i < b.size(); i += b[1]) {
    require(b[i] >= '0' && b[i] <= '9' && (b[1] == 1 || b[i + 1] == 0),
            "expected digits");
    value += char(b[i]);
  }
  return value;
}
static bool dateOK(const string &v) {
  if (v.size() != 8)
    return false;
  int y = std::stoi(v.substr(0, 4)), m = std::stoi(v.substr(4, 2)),
      d = std::stoi(v.substr(6));
  int days[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0))
    days[2]++;
  return y > 0 && m >= 1 && m <= 12 && d >= 1 && d <= days[m];
}

class Channel {
#ifdef _WIN32
  SOCKET fd = INVALID_SOCKET;
#else
  int fd = -1;
#endif
#ifdef CACHE_TLS
  std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> ctx{nullptr, SSL_CTX_free};
  std::unique_ptr<SSL, decltype(&SSL_free)> ssl{nullptr, SSL_free};
#endif
public:
  Channel() = default;
  Channel(const Channel &) = delete;
  ~Channel() {
#ifdef CACHE_TLS
    ssl.reset();
#endif
#ifdef _WIN32
    if (fd != INVALID_SOCKET)
      closesocket(fd);
#else
    if (fd >= 0)
      close(fd);
#endif
  }
  void open(const string &host, const string &port) {
    addrinfo hints{}, *list = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
#ifndef CACHE_TLS
    require(host == "127.0.0.1", "local connections only");
    hints.ai_flags = AI_NUMERICHOST;
#endif
    require(getaddrinfo(host.c_str(), port.c_str(), &hints, &list) == 0,
            "address lookup failed");
    bool connected = false;
    for (auto a = list; a; a = a->ai_next) {
      auto s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
#ifdef _WIN32
      if (s == INVALID_SOCKET)
        continue;
      DWORD limit = 10000;
#else
      if (s < 0)
        continue;
      timeval limit{10, 0};
#endif
      auto opt = reinterpret_cast<const char *>(&limit);
      if (setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, opt, sizeof limit) == 0 &&
          setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, opt, sizeof limit) == 0 &&
          connect(s, a->ai_addr, static_cast<int>(a->ai_addrlen)) == 0) {
        fd = s;
        connected = true;
        break;
      }
#ifdef _WIN32
      closesocket(s);
#else
      close(s);
#endif
    }
    freeaddrinfo(list);
    require(connected, "connection failed");
#ifdef CACHE_TLS
    ctx.reset(SSL_CTX_new(TLS_client_method()));
    require(ctx &&
                SSL_CTX_set_min_proto_version(ctx.get(), TLS1_2_VERSION) == 1 &&
                SSL_CTX_set_default_verify_paths(ctx.get()) == 1,
            "TLS trust setup failed");
    SSL_CTX_set_verify(ctx.get(), SSL_VERIFY_PEER, nullptr);
    ssl.reset(SSL_new(ctx.get()));
    require(ssl && SSL_set_tlsext_host_name(ssl.get(), host.c_str()) == 1 &&
                SSL_set1_host(ssl.get(), host.c_str()) == 1 &&
                SSL_set_fd(ssl.get(), static_cast<int>(fd)) == 1 &&
                SSL_connect(ssl.get()) == 1 &&
                SSL_get_verify_result(ssl.get()) == X509_V_OK,
            "TLS verification or handshake failed");
#endif
  }
  void transfer(bool writing, uint8_t *p, size_t length) {
    while (length) {
      int n = static_cast<int>(length);
#ifdef CACHE_TLS
      int count =
          writing ? SSL_write(ssl.get(), p, n) : SSL_read(ssl.get(), p, n);
#else
      char *buf = reinterpret_cast<char *>(p);
      int count = writing ? int(send(fd, buf, n, 0)) : int(recv(fd, buf, n, 0));
#endif
      require(count > 0, "connection interrupted or timed out");
      p += count;
      length -= size_t(count);
    }
  }
  Bytes call(uint32_t seq, const char *op, Bytes data) {
    ClearOnExit<Bytes> clear{data};
    std::array<uint8_t, 14> h{};
    put32(h.data(), uint32_t(data.size()));
    put32(h.data() + 4, seq);
    h[12] = uint8_t(op[0]);
    h[13] = uint8_t(op[1]);
    transfer(true, h.data(), h.size());
    transfer(true, data.data(), data.size());
    if (seq == 4)
      return {};
    transfer(false, h.data(), h.size());
    auto size = readLE(h.data(), 4);
    require(size <= 1024 * 1024 && readLE(h.data() + 4, 4) == seq &&
                readLE(h.data() + 8, 4) == 0,
            "unsupported reply header");
    require(readLE(h.data() + 12, 2) == 0, "server rejected request");
    Bytes reply(size);
    transfer(false, reply.data(), size);
    return reply;
  }
};

static string ask(const char *label) {
  std::cout << label << std::flush;
  string v;
  require(bool(std::getline(std::cin, v)), "input cancelled");
  return v;
}
class Hidden {
#ifdef _WIN32
  HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
  DWORD old = 0;

public:
  Hidden() {
    require(GetConsoleMode(h, &old) &&
                SetConsoleMode(h, old & ~ENABLE_ECHO_INPUT),
            "interactive console required");
  }
  ~Hidden() { SetConsoleMode(h, old); }
#else
  termios old{};

public:
  Hidden() {
    require(tcgetattr(0, &old) == 0, "interactive terminal required");
    auto t = old;
    t.c_lflag &= ~ECHO;
    require(tcsetattr(0, TCSANOW, &t) == 0, "cannot hide password");
  }
  ~Hidden() { tcsetattr(0, TCSANOW, &old); }
#endif
};
static void check(const char *&stage) {
#ifdef CACHE_TLS
  string host = ask("TLS server DNS name: ");
  require(!host.empty() &&
              host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNO"
                                     "PQRSTUVWXYZ0123456789.-") == string::npos,
          "expected DNS hostname");
#else
  string host = "127.0.0.1";
  std::cout << "Local mode. Use a local test server or a trusted, "
               "authenticated tunnel.\n";
#endif
  auto port = ask("Port [1972]: ");
  if (port.empty())
    port = "1972";
  require(port.size() <= 5 &&
              port.find_first_not_of("0123456789") == string::npos &&
              std::stoi(port) > 0 && std::stoi(port) <= 65535,
          "invalid port");
  auto ns = ask("Test namespace: "), user = ask("User: ");
  string pass;
  ClearOnExit<string> clear{pass};
  {
    Hidden hidden;
    std::cout << "Password: " << std::flush;
    require(bool(std::getline(std::cin, pass)), "input cancelled");
  }
  std::cout << "\n";
  for (auto field : {&ns, &user, &pass})
    require(
        !field->empty() && field->size() <= 253 &&
            std::all_of(field->begin(), field->end(),
                        [](unsigned char c) { return c >= 32 && c <= 126; }),
        "use 1-253 printable ASCII characters per field");
  stage = "connection";
  Channel c;
  c.open(host, port);
  stage = "handshake";
  auto hs = c.call(0, "HS", {69, 0});
  require(hs.size() >= 4 && readLE(hs.data(), 2) > 0 &&
              readLE(hs.data(), 2) <= 69 && readLE(hs.data() + 2, 2) <= 1,
          "unsupported handshake");
  stage = "login";
  Bytes login;
  login.reserve(1024);
  text(login, ns);
  text(login, user, true);
  text(login, pass, true);
  wipe(pass);
  // Retain the original probe's client identifiers for byte-for-byte
  // comparison.
  for (auto s : {"go", "client", "cachego", "", "go", ""})
    text(login, s);
  number(login, 1);
  number(login, 0);
  number(login, 37);
  require(c.call(1, "CN", std::move(login)).size() >= 2,
          "incomplete login response");
  stage = "RddJustATrip";
  require(scalar(c.call(2, "\x4b\xc2", method(stage))) == "1",
          "unexpected result");
  stage = "RddDateTime";
  require(dateOK(scalar(c.call(3, "\x4b\xc2", method(stage)))),
          "unexpected server date");
  stage = "disconnect";
  c.call(4, "DC", {});
}
int main() {
  const char *stage = "setup";
#ifdef _WIN32
  WSADATA wsa{};
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    return 1;
#else
  std::signal(SIGPIPE, SIG_IGN);
#endif
  int result = 0;
  try {
    check(stage);
    std::cout << "PASS - both read-only class calls succeeded.\n";
  } catch (const std::runtime_error &e) {
    std::cerr << "FAIL - " << stage << " - " << e.what() << "\n";
    result = 1;
  } catch (...) {
    std::cerr << "FAIL - " << stage << "\n";
    result = 1;
  }
#ifdef _WIN32
  WSACleanup();
#endif
  return result;
}
