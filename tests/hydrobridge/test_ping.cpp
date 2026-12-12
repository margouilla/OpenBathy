// OpenBathy - essais HydroBridge : connexion sonar au protocole Ping (T19c)
// Copyright (C) 2026 Marcaurelio Franzetti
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

// Essais (données SIMULÉES : copies HydroSim du set essai_ping_cibles réduit, tools/make_t19c_data.py) :
//  1. réglages : `format` « ping1d » / « omniscan450 » lus et réécrits ; format inconnu refusé ; renvoi d'un sonar
//     refusé ;
//  2. connexions : flux du Ping 1D en UDP (un datagramme par ping, comme HydroSim), flux de l'Omniscan en TCP
//     (lectures de tailles quelconques), flux abîmé en TCP (parasites, somme fausse, trame coupée à la fermeture) →
//     état (trames, sommes fausses, octets perdus, pings, appareil simulé) ;
//  3. brut relu : encodages ping-1d / ping-omniscan450, octets de chaque canal = octets envoyés ;
//  4. commandes `info` et `rejeu` : le brut relu redonne les mêmes trames et les mêmes pings que le direct.
// Usage : test_ping --data <tests/libs/data/sonar> [--dir <dossier>]

#include "app/Config.h"
#include "cli/Cli.h"
#include "io/Acquisition.h"
#include "io/NavForwarder.h"
#include "io/RawReader.h"

#include "bathycore/sonar/PingProtocol.h"
#include "bathycore/util/FileOpen.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

namespace fs = std::filesystem;
using namespace hb;
using namespace hb::io;
namespace sn = bathycore::sonar;

namespace {

#if defined(_WIN32)
using Sock = SOCKET;
constexpr Sock kNoSock = INVALID_SOCKET;
void CloseSock(Sock s) { closesocket(s); }
#else
using Sock = int;
constexpr Sock kNoSock = -1;
void CloseSock(Sock s) { ::close(s); }
#endif

void NetInit() {
#if defined(_WIN32)
  static bool done = false;
  if (!done) {
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    done = true;
  }
#endif
}

sockaddr_in Loopback(int port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return a;
}

Sock Listener(int& port) {
  NetInit();
  Sock s = socket(AF_INET, SOCK_STREAM, 0);
  if (s == kNoSock) return s;
  const sockaddr_in a = Loopback(0);
  if (bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0 || listen(s, 2) != 0) {
    CloseSock(s);
    return kNoSock;
  }
  sockaddr_in b{};
  socklen_t len = sizeof b;
  getsockname(s, reinterpret_cast<sockaddr*>(&b), &len);
  port = ntohs(b.sin_port);
  return s;
}

Sock AcceptWithin(Sock l, int ms) {
#if defined(_WIN32)
  fd_set set;
  FD_ZERO(&set);
  FD_SET(l, &set);
  timeval tv{ms / 1000, (ms % 1000) * 1000};
  if (select(0, &set, nullptr, nullptr, &tv) <= 0) return kNoSock;
#else
  pollfd p{l, POLLIN, 0};
  if (poll(&p, 1, ms) <= 0) return kNoSock;
#endif
  return accept(l, nullptr, nullptr);
}

bool SendAll(Sock s, const char* d, size_t size) {
  size_t o = 0;
  while (o < size) {
    const auto n = send(s, d + o, static_cast<int>(size - o), 0);
    if (n <= 0) return false;
    o += static_cast<size_t>(n);
  }
  return true;
}

bool ReadFile(const std::string& path, std::string& out) {
  std::ifstream in(bathycore::util::U8Path(path), std::ios::binary);
  if (!in) return false;
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}

const ConnectionStatus* Find(const std::vector<ConnectionStatus>& v, const std::string& name) {
  for (const auto& s : v)
    if (s.name == name) return &s;
  return nullptr;
}

// Trames d'un flux propre : (position, taille, identifiant)
struct Fr {
  size_t off, size;
  uint16_t id;
};
std::vector<Fr> Frames(const std::string& d) {
  std::vector<Fr> v;
  sn::PingFramer f;
  size_t pos = 0;
  f.Push(reinterpret_cast<const uint8_t*>(d.data()), d.size(), [&](const sn::PingFramer::Piece& p) {
    if (p.frame) v.push_back({pos, p.size, p.frame->id});
    pos += p.size;
  });
  return v;
}

sn::PingStreamStats Decode(const std::string& d, bool omniscan) {
  sn::PingStream s(PingFramerFor(omniscan), PingDecoderFor(omniscan));
  s.Push(reinterpret_cast<const uint8_t*>(d.data()), d.size(), sn::PingDecoder::Sinks());
  s.Flush(sn::PingDecoder::Sinks());
  return s.Stats();
}

bool SameStats(const sn::PingStreamStats& a, const sn::PingStreamStats& b) {
  return a.framer.frames == b.framer.frames && a.framer.badChecksum == b.framer.badChecksum &&
         a.framer.lostBytes == b.framer.lostBytes && a.framer.cutFrames == b.framer.cutFrames &&
         a.decoder.echoPings == b.decoder.echoPings && a.decoder.sidePings == b.decoder.sidePings &&
         a.decoder.unknown == b.decoder.unknown && a.decoder.simulated == b.decoder.simulated;
}

int TestConfig() {
  const std::string text = R"({"format": "hydrobridge-config/1", "data_dir": "D:/essai", "connections": [
    {"name": "ping", "kind": "udp", "format": "ping1d", "port": 9090},
    {"name": "omni", "kind": "tcp", "format": "omniscan450", "address": "127.0.0.1", "port": 51200},
    {"name": "sonde", "kind": "serial", "format": "ping1d", "device": "COM7", "baud": 115200}]})";
  app::AppConfig c;
  std::vector<std::string> errors;
  if (!app::ParseConfig(text, c, errors)) {
    for (const auto& e : errors) std::printf("  %s\n", e.c_str());
    CHECK(false);
  }
  CHECK(c.connections.size() == 3 && c.connections[0].format == ConnectionFormat::Ping1d &&
        c.connections[1].format == ConnectionFormat::Omniscan450 && IsPing(c.connections[2].format));
  const std::string back = app::ConfigToJson(c, false);
  CHECK(back.find("\"ping1d\"") != std::string::npos && back.find("\"omniscan450\"") != std::string::npos);
  app::AppConfig c2;
  CHECK(app::ParseConfig(back, c2, errors) && c2.connections[1].format == ConnectionFormat::Omniscan450);
  errors.clear();
  std::string bad = text;
  bad.replace(bad.find("omniscan450"), 11, "omniscan900");
  CHECK(!app::ParseConfig(bad, c2, errors) && !errors.empty() && errors[0].find("omniscan450") != std::string::npos);
  CHECK(std::string(FormatEncoding(ConnectionFormat::Ping1d)) == "ping-1d" &&
        std::string(FormatEncoding(ConnectionFormat::Omniscan450)) == "ping-omniscan450");
  bool o = false;
  CHECK(IsPingEncoding("ping-omniscan450", &o) && o && IsPingEncoding("ping-1d", &o) && !o && !IsPingEncoding("bytes"));
  // un sonar n'est jamais renvoyé vers OpenCPN : un choix de phrases y est refusé
  ForwardConfig fw;
  ForwardFilter ff;
  ff.connection = "ping";
  fw.filters.push_back(ff);
  std::string err;
  CHECK(!CheckForwardConfig(fw, c.connections, err) && err.find("sonar") != std::string::npos);
  std::printf("réglages : ping1d et omniscan450 lus et réécrits, format inconnu refusé, renvoi refusé\n");
  return 0;
}

int Run(const std::vector<std::string>& args) {
  std::string data, dirArg;
  for (size_t i = 1; i + 1 < args.size(); i += 2) {
    if (args[i] == "--data") data = args[i + 1];
    else if (args[i] == "--dir") dirArg = args[i + 1];
  }
  if (data.empty()) {
    std::printf("usage : test_ping --data <tests/libs/data/sonar> [--dir <dossier>]\n");
    return 2;
  }
  if (TestConfig()) return 1;
  std::string p1d, omni;
  CHECK(ReadFile(data + "/simule_ping1d_t19c.bin", p1d) && ReadFile(data + "/simule_omniscan450_t19c.bin", omni));
  // flux abîmé : Ping 1D avec parasites, une somme fausse, coupé au milieu d'une trame à la fermeture
  std::string bad = p1d;
  const std::vector<Fr> fr = Frames(p1d);
  bad[fr[50].off + 12] = static_cast<char>(bad[fr[50].off + 12] ^ 0x5A);  // charge de la trame 50 changée
  bad.insert(fr[80].off, "\x00\xFF" "B" "garbage", 10);                     // parasites avant la trame 80
  bad.resize(bad.size() - 100);                                             // dernière trame coupée

  const fs::path base = bathycore::util::U8Path(dirArg.empty() ? std::string("tmp_ping") : dirArg);
  std::error_code ec;
  fs::remove_all(base, ec);
  const fs::path dir = base / "session";
  fs::create_directories(dir);
  int portO = 0, portB = 0;
  Sock lo = Listener(portO), lb = Listener(portB);
  CHECK(lo != kNoSock && lb != kNoSock);
  std::vector<ConnectionConfig> cfg(3);
  cfg[0].name = "ping";
  cfg[0].kind = ConnectionKind::Udp;
  cfg[0].format = ConnectionFormat::Ping1d;
  cfg[0].address = "127.0.0.1";
  cfg[0].port = 0;
  cfg[1].name = "omni";
  cfg[1].kind = ConnectionKind::Tcp;
  cfg[1].format = ConnectionFormat::Omniscan450;
  cfg[1].address = "127.0.0.1";
  cfg[1].port = portO;
  cfg[2] = cfg[1];
  cfg[2].name = "abime";
  cfg[2].format = ConnectionFormat::Ping1d;
  cfg[2].port = portB;
  for (auto& c : cfg) {
    c.retryNs = 300000000;
    c.silenceNs = 60LL * 1000000000LL;
  }
  RawSessionOptions so;
  so.dir = dir.u8string();
  so.hbVersion = "0.0.0-essai";
  so.simulated = true;
  so.hydrosimSession = "T19C";
  so.registryJson = R"({"schema":"hydrosim-set/1","name":"OpenBathy T19c protocole Ping"})";
  Acquisition acq;
  if (!acq.start(so, cfg)) std::printf("  %s\n", acq.error().c_str());
  CHECK(acq.error().empty());
  Sock to = AcceptWithin(lo, 5000), tb = AcceptWithin(lb, 5000);
  CHECK(to != kNoSock && tb != kNoSock);
  int udpPort = 0;
  for (int i = 0; i < 300 && !udpPort; ++i) {
    udpPort = Find(acq.status(), "ping")->localPort;
    if (!udpPort) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  CHECK(udpPort > 0);
  for (int i = 0; i < 300 && !(Find(acq.status(), "omni")->open && Find(acq.status(), "abime")->open); ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(udp != kNoSock);
  const sockaddr_in ua = Loopback(udpPort);
  // UDP : un datagramme par ping (distance + profil), comme HydroSim ; les trames de démarrage ensemble
  std::vector<size_t> cuts = {0};
  for (const Fr& f : fr)
    if (f.id == sn::kPingDistance && f.off) cuts.push_back(f.off);
  cuts.push_back(p1d.size());
  // TCP : lectures de tailles quelconques
  std::mt19937 rng(19);
  size_t po = 0, pb = 0;
  for (size_t k = 0; k + 1 < cuts.size(); ++k) {
    sendto(udp, p1d.data() + cuts[k], static_cast<int>(cuts[k + 1] - cuts[k]), 0,
           reinterpret_cast<const sockaddr*>(&ua), sizeof ua);
    for (int j = 0; j < 2; ++j) {
      const size_t n = std::min<size_t>(1 + rng() % 3000, omni.size() - po);
      CHECK(SendAll(to, omni.data() + po, n));
      po += n;
    }
    const size_t n = std::min<size_t>(1 + rng() % 400, bad.size() - pb);
    CHECK(SendAll(tb, bad.data() + pb, n));
    pb += n;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  CHECK(SendAll(to, omni.data() + po, omni.size() - po));
  CHECK(SendAll(tb, bad.data() + pb, bad.size() - pb));
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  CloseSock(tb);  // fermeture au milieu d'une trame : coupée
  for (int i = 0; i < 300 && Find(acq.status(), "abime")->pingStats.framer.cutFrames == 0; ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  CloseSock(udp);
  const std::string sid = acq.recorder().sessionId();
  CHECK(acq.stop());
  CloseSock(to);
  CloseSock(lo);
  CloseSock(lb);

  // état des connexions = décodage direct des octets envoyés
  const auto st = acq.status();
  const ConnectionStatus* sp = Find(st, "ping");
  const ConnectionStatus* so2 = Find(st, "omni");
  const ConnectionStatus* sb = Find(st, "abime");
  CHECK(sp && so2 && sb && sp->ping && so2->ping && sb->ping);
  const sn::PingStreamStats wp = Decode(p1d, false), wo = Decode(omni, true), wb = Decode(bad, false);
  CHECK(SameStats(sp->pingStats, wp) && SameStats(so2->pingStats, wo) && SameStats(sb->pingStats, wb));
  CHECK(sp->sentences == fr.size() && sp->badChecksum == 0 && sp->discardedBytes == 0 && sp->bytes == p1d.size());
  CHECK(sp->pingStats.decoder.echoPings == 120 && sp->pingStats.decoder.simulated && sp->format == "ping1d");
  CHECK(so2->pingStats.decoder.sidePings == 60 && so2->pingStats.decoder.sideIncomplete == 0 &&
        so2->pingStats.decoder.simulated && so2->format == "omniscan450" && so2->bytes == omni.size());
  CHECK(sb->badChecksum == 1 && sb->cutSentences == 1 && sb->discardedBytes > 10 && sb->sentences == fr.size() - 2);
  CHECK(sp->state == SourceState::Active && so2->state == SourceState::Active && sb->losses >= 1);
  std::printf("connexions : Ping 1D en UDP (%llu trames, %llu pings), Omniscan en TCP (%llu trames, %llu pings), "
              "flux abîmé (%llu somme fausse, %llu octets perdus, %llu coupée)\n",
              static_cast<unsigned long long>(sp->sentences),
              static_cast<unsigned long long>(sp->pingStats.decoder.echoPings),
              static_cast<unsigned long long>(so2->sentences),
              static_cast<unsigned long long>(so2->pingStats.decoder.sidePings),
              static_cast<unsigned long long>(sb->badChecksum), static_cast<unsigned long long>(sb->discardedBytes),
              static_cast<unsigned long long>(sb->cutSentences));

  // brut relu : encodages, octets identiques, un message par trame (et par suite d'octets perdus)
  RawSessionReader r;
  CHECK(r.open(RawSessionReader::FindFiles(dir.u8string(), sid)));
  std::map<std::string, std::string> enc, got;
  std::map<std::string, uint64_t> msgs;
  for (const auto& c : r.file(0).channels()) enc[c.topic] = c.encoding;
  CHECK(enc["/raw/ping"] == "ping-1d" && enc["/raw/omni"] == "ping-omniscan450" && enc["/raw/abime"] == "ping-1d");
  CHECK(r.forEach(
      [&](const RawMessage& m) {
        if (m.channel->topic.compare(0, 5, "/raw/") == 0) {
          got[m.channel->topic.substr(5)] += m.text();
          ++msgs[m.channel->topic.substr(5)];
        }
        return true;
      },
      RawOrder::File));
  CHECK(got["ping"] == p1d && got["omni"] == omni && got["abime"] == bad);
  CHECK(msgs["ping"] == fr.size() && msgs["omni"] == so2->sentences && msgs["abime"] > sb->sentences);
  std::printf("brut : octets de chaque canal identiques aux octets envoyés (%zu, %zu, %zu octets)\n", p1d.size(),
              omni.size(), bad.size());

  // info et rejeu : mêmes trames et mêmes pings que le direct
  std::vector<std::string> out, errs;
  cli::CliContext c;
  c.out = [&](const std::string& l) { out.push_back(l); };
  c.err = [&](const std::string& l) { errs.push_back(l); };
  c.hbVersion = "0.0.0-essai";
  const auto has = [&](const std::string& what) {
    for (const auto& l : out)
      if (l.find(what) != std::string::npos) return true;
    return false;
  };
  const auto line = [](const std::string& name, const char* dev, const ConnectionStatus& s) {
    const auto& f = s.pingStats.framer;
    return "sonar " + name + " (" + dev + ") : " + std::to_string(f.frames) + " trames, " +
           std::to_string(f.badChecksum) + " sommes fausses, " + std::to_string(f.lostBytes) + " octets perdus";
  };
  CHECK(cli::RunCli({"hydrobridge", "info", dir.u8string()}, c) == 0);
  CHECK(has(line("ping", "Ping 1D", *sp)) && has(line("omni", "Omniscan 450", *so2)) &&
        has(line("abime", "Ping 1D", *sb)));
  CHECK(has("  120 pings de sondeur, dont 120 avec profil") && has("  60 pings latéraux (deux bords), 0 incomplets"));
  CHECK(has("SIMULATION : l'appareil annonce des données simulées"));
  out.clear();
  CHECK(cli::RunCli({"hydrobridge", "rejeu", dir.u8string(), "--sortie", (base / "rejeu").u8string()}, c) == 0);
  CHECK(has(line("ping", "Ping 1D", *sp)) && has(line("omni", "Omniscan 450", *so2)) &&
        has(line("abime", "Ping 1D", *sb)));
  CHECK(has("  60 pings latéraux (deux bords), 0 incomplets"));
  for (const auto& l : out)
    if (l.find("sonar ") != std::string::npos) std::printf("  rejeu : %s\n", l.c_str());
  std::printf("info et rejeu : brut relu, mêmes trames, sommes fausses, octets perdus et pings que le direct\n");
  fs::remove_all(base, ec);
  std::printf("protocole Ping : tous les essais réussis\n");
  return 0;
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
