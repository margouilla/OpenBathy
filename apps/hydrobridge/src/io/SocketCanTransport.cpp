// OpenBathy - HydroBridge : transport SocketCAN (bus CAN de Linux, NMEA 2000 sans passerelle)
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

// T13 (A-VALIDER Q43) : socket CAN_RAW liée à une interface (`can0`, `vcan0` des essais). Lecture seulement : rien
// n'est jamais émis sur le bus (pas de revendication d'adresse). Le bus est monté par le système (débit 250 kbit/s,
// droits d'administrateur) ; HydroBridge ne le règle pas. Filtre du noyau : trames de données à identifiant
// 29 bits seulement (NMEA 2000) ; trames 11 bits, trames distantes et trames d'erreur jamais reçues. Chaque lecture
// rend une trame au format du brut `n2k-socketcan` (decode::WriteSocketCan), comme un datagramme. Hors de Linux :
// motif « réglage refusé ».

#include "io/Transport.h"

#include "decode/Nmea2000.h"

#include <cstring>
#include <memory>
#include <string>

#if defined(__linux__)
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#endif

namespace hb::io {

namespace {

#if defined(__linux__)

std::string AbsentDetail(const std::string& itf) {
  return "interface " + itf + " absente ou arrêtée (ip link set " + itf + " up type can bitrate 250000)";
}

class SocketCanTransport final : public Transport {
 public:
  explicit SocketCanTransport(std::string itf) : itf_(std::move(itf)) {}
  ~SocketCanTransport() override { close(); }

  bool open(std::string& reason, std::string& detail) override {
    close();
    const int s = ::socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (s < 0) {
      reason = reason::kPortAbsent;
      detail = "CAN absent du noyau (modules can et can_raw) : " + std::string(std::strerror(errno));
      return false;
    }
    ifreq ifr{};
    if (itf_.size() >= sizeof ifr.ifr_name) {
      ::close(s);
      reason = reason::kSettings;
      detail = "nom d'interface trop long : " + itf_;
      return false;
    }
    std::memcpy(ifr.ifr_name, itf_.c_str(), itf_.size() + 1);
    if (::ioctl(s, SIOCGIFINDEX, &ifr) < 0) {
      ::close(s);
      reason = reason::kPortAbsent;
      detail = AbsentDetail(itf_);
      return false;
    }
    const int index = ifr.ifr_ifindex;
    if (::ioctl(s, SIOCGIFFLAGS, &ifr) < 0 || !(ifr.ifr_flags & IFF_UP)) {
      ::close(s);
      reason = reason::kPortAbsent;
      detail = AbsentDetail(itf_);
      return false;
    }
    // trames de données 29 bits seulement (le masque d'erreurs est vide par défaut : aucune trame d'erreur)
    can_filter f{};
    f.can_id = CAN_EFF_FLAG;
    f.can_mask = CAN_EFF_FLAG | CAN_RTR_FLAG;
    ::setsockopt(s, SOL_CAN_RAW, CAN_RAW_FILTER, &f, sizeof f);
    sockaddr_can a{};
    a.can_family = AF_CAN;
    a.can_ifindex = index;
    if (::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0) {
      const int e = errno;
      ::close(s);
      reason = reason::kPortAbsent;
      detail = AbsentDetail(itf_) + " : " + std::strerror(e);
      return false;
    }
    s_ = s;
    return true;
  }

  long read(char* buf, size_t cap, int timeoutMs, std::string& reason, std::string& detail) override {
    pollfd p{s_, POLLIN, 0};
    const int n = ::poll(&p, 1, timeoutMs);
    if (n == 0) return 0;
    if (n < 0) {
      if (errno == EINTR) return 0;
      reason = reason::kReadError;
      detail = std::strerror(errno);
      return -1;
    }
    can_frame cf{};
    const ssize_t r = ::recv(s_, &cf, sizeof cf, 0);
    if (r < 0) {
      if (errno == EINTR || errno == EAGAIN) return 0;
      const int e = errno;
      reason = e == ENETDOWN ? reason::kPortAbsent : reason::kReadError;
      detail = e == ENETDOWN ? AbsentDetail(itf_) : std::string(std::strerror(e));
      return -1;
    }
    if (r != static_cast<ssize_t>(sizeof cf)) return 0;  // trame CAN FD : le bus NMEA 2000 n'en porte pas
    decode::CanFrame f;
    f.id = cf.can_id & CAN_EFF_MASK;
    f.size = cf.can_dlc <= 8 ? cf.can_dlc : 8;
    std::memcpy(f.data, cf.data, f.size);
    decode::WriteSocketCan(f, out_);
    const size_t k = out_.size() < cap ? out_.size() : cap;
    std::memcpy(buf, out_.data(), k);
    return static_cast<long>(k);
  }

  void close() override {
    if (s_ >= 0) ::close(s_);
    s_ = -1;
  }

  bool datagram() const override { return true; }

 private:
  std::string itf_;
  int s_ = -1;
  std::string out_;
};

#else

class SocketCanTransport final : public Transport {
 public:
  explicit SocketCanTransport(const std::string&) {}
  bool open(std::string& reason, std::string& detail) override {
    reason = reason::kSettings;
    detail = reason::kSocketCanLinuxOnly;
    return false;
  }
  long read(char*, size_t, int, std::string& reason, std::string& detail) override {
    reason = reason::kSettings;
    detail = reason::kSocketCanLinuxOnly;
    return -1;
  }
  void close() override {}
  bool datagram() const override { return true; }
};

#endif

}  // namespace

bool SocketCanAvailable() {
#if defined(__linux__)
  return true;
#else
  return false;
#endif
}

std::unique_ptr<Transport> MakeSocketCan(const std::string& itf) {
  return std::make_unique<SocketCanTransport>(itf);
}

}  // namespace hb::io
