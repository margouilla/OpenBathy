// OpenBathy - HydroBridge : transports des connexions directes (série, UDP, TCP)
// Copyright (C) 2026 Marcaurelio Franzetti <marcaurelio.franzetti@gmail.com>
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "io/Transport.h"

#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace hb::io {

namespace {

// ---------------------------------------------------------------- messages du système (UTF-8)
#if defined(_WIN32)
std::string SysMessage(DWORD code) {
  wchar_t* w = nullptr;
  const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                     FORMAT_MESSAGE_IGNORE_INSERTS,
                                 nullptr, code, 0, reinterpret_cast<wchar_t*>(&w), 0, nullptr);
  std::string s;
  if (n && w) {
    const int len = WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(n), nullptr, 0, nullptr, nullptr);
    s.resize(static_cast<size_t>(len));
    WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(n), s.data(), len, nullptr, nullptr);
    LocalFree(w);
  }
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '.')) s.pop_back();
  return s + " (" + std::to_string(code) + ")";
}
using Sock = SOCKET;
constexpr Sock kNoSock = INVALID_SOCKET;
int SockErr() { return WSAGetLastError(); }
std::string SockMessage(int e) { return SysMessage(static_cast<DWORD>(e)); }
void CloseSock(Sock s) { closesocket(s); }
bool WouldBlock(int e) { return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }

bool NetInit(std::string& detail) {
  static std::once_flag once;
  static int rc = 0;
  std::call_once(once, [] {
    WSADATA w;
    rc = WSAStartup(MAKEWORD(2, 2), &w);
  });
  if (rc != 0) detail = "WSAStartup : " + SockMessage(rc);
  return rc == 0;
}
#else
std::string SysMessage(int e) { return std::string(std::strerror(e)) + " (" + std::to_string(e) + ")"; }
using Sock = int;
constexpr Sock kNoSock = -1;
int SockErr() { return errno; }
std::string SockMessage(int e) { return SysMessage(e); }
void CloseSock(Sock s) { ::close(s); }
bool WouldBlock(int e) { return e == EWOULDBLOCK || e == EAGAIN || e == EINPROGRESS; }
bool NetInit(std::string&) { return true; }
#endif

// Attente bornée : 1 prêt, 0 délai écoulé, -1 erreur
int WaitSock(Sock s, bool forWrite, int timeoutMs) {
#if defined(_WIN32)
  fd_set set;
  FD_ZERO(&set);
  FD_SET(s, &set);
  fd_set err;
  FD_ZERO(&err);
  FD_SET(s, &err);
  timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
  const int r = select(0, forWrite ? nullptr : &set, forWrite ? &set : nullptr, &err, &tv);
  if (r < 0) return -1;
  if (r == 0) return 0;
  return FD_ISSET(s, &set) ? 1 : -1;  // exceptfds : échec du connect non bloquant
#else
  pollfd p{s, static_cast<short>(forWrite ? POLLOUT : POLLIN), 0};
  const int r = poll(&p, 1, timeoutMs);
  if (r < 0) return errno == EINTR ? 0 : -1;
  if (r == 0) return 0;
  if (p.revents & (forWrite ? POLLOUT : POLLIN)) return 1;
  return (p.revents & (POLLERR | POLLNVAL | POLLHUP)) ? (forWrite ? 1 : -1) : 0;  // POLLOUT + erreur : SO_ERROR
#endif
}

bool SetNonBlocking(Sock s) {
#if defined(_WIN32)
  u_long on = 1;
  return ioctlsocket(s, FIONBIO, &on) == 0;
#else
  const int fl = fcntl(s, F_GETFL, 0);
  return fl >= 0 && fcntl(s, F_SETFL, fl | O_NONBLOCK) == 0;
#endif
}

// ---------------------------------------------------------------- UDP
class UdpTransport final : public Transport {
 public:
  UdpTransport(std::string bind, int port) : bind_(std::move(bind)), port_(port) {}
  ~UdpTransport() override { close(); }

  bool open(std::string& reason, std::string& detail) override {
    close();
    if (!NetInit(detail)) {
      reason = reason::kSettings;
      return false;
    }
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_flags = AI_PASSIVE | AI_NUMERICHOST;
    addrinfo* res = nullptr;
    const std::string port = std::to_string(port_);
    const int g = getaddrinfo(bind_.empty() ? nullptr : bind_.c_str(), port.c_str(), &hints, &res);
    if (g != 0 || !res) {
      reason = reason::kSettings;
      detail = "adresse d'écoute invalide : " + bind_;
      return false;
    }
    s_ = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s_ == kNoSock) {
      detail = SockMessage(SockErr());
      reason = reason::kSettings;
      freeaddrinfo(res);
      return false;
    }
#if defined(_WIN32)
    // personne d'autre ne peut prendre ce port pendant que HydroBridge l'écoute (multiplexeur du bord)
    BOOL excl = TRUE;
    setsockopt(s_, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&excl), sizeof excl);
#endif
    int rcv = 1 << 20;  // rafales de phrases : tampon de réception de 1 Mio
    setsockopt(s_, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&rcv), sizeof rcv);
    const int b = bind(s_, res->ai_addr, static_cast<int>(res->ai_addrlen));
    freeaddrinfo(res);
    if (b != 0) {
      const int e = SockErr();
      detail = SockMessage(e);
#if defined(_WIN32)
      reason = (e == WSAEADDRINUSE || e == WSAEACCES) ? reason::kPortBusy : reason::kSettings;
#else
      reason = (e == EADDRINUSE || e == EACCES) ? reason::kPortBusy : reason::kSettings;
#endif
      close();
      return false;
    }
    SetNonBlocking(s_);
    sockaddr_storage a{};
    socklen_t len = sizeof a;
    if (getsockname(s_, reinterpret_cast<sockaddr*>(&a), &len) == 0) {
      if (a.ss_family == AF_INET) local_ = ntohs(reinterpret_cast<sockaddr_in*>(&a)->sin_port);
      if (a.ss_family == AF_INET6) local_ = ntohs(reinterpret_cast<sockaddr_in6*>(&a)->sin6_port);
    }
    return true;
  }

  long read(char* buf, size_t cap, int timeoutMs, std::string& reason, std::string& detail) override {
    const int w = WaitSock(s_, false, timeoutMs);
    if (w == 0) return 0;
    if (w < 0) {
      reason = reason::kReadError;
      detail = SockMessage(SockErr());
      return -1;
    }
    const auto n = recvfrom(s_, buf, static_cast<int>(cap), 0, nullptr, nullptr);
    if (n >= 0) return static_cast<long>(n);
    const int e = SockErr();
#if defined(_WIN32)
    if (e == WSAECONNRESET || e == WSAEMSGSIZE) return 0;  // ICMP sans objet ; datagramme > 64 Kio
#endif
    if (WouldBlock(e)) return 0;
    reason = reason::kReadError;
    detail = SockMessage(e);
    return -1;
  }

  void close() override {
    if (s_ != kNoSock) CloseSock(s_);
    s_ = kNoSock;
  }
  bool datagram() const override { return true; }
  int localPort() const override { return local_; }

 private:
  std::string bind_;
  int port_;
  int local_ = 0;
  Sock s_ = kNoSock;
};

// ---------------------------------------------------------------- TCP (client)
class TcpTransport final : public Transport {
 public:
  TcpTransport(std::string host, int port, int timeoutMs) : host_(std::move(host)), port_(port), cto_(timeoutMs) {}
  ~TcpTransport() override { close(); }

  bool open(std::string& reason, std::string& detail) override {
    close();
    if (!NetInit(detail)) {
      reason = reason::kSettings;
      return false;
    }
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    const std::string port = std::to_string(port_);
    if (getaddrinfo(host_.c_str(), port.c_str(), &hints, &res) != 0 || !res) {
      reason = reason::kUnreachable;
      detail = "nom inconnu : " + host_;
      return false;
    }
    reason = reason::kUnreachable;
    detail = "aucune adresse";
    for (addrinfo* a = res; a; a = a->ai_next) {
      Sock s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
      if (s == kNoSock) continue;
      SetNonBlocking(s);
      int e = 0;
      if (connect(s, a->ai_addr, static_cast<int>(a->ai_addrlen)) != 0) {
        e = SockErr();
        if (WouldBlock(e)) {
          const int w = WaitSock(s, true, cto_);
          if (w == 0) {
            e = -1;  // délai écoulé
          } else {
            int se = 0;
            socklen_t len = sizeof se;
            getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&se), &len);
            e = se;
          }
        }
      }
      if (e == 0) {
        int on = 1;
        setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<const char*>(&on), sizeof on);
        s_ = s;
        freeaddrinfo(res);
        return true;
      }
      CloseSock(s);
      if (e == -1) {
        reason = reason::kUnreachable;
        detail = "pas de réponse en " + std::to_string(cto_) + " ms";
      } else {
#if defined(_WIN32)
        reason = e == WSAECONNREFUSED ? reason::kRefused : reason::kUnreachable;
#else
        reason = e == ECONNREFUSED ? reason::kRefused : reason::kUnreachable;
#endif
        detail = reason == reason::kRefused ? std::string(reason::kNoListener) : SockMessage(e);
      }
    }
    freeaddrinfo(res);
    return false;
  }

  long read(char* buf, size_t cap, int timeoutMs, std::string& reason, std::string& detail) override {
    const int w = WaitSock(s_, false, timeoutMs);
    if (w == 0) return 0;
    const auto n = recv(s_, buf, static_cast<int>(cap), 0);
    if (n > 0) return static_cast<long>(n);
    if (n == 0) {
      reason = reason::kClosed;
      detail = "fermée par l'autre bout";
      return -1;
    }
    const int e = SockErr();
    if (WouldBlock(e)) return 0;
#if defined(_WIN32)
    reason = (e == WSAECONNRESET || e == WSAECONNABORTED) ? reason::kClosed : reason::kReadError;
#else
    reason = (e == ECONNRESET || e == EPIPE) ? reason::kClosed : reason::kReadError;
#endif
    detail = SockMessage(e);
    return -1;
  }

  void close() override {
    if (s_ != kNoSock) CloseSock(s_);
    s_ = kNoSock;
  }

 private:
  std::string host_;
  int port_, cto_;
  Sock s_ = kNoSock;
};

// ---------------------------------------------------------------- série
#if defined(_WIN32)
class SerialTransport final : public Transport {
 public:
  SerialTransport(std::string dev, int baud) : dev_(std::move(dev)), baud_(baud) {}
  ~SerialTransport() override { close(); }

  bool open(std::string& reason, std::string& detail) override {
    close();
    std::string p = dev_;
    if (p.rfind("\\\\.\\", 0) != 0) p = "\\\\.\\" + p;  // COM10 et plus ne s'ouvrent qu'ainsi
    const int len = MultiByteToWideChar(CP_UTF8, 0, p.c_str(), -1, nullptr, 0);
    std::wstring w(static_cast<size_t>(len > 0 ? len : 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, p.c_str(), -1, w.data(), len);
    // partage 0 : ouverture exclusive (un port série ne s'ouvre qu'une fois)
    h_ = CreateFileW(w.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h_ == INVALID_HANDLE_VALUE) {
      const DWORD e = GetLastError();
      reason = (e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION) ? reason::kPortBusy : reason::kPortAbsent;
      detail = SysMessage(e);
      return false;
    }
    DCB dcb{};
    dcb.DCBlength = sizeof dcb;
    if (!GetCommState(h_, &dcb)) return failSettings(reason, detail);
    dcb.BaudRate = static_cast<DWORD>(baud_);
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;  // certains adaptateurs s'alimentent par DTR / RTS
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    dcb.fDsrSensitivity = FALSE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fNull = FALSE;
    dcb.fAbortOnError = FALSE;
    if (!SetCommState(h_, &dcb)) return failSettings(reason, detail);
    timeout_ = -1;
    return true;
  }

  long read(char* buf, size_t cap, int timeoutMs, std::string& reason, std::string& detail) override {
    if (timeoutMs != timeout_) {
      // rend la main dès qu'un octet est là, ou après timeoutMs
      COMMTIMEOUTS t{};
      t.ReadIntervalTimeout = MAXDWORD;
      t.ReadTotalTimeoutMultiplier = MAXDWORD;
      t.ReadTotalTimeoutConstant = static_cast<DWORD>(timeoutMs);
      if (!SetCommTimeouts(h_, &t)) {
        reason = reason::kReadError;
        detail = SysMessage(GetLastError());
        return -1;
      }
      timeout_ = timeoutMs;
    }
    DWORD n = 0;
    if (!ReadFile(h_, buf, static_cast<DWORD>(cap > 65536 ? 65536 : cap), &n, nullptr)) {
      const DWORD e = GetLastError();
      reason = (e == ERROR_DEVICE_NOT_CONNECTED || e == ERROR_GEN_FAILURE || e == ERROR_BAD_COMMAND ||
                e == ERROR_ACCESS_DENIED || e == ERROR_FILE_NOT_FOUND)
                   ? reason::kPortAbsent
                   : reason::kReadError;
      detail = SysMessage(e);
      return -1;
    }
    return static_cast<long>(n);
  }

  void close() override {
    if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
    h_ = INVALID_HANDLE_VALUE;
  }

 private:
  bool failSettings(std::string& reason, std::string& detail) {
    reason = reason::kSettings;
    detail = SysMessage(GetLastError());
    close();
    return false;
  }

  std::string dev_;
  int baud_;
  int timeout_ = -1;
  HANDLE h_ = INVALID_HANDLE_VALUE;
};
#else
speed_t Speed(int baud) {
  switch (baud) {
    case 4800: return B4800;
    case 9600: return B9600;
    case 19200: return B19200;
    case 38400: return B38400;
    case 57600: return B57600;
    case 115200: return B115200;
    default: return B0;
  }
}

class SerialTransport final : public Transport {
 public:
  SerialTransport(std::string dev, int baud) : dev_(std::move(dev)), baud_(baud) {}
  ~SerialTransport() override { close(); }

  bool open(std::string& reason, std::string& detail) override {
    close();
    fd_ = ::open(dev_.c_str(), O_RDONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd_ < 0) {
      const int e = errno;
      reason = (e == EBUSY) ? reason::kPortBusy
               : (e == EACCES || e == EPERM) ? reason::kDenied
                                              : reason::kPortAbsent;
      detail = SysMessage(e);
      return false;
    }
    // un port série ne s'ouvre qu'une fois : accès exclusif (TIOCEXCL) et verrou consultatif (flock)
    // (verrou non pris en charge par le périphérique, ex. macOS : seul l'accès exclusif reste)
    if (flock(fd_, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) {
      reason = reason::kPortBusy;
      detail = SysMessage(errno);
      close();
      return false;
    }
    ioctl(fd_, TIOCEXCL);
    termios t{};
    if (tcgetattr(fd_, &t) != 0) return failSettings(reason, detail, errno);
    cfmakeraw(&t);
    t.c_cflag |= CLOCAL | CREAD;
    t.c_cflag &= static_cast<tcflag_t>(~(CSTOPB | PARENB));
#ifdef CRTSCTS
    t.c_cflag &= static_cast<tcflag_t>(~CRTSCTS);
#endif
    t.c_iflag &= static_cast<tcflag_t>(~(IXON | IXOFF | IXANY));
    t.c_cc[VMIN] = 0;
    t.c_cc[VTIME] = 0;
    const speed_t sp = Speed(baud_);
    if (sp == B0 || cfsetispeed(&t, sp) != 0 || cfsetospeed(&t, sp) != 0) return failSettings(reason, detail, EINVAL);
    if (tcsetattr(fd_, TCSANOW, &t) != 0) return failSettings(reason, detail, errno);
    return true;
  }

  long read(char* buf, size_t cap, int timeoutMs, std::string& reason, std::string& detail) override {
    pollfd p{fd_, POLLIN, 0};
    const int r = poll(&p, 1, timeoutMs);
    if (r < 0) {
      if (errno == EINTR) return 0;
      reason = reason::kReadError;
      detail = SysMessage(errno);
      return -1;
    }
    if (r == 0) return 0;
    if (p.revents & POLLIN) {
      const ssize_t n = ::read(fd_, buf, cap);
      if (n > 0) return static_cast<long>(n);
      if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return 0;
      const int e = n < 0 ? errno : ENXIO;
      reason = (e == EIO || e == ENXIO || e == ENODEV) ? reason::kPortAbsent : reason::kReadError;
      detail = n == 0 ? "fin du flux (appareil débranché ?)" : SysMessage(e);
      return -1;
    }
    reason = (p.revents & POLLHUP) ? reason::kPortAbsent : reason::kReadError;
    detail = (p.revents & POLLHUP) ? "appareil débranché" : "erreur du port";
    return -1;
  }

  void close() override {
    if (fd_ >= 0) ::close(fd_);  // le verrou et l'accès exclusif tombent avec
    fd_ = -1;
  }

 private:
  bool failSettings(std::string& reason, std::string& detail, int e) {
    reason = reason::kSettings;
    detail = SysMessage(e);
    close();
    return false;
  }

  std::string dev_;
  int baud_;
  int fd_ = -1;
};
#endif

}  // namespace

bool SerialBaudOk(int baud) {
  switch (baud) {
    case 4800:
    case 9600:
    case 19200:
    case 38400:
    case 57600:
    case 115200:
      return true;
    default:
      return false;
  }
}

std::unique_ptr<Transport> MakeSerial(const std::string& device, int baud) {
  return std::make_unique<SerialTransport>(device, baud);
}
std::unique_ptr<Transport> MakeUdp(const std::string& bindAddress, int port) {
  return std::make_unique<UdpTransport>(bindAddress, port);
}
std::unique_ptr<Transport> MakeTcpClient(const std::string& host, int port, int connectTimeoutMs) {
  return std::make_unique<TcpTransport>(host, port, connectTimeoutMs);
}

// ---------------------------------------------------------------- envoi (renvoi de la navigation)

bool NetAddress::operator==(const NetAddress& o) const {
  return family == o.family && std::memcmp(bytes, o.bytes, family == 4 ? 4 : 16) == 0;
}

bool ParseNetAddress(const std::string& text, NetAddress& out) {
  out = NetAddress();
  const std::string t = text == "localhost" ? std::string("127.0.0.1") : text;
  in_addr a4{};
  if (inet_pton(AF_INET, t.c_str(), &a4) == 1) {
    out.family = 4;
    std::memcpy(out.bytes, &a4, 4);
    return true;
  }
  in6_addr a6{};
  if (inet_pton(AF_INET6, t.c_str(), &a6) == 1) {
    out.family = 6;
    std::memcpy(out.bytes, &a6, 16);
    return true;
  }
  return false;
}

bool IsAnyAddress(const NetAddress& a) {
  if (a.family == 0) return false;
  const int n = a.family == 4 ? 4 : 16;
  for (int i = 0; i < n; ++i)
    if (a.bytes[i] != 0) return false;
  return true;
}

bool IsLoopbackAddress(const NetAddress& a) {
  if (a.family == 4) return a.bytes[0] == 127;
  if (a.family != 6) return false;
  for (int i = 0; i < 15; ++i)
    if (a.bytes[i] != 0) return false;
  return a.bytes[15] == 1;
}

bool IsLimitedBroadcast(const NetAddress& a) {
  return a.family == 4 && a.bytes[0] == 255 && a.bytes[1] == 255 && a.bytes[2] == 255 && a.bytes[3] == 255;
}

namespace {

bool FromSockaddr(const sockaddr* sa, NetAddress& out) {
  out = NetAddress();
  if (!sa) return false;
  if (sa->sa_family == AF_INET) {
    out.family = 4;
    std::memcpy(out.bytes, &reinterpret_cast<const sockaddr_in*>(sa)->sin_addr, 4);
    return true;
  }
  if (sa->sa_family == AF_INET6) {
    out.family = 6;
    std::memcpy(out.bytes, &reinterpret_cast<const sockaddr_in6*>(sa)->sin6_addr, 16);
    return true;
  }
  return false;
}

}  // namespace

LocalAddresses ListLocalAddresses() {
  LocalAddresses r;
  NetAddress a;
#if defined(_WIN32)
  ULONG size = 16384;
  std::vector<unsigned char> buf;
  ULONG rc = ERROR_BUFFER_OVERFLOW;
  for (int k = 0; k < 4 && rc == ERROR_BUFFER_OVERFLOW; ++k) {
    buf.resize(size);
    rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                              nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &size);
  }
  if (rc != NO_ERROR) return r;
  for (auto* ad = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); ad; ad = ad->Next) {
    for (auto* u = ad->FirstUnicastAddress; u; u = u->Next) {
      if (!FromSockaddr(u->Address.lpSockaddr, a)) continue;
      r.unicast.push_back(a);
      const unsigned len = u->OnLinkPrefixLength;
      if (a.family == 4 && len > 0 && len < 31) {  // diffusion du réseau : bits d'hôte à 1
        uint32_t v = 0;
        std::memcpy(&v, a.bytes, 4);
        v = ntohl(v) | (0xFFFFFFFFu >> len);
        v = htonl(v);
        NetAddress b = a;
        std::memcpy(b.bytes, &v, 4);
        r.broadcast.push_back(b);
      }
    }
  }
#else
  ifaddrs* list = nullptr;
  if (getifaddrs(&list) != 0) return r;
  for (ifaddrs* i = list; i; i = i->ifa_next) {
    if (!FromSockaddr(i->ifa_addr, a)) continue;
    r.unicast.push_back(a);
    NetAddress b;
    if (a.family == 4 && (i->ifa_flags & IFF_BROADCAST) && FromSockaddr(i->ifa_broadaddr, b) && b.family == 4)
      r.broadcast.push_back(b);
  }
  freeifaddrs(list);
#endif
  return r;
}

struct UdpSender::Impl {
  Sock s = kNoSock;
  sockaddr_storage to{};
  socklen_t toLen = 0;
};

UdpSender::UdpSender() : d_(std::make_unique<Impl>()) {}
UdpSender::~UdpSender() { close(); }

bool UdpSender::open(const NetAddress& to, int port, std::string& detail) {
  close();
  if (!NetInit(detail)) return false;
  if (to.family == 4) {
    auto* a = reinterpret_cast<sockaddr_in*>(&d_->to);
    a->sin_family = AF_INET;
    a->sin_port = htons(static_cast<uint16_t>(port));
    std::memcpy(&a->sin_addr, to.bytes, 4);
    d_->toLen = sizeof(sockaddr_in);
  } else if (to.family == 6) {
    auto* a = reinterpret_cast<sockaddr_in6*>(&d_->to);
    a->sin6_family = AF_INET6;
    a->sin6_port = htons(static_cast<uint16_t>(port));
    std::memcpy(&a->sin6_addr, to.bytes, 16);
    d_->toLen = sizeof(sockaddr_in6);
  } else {
    detail = "adresse vide";
    return false;
  }
  d_->s = socket(to.family == 4 ? AF_INET : AF_INET6, SOCK_DGRAM, 0);
  if (d_->s == kNoSock) {
    detail = SockMessage(SockErr());
    return false;
  }
  if (to.family == 4) {
    int on = 1;  // diffusion vers le réseau du bord permise (OpenCPN sur une tablette)
    setsockopt(d_->s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof on);
  }
  int snd = 256 << 10;
  setsockopt(d_->s, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&snd), sizeof snd);
  if (!SetNonBlocking(d_->s)) {
    detail = SockMessage(SockErr());
    close();
    return false;
  }
  return true;
}

int UdpSender::send(const char* data, size_t size, int timeoutMs, std::string& detail) {
  if (d_->s == kNoSock) {
    detail = "socket fermée";
    return -1;
  }
  for (int pass = 0; pass < 2; ++pass) {
    const auto n = sendto(d_->s, data, static_cast<int>(size), 0, reinterpret_cast<const sockaddr*>(&d_->to),
                          d_->toLen);
    if (n >= 0) return 1;
    const int e = SockErr();
    if (!WouldBlock(e)) {
#if defined(_WIN32)
      if (e == WSAECONNRESET) return 1;  // ICMP « port injoignable » d'un envoi précédent : sans objet en UDP
#else
      if (e == ECONNREFUSED) return 1;
#endif
      detail = SockMessage(e);
      return -1;
    }
    if (pass == 0 && WaitSock(d_->s, true, timeoutMs) <= 0) return 0;
  }
  return 0;
}

void UdpSender::close() {
  if (d_ && d_->s != kNoSock) {
    CloseSock(d_->s);
    d_->s = kNoSock;
  }
}

}  // namespace hb::io
