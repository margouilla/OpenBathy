// OpenBathy - HydroBridge : lecture directe d'un bus NMEA 2000 sous Linux, SocketCAN (consigne T13, A-VALIDER Q43)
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

// test_socketcan --capture <hydrosim_n2k_t09.tsv> [--dir D]
// - message `n2k-socketcan` du brut : écriture, lecture, tailles et identifiants refusés ; toutes les trames YD RAW
//   de la capture T09 (vraies trames CAN de HydroSim) converties en trames SocketCAN donnent exactement les mêmes
//   messages NMEA 2000 (fast-packet compris) ;
// - réglages : connexion « socketcan » (interface « can0 » par défaut, format imposé, noms refusés), écrite et
//   relue à l'identique, sondeur « can/35 », renvoi refusé ;
// - transport : hors de Linux, « réglage refusé » ; sous Linux, interface absente : « port absent » et détail ;
// - bus virtuel (Linux, variable HB_VCAN, ex. « vcan0 » monté par la CI) : trames envoyées par une autre socket
//   relues octet pour octet, trame 11 bits filtrée par le noyau. Sans HB_VCAN : sauté (dit).

#include "app/Config.h"
#include "decode/Nmea2000.h"
#include "io/Connection.h"
#include "io/Message.h"
#include "io/NavForwarder.h"
#include "io/Transport.h"

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif
#if defined(__linux__)
#include <linux/can.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c);    \
      return 1;                                                   \
    }                                                             \
  } while (0)

namespace fs = std::filesystem;
using bathycore::util::Json;
using namespace hb;

namespace {

bool Unescape(const std::string& s, std::string& out) {
  out.clear();
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '\\') {
      out.push_back(s[i]);
      continue;
    }
    if (++i >= s.size()) return false;
    switch (s[i]) {
      case 'r': out.push_back('\r'); break;
      case 'n': out.push_back('\n'); break;
      case 't': out.push_back('\t'); break;
      case '\\': out.push_back('\\'); break;
      case 'x':
        if (i + 2 >= s.size()) return false;
        out.push_back(static_cast<char>(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)));
        i += 2;
        break;
      default: return false;
    }
  }
  return true;
}

// Lignes YD RAW (sortie « yd ») de la capture, une trame CAN chacune
bool LoadYdLines(const std::string& path, std::vector<std::string>& lines) {
  std::ifstream f;
  bathycore::util::OpenIn(f, path, std::ios::in | std::ios::binary);
  if (!f) return false;
  std::string row, bytes;
  while (std::getline(f, row)) {
    if (row.empty() || row[0] == '#') continue;
    std::vector<std::string> c;
    size_t p = 0;
    for (int k = 0; k < 4; ++k) {
      const size_t q = row.find('\t', p);
      if (q == std::string::npos) return false;
      c.push_back(row.substr(p, q - p));
      p = q + 1;
    }
    c.push_back(row.substr(p));
    if (c[1] != "yd") continue;
    if (!Unescape(c[4], bytes)) return false;
    for (size_t a = 0; a < bytes.size();) {
      const size_t b = bytes.find('\n', a);
      if (b == std::string::npos) break;
      lines.push_back(bytes.substr(a, b + 1 - a));
      a = b + 1;
    }
  }
  return !lines.empty();
}

bool Fragment(const std::string& text, app::AppConfig& c, std::vector<std::string>& errs) {
  Json j;
  std::string e;
  if (!Json::Parse(text, j, e)) {
    errs.push_back(e);
    return false;
  }
  return app::ConfigFromJson(j, app::DefaultConfig("essai", "fr"), c, errs);
}

int TestDecode(const std::string& capture) {
  decode::CanFrame f;
  f.id = 0x09F80123;  // 129025, priorité 2, source 0x23
  f.size = 8;
  for (int k = 0; k < 8; ++k) f.data[k] = static_cast<uint8_t>(0x10 * k + 1);
  std::string u;
  decode::WriteSocketCan(f, u);
  CHECK(u.size() == 12 && static_cast<uint8_t>(u[0]) == 0x09 && static_cast<uint8_t>(u[1]) == 0xF8 &&
        static_cast<uint8_t>(u[2]) == 0x01 && static_cast<uint8_t>(u[3]) == 0x23 && static_cast<uint8_t>(u[4]) == 1);
  decode::CanFrame g;
  CHECK(decode::ParseSocketCan(u, g) && g.id == f.id && g.size == 8 && std::memcmp(g.data, f.data, 8) == 0);
  f.size = 0;
  decode::WriteSocketCan(f, u);
  CHECK(u.size() == 4 && decode::ParseSocketCan(u, g) && g.size == 0);
  CHECK(!decode::ParseSocketCan(std::string(3, '\0'), g) && !decode::ParseSocketCan(std::string(13, '\0'), g));
  CHECK(!decode::ParseSocketCan(std::string("\x20\x00\x00\x00", 4), g));  // identifiant au-delà de 29 bits
  decode::N2kFormat nf = decode::N2kFormat::YdRaw;
  CHECK(decode::N2kFormatOfEncoding("n2k-socketcan", nf) && nf == decode::N2kFormat::SocketCan &&
        std::string(decode::N2kEncoding(nf)) == "n2k-socketcan");

  // capture T09 : mêmes messages par les deux chemins
  std::vector<std::string> lines;
  CHECK(LoadYdLines(capture, lines));
  decode::N2kStream yd(decode::N2kFormat::YdRaw), can(decode::N2kFormat::SocketCan);
  std::vector<decode::N2kMessage> a, b;
  for (const auto& l : lines) {
    CHECK(yd.push(l, a));
    decode::CanFrame cf;
    CHECK(decode::ParseYdRaw(l, cf));
    decode::WriteSocketCan(cf, u);
    CHECK(can.push(u, b));
  }
  CHECK(a.size() == b.size() && a.size() > 5000 && yd.messages() == can.messages() && can.unreadable() == 0 &&
        can.incomplete() == yd.incomplete());
  for (size_t i = 0; i < a.size(); ++i)
    CHECK(a[i].pgn == b[i].pgn && a[i].source == b[i].source && a[i].priority == b[i].priority &&
          a[i].destination == b[i].destination && a[i].data == b[i].data);
  CHECK(!can.push(std::string(2, '\0'), b) && can.unreadable() == 1);
  std::printf("n2k-socketcan : %zu trames de la capture T09, %zu messages identiques à YD RAW : OK\n", lines.size(),
              a.size());
  return 0;
}

int TestConfig() {
  app::AppConfig c;
  std::vector<std::string> errs;
  const bool read = Fragment(
      R"({"connections":[{"name":"can","kind":"socketcan"},{"name":"bus2","kind":"socketcan","interface":"vcan0"}],
          "sounders":[{"key":"can/35","transducer_depth_m":0.6}]})",
      c, errs);
  for (const auto& e : errs) std::printf("réglages : %s\n", e.c_str());
  CHECK(read && errs.empty() && c.connections.size() == 2);
  const io::ConnectionConfig& can = c.connections[0];
  CHECK(can.kind == io::ConnectionKind::SocketCan && can.device == "can0" &&
        can.format == io::ConnectionFormat::SocketCan && io::IsN2k(can.format) && !io::IsNmea0183(can.format) &&
        std::string(io::FormatEncoding(can.format)) == "n2k-socketcan" && io::TransportText(can) == "SocketCAN:can0");
  CHECK(c.connections[1].device == "vcan0");
  const std::string js = app::ConfigToJson(c, false);
  const size_t c0 = js.find(R"("connections")"), c1 = js.find(R"("sounders")");
  CHECK(c0 != std::string::npos && c1 != std::string::npos && c1 > c0);
  const std::string conns = js.substr(c0, c1 - c0);  // liste des connexions écrite
  if (conns.find(R"("format")") != std::string::npos || conns.find(R"("port")") != std::string::npos)
    std::printf("écrit : %s\n", conns.c_str());
  CHECK(conns.find(R"("kind":"socketcan","interface":"can0")") != std::string::npos &&
        conns.find(R"("format")") == std::string::npos && conns.find(R"("port")") == std::string::npos);
  app::AppConfig c2;
  CHECK(app::ParseConfig(js, c2, errs) && app::ConfigToJson(c2, false) == js);
  for (const char* bad :
       {R"({"connections":[{"name":"can","kind":"socketcan","format":"yd_raw"}]})",
        R"({"connections":[{"name":"can","kind":"socketcan","interface":"can 0"}]})",
        R"({"connections":[{"name":"can","kind":"socketcan","interface":"interface_trop_longue"}]})",
        R"({"connections":[{"name":"can","kind":"socketcan","interface":""}]})",
        R"({"connections":[{"name":"u","port":1457,"interface":"can0"}]})",
        R"({"connections":[{"name":"can","kind":"socketcan"}],"sounders":[{"key":"can/SD","transducer_depth_m":1}]})"}) {
    app::AppConfig x;
    errs.clear();
    const bool ok = Fragment(bad, x, errs);
    if (ok || errs.empty()) std::printf("accepté à tort : %s\n", bad);
    CHECK(!ok && !errs.empty());
  }
  std::string err;
  io::ForwardConfig f;
  f.filters.push_back({"can", io::ForwardSelect::Types, {"RMC"}});
  CHECK(!io::CheckForwardConfig(f, c.connections, err));
  std::printf("réglages SocketCAN : OK\n");
  return 0;
}

int TestTransport() {
  auto t = io::MakeSocketCan("obnocan0");
  std::string reason, detail;
  CHECK(!t->open(reason, detail));
  std::printf("interface absente : motif « %s », détail « %s »\n", reason.c_str(), io::Render(detail).c_str());
#if defined(__linux__)
  CHECK(io::SocketCanAvailable() && reason == io::reason::kPortAbsent);
  // noyau sans CAN (WSL) : détail qui le dit ; sinon : interface nommée
  CHECK(detail.find("obnocan0") != std::string::npos || detail.find("CAN absent du noyau") != std::string::npos);
#else
  CHECK(!io::SocketCanAvailable() && reason == io::reason::kSettings && io::Render(detail) == io::reason::kSocketCanLinuxOnly);
#endif
  return 0;
}

#if defined(__linux__)
int TestVcan(const std::string& itf) {
  auto t = io::MakeSocketCan(itf);
  std::string reason, detail;
  if (!t->open(reason, detail)) std::printf("%s : %s (%s)\n", itf.c_str(), reason.c_str(), detail.c_str());
  CHECK(t->open(reason, detail));
  const int s = ::socket(PF_CAN, SOCK_RAW, CAN_RAW);
  CHECK(s >= 0);
  ifreq ifr{};
  std::snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", itf.c_str());
  CHECK(::ioctl(s, SIOCGIFINDEX, &ifr) == 0);
  sockaddr_can a{};
  a.can_family = AF_CAN;
  a.can_ifindex = ifr.ifr_ifindex;
  CHECK(::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0);
  can_frame std11{};
  std11.can_id = 0x123;  // 11 bits : filtré
  std11.can_dlc = 2;
  CHECK(::write(s, &std11, sizeof std11) == static_cast<ssize_t>(sizeof std11));
  can_frame cf{};
  cf.can_id = 0x09F80123 | CAN_EFF_FLAG;
  cf.can_dlc = 8;
  for (int k = 0; k < 8; ++k) cf.data[k] = static_cast<uint8_t>(k + 1);
  CHECK(::write(s, &cf, sizeof cf) == static_cast<ssize_t>(sizeof cf));
  char buf[64];
  const long n = t->read(buf, sizeof buf, 2000, reason, detail);
  ::close(s);
  t->close();
  decode::CanFrame f;
  f.id = 0x09F80123;
  f.size = 8;
  std::memcpy(f.data, cf.data, 8);
  std::string want;
  decode::WriteSocketCan(f, want);
  CHECK(n == static_cast<long>(want.size()) && std::string(buf, static_cast<size_t>(n)) == want);
  std::printf("bus virtuel %s : trame 29 bits relue octet pour octet, trame 11 bits filtrée : OK\n", itf.c_str());
  return 0;
}
#endif

int Run(const std::vector<std::string>& args) {
  std::string capture;
  for (size_t i = 1; i + 1 < args.size(); i += 2)
    if (args[i] == "--capture") capture = args[i + 1];
  if (capture.empty()) {
    std::printf("usage : test_socketcan --capture <hydrosim_n2k_t09.tsv>\n");
    return 2;
  }
  int rc = TestDecode(capture);
  if (!rc) rc = TestConfig();
  if (!rc) rc = TestTransport();
  const char* vcan = std::getenv("HB_VCAN");
#if defined(__linux__)
  if (!rc && vcan && *vcan) rc = TestVcan(vcan);
#endif
  if (!rc && !(vcan && *vcan)) std::printf("bus virtuel : sauté (HB_VCAN absent)\n");
  return rc;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> a;
  for (int i = 0; i < argc; ++i) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string u(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &u[0], n, nullptr, nullptr);
    a.push_back(u);
  }
  return Run(a);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
