// OpenBathy - HydroBridge : essais du renvoi de la navigation vers OpenCPN (T04b)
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

// Essais de la consigne T04b :
//  1. type de phrase (filtre) et contrôle des réglages : adresse, port, filtres, boucles (écoute sur toutes les
//     interfaces ou sur une adresse ; destination de cette machine, de diffusion, ou d'une autre machine) ;
//  2. renvoi seul (NavForwarder) sur des phrases fabriquées : filtre par connexion et par type, somme fausse,
//     $PHBSIM, réglages inverses ; file pleine : abandons comptés, ordre gardé ;
//  3. capture HydroSim rejouée (tests/hydrobridge/data/hydrosim_nmea0183.tsv, données SIMULÉES, jamais DATAtest)
//     vers deux acquisitions de deux connexions UDP chacune :
//       A : réglages par défaut → phrases reçues par un socket d'essai identiques octet pour octet à celles du brut
//           relu, dans l'ordre de chaque connexion, sommes fausses écartées, $PHBSIM renvoyée ;
//       B : GNSS « RMC, GGA », sondeur « aucune », $PHBSIM non renvoyée → sous-ensemble exact ;
//  4. boucle volontaire : renvoi vers le port d'écoute d'une connexion → démarrage refusé, message clair, aucun
//     fichier ;
//  5. destination absente : brut complet (aucune perte de phrase ni de source), renvoi sans effet sur l'acquisition.
// Usage : test_forward --capture <capture.tsv> [--dir <dossier temporaire>]
//   HB_TEST_LIGHT=1 : rejeu deux fois moins rapide.
// Les fichiers temporaires sont effacés à la fin si tout a réussi, gardés sinon.

#include "decode/Nmea0183.h"
#include "io/Acquisition.h"
#include "io/NavForwarder.h"
#include "io/RawReader.h"
#include "io/Transport.h"

#include "bathycore/util/FileOpen.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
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
using namespace hb::io;
using hb::decode::NmeaChecksumOk;

namespace {

std::string U8(const fs::path& p) { return p.u8string(); }

int64_t MonoNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

void SleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// Phrase fabriquée avec sa somme : « $<corps>*HH\r\n »
std::string Sentence(const std::string& body) {
  unsigned char x = 0;
  for (const char c : body) x = static_cast<unsigned char>(x ^ static_cast<unsigned char>(c));
  char sum[8];
  std::snprintf(sum, sizeof sum, "*%02X\r\n", x);
  return "$" + body + sum;
}

// ================================================================ capture HydroSim
struct Line {
  double t = 0;
  std::string output;
  std::string bytes;
};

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

bool LoadCapture(const std::string& path, std::vector<Line>& lines) {
  std::ifstream f;
  bathycore::util::OpenIn(f, path, std::ios::in | std::ios::binary);
  if (!f) return false;
  std::string row;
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
    Line l;
    l.t = std::strtod(c[0].c_str(), nullptr);
    l.output = c[1];
    if (!Unescape(row.substr(p), l.bytes)) return false;
    lines.push_back(l);
  }
  return !lines.empty();
}

// ================================================================ sockets d'essai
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

int LocalPort(Sock s) {
  sockaddr_in a{};
  socklen_t len = sizeof a;
  getsockname(s, reinterpret_cast<sockaddr*>(&a), &len);
  return ntohs(a.sin_port);
}

Sock BoundUdp(int port) {
  NetInit();
  Sock s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s == kNoSock) return s;
  const sockaddr_in a = Loopback(port);
  if (bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
    CloseSock(s);
    return kNoSock;
  }
  return s;
}

// Port UDP libre sur 127.0.0.1 (lié puis relâché)
int FreeUdpPort() {
  Sock s = BoundUdp(0);
  if (s == kNoSock) return 0;
  const int p = LocalPort(s);
  CloseSock(s);
  return p;
}

// Rôle d'OpenCPN : reçoit les datagrammes du renvoi
class Receiver {
 public:
  bool open() {
    s_ = BoundUdp(0);
    if (s_ == kNoSock) return false;
    int rcv = 8 << 20;
    setsockopt(s_, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&rcv), sizeof rcv);
    port_ = LocalPort(s_);
    th_ = std::thread([this] { run(); });
    return true;
  }
  ~Receiver() { close(); }
  void close() {
    stop_ = true;
    if (th_.joinable()) th_.join();
    if (s_ != kNoSock) CloseSock(s_);
    s_ = kNoSock;
  }
  int port() const { return port_; }
  std::vector<std::string> got() const {
    std::lock_guard<std::mutex> lk(m_);
    return got_;
  }
  size_t count() const {
    std::lock_guard<std::mutex> lk(m_);
    return got_.size();
  }

 private:
  void run() {
    std::vector<char> buf(70000);
    while (!stop_) {
#if defined(_WIN32)
      fd_set set;
      FD_ZERO(&set);
      FD_SET(s_, &set);
      timeval tv{0, 50000};
      if (select(0, &set, nullptr, nullptr, &tv) <= 0) continue;
#else
      pollfd p{s_, POLLIN, 0};
      if (poll(&p, 1, 50) <= 0) continue;
#endif
      const auto n = recvfrom(s_, buf.data(), static_cast<int>(buf.size()), 0, nullptr, nullptr);
      if (n <= 0) continue;
      std::lock_guard<std::mutex> lk(m_);
      got_.emplace_back(buf.data(), static_cast<size_t>(n));
    }
  }
  Sock s_ = kNoSock;
  int port_ = 0;
  std::atomic<bool> stop_{false};
  std::thread th_;
  mutable std::mutex m_;
  std::vector<std::string> got_;
};

// Attend que tout ce qui a été mis en file soit parti et reçu (au plus 10 s)
void WaitDrained(const Acquisition& a, const Receiver& r) {
  uint64_t last = UINT64_MAX;
  int64_t since = MonoNs();
  const int64_t end = MonoNs() + 10LL * 1000000000LL;
  while (MonoNs() < end) {
    const ForwardStatus st = a.forwardStatus();
    if (st.sent != last) {
      last = st.sent;
      since = MonoNs();
    } else if (r.count() >= st.sent && MonoNs() - since > 300000000LL) {
      return;
    }
    SleepMs(20);
  }
}

// Session du brut dans `dir` (créé ; le contrôle des boucles se fait avant toute écriture)
RawSessionOptions Session(const fs::path& dir, bool create = true) {
  std::error_code ec;
  if (create) fs::create_directories(dir, ec);
  RawSessionOptions o;
  o.dir = U8(dir);
  o.hbVersion = "0.0.0-essai";
  o.simulated = true;
  o.hydrosimSession = "t04ref00";
  o.registryJson = R"({"schema":"hydrosim-set/1","name":"OpenBathy T04 NMEA 0183 direct"})";
  return o;
}

ConnectionConfig Udp(const std::string& name, const std::string& address, int port) {
  ConnectionConfig c;
  c.name = name;
  c.kind = ConnectionKind::Udp;
  c.address = address;
  c.port = port;
  return c;
}

// Messages du brut relu, par canal, dans l'ordre du fichier
int ReadRaw(const fs::path& dir, const std::string& sid, std::map<std::string, std::vector<std::string>>& data) {
  RawSessionReader r;
  CHECK(r.open(RawSessionReader::FindFiles(U8(dir), sid)));
  CHECK(r.forEach(
      [&](const RawMessage& m) {
        if (m.channel->topic.rfind("/raw/", 0) == 0) data[m.channel->topic].push_back(m.text());
        return true;
      },
      RawOrder::File));
  return 0;
}

// Ports UDP réellement écoutés par les connexions (port 0 : tiré par le système)
bool WaitPorts(const Acquisition& a, std::vector<int>& ports) {
  const int64_t end = MonoNs() + 5LL * 1000000000LL;
  while (MonoNs() < end) {
    const auto st = a.status();
    ports.clear();
    for (const auto& s : st)
      if (s.open && s.localPort > 0) ports.push_back(s.localPort);
    if (ports.size() == st.size()) return true;
    SleepMs(20);
  }
  return false;
}

// ================================================================ 1. type de phrase, réglages, boucles
int TestConfig() {
  CHECK(SentenceType("$GPRMC,1,2*00\r\n") == "RMC");
  CHECK(SentenceType("$GNGGA,1*00\r\n") == "GGA");
  CHECK(SentenceType("$SDDPT,3.4,0.5*00\r\n") == "DPT");
  CHECK(SentenceType("!AIVDM,1,1*00\r\n") == "VDM");
  CHECK(SentenceType("$PHBSIM,1,t04*00\r\n") == "PHBSIM");
  CHECK(SentenceType("$HDT*00") == "HDT");
  CHECK(SentenceType("GPRMC,1") == "");
  CHECK(SentenceType("$,1") == "");

  const int p = 47123;
  std::string err;
  ForwardConfig f;
  CHECK(f.enabled && f.address == "127.0.0.1" && f.port == 10111 && !f.badChecksum && f.hbsim);  // A-VALIDER Q20
  // écoute par défaut de HydroBridge (10110, toutes les interfaces) : pas de boucle vers 10111
  CHECK(CheckForwardConfig(f, {Udp("nmea", "", 10110)}, err));

  f.port = p;
  struct Case {
    std::string listen, dest;
    bool ok;
  };
  std::vector<Case> cases = {
      {"", "127.0.0.1", false},          {"", "localhost", false},          {"", "0.0.0.0", false},
      {"", "127.0.0.2", false},          {"", "255.255.255.255", false},    {"", "::1", false},
      {"", "192.0.2.10", true},          {"0.0.0.0", "127.0.0.1", false},   {"127.0.0.1", "127.0.0.1", false},
      {"127.0.0.1", "0.0.0.0", false},   {"127.0.0.1", "192.0.2.10", true}, {"127.0.0.1", "127.0.0.2", true},
      {"192.0.2.10", "192.0.2.10", false}};
  const LocalAddresses local = ListLocalAddresses();
  std::string lanText, bcastText;
  char txt[64];
  for (const auto& a : local.unicast)
    if (a.family == 4 && !IsLoopbackAddress(a) && lanText.empty() && inet_ntop(AF_INET, a.bytes, txt, sizeof txt))
      lanText = txt;
  for (const auto& a : local.broadcast)
    if (bcastText.empty() && inet_ntop(AF_INET, a.bytes, txt, sizeof txt)) bcastText = txt;
  if (!lanText.empty()) {
    cases.push_back({"", lanText, false});
    cases.push_back({lanText, lanText, false});
    cases.push_back({lanText, "0.0.0.0", false});
  }
  if (!bcastText.empty()) cases.push_back({"", bcastText, false});
  std::printf("  adresses de cette machine : %zu, diffusion : %zu (essayées : %s, %s)\n", local.unicast.size(),
              local.broadcast.size(), lanText.empty() ? "-" : lanText.c_str(),
              bcastText.empty() ? "-" : bcastText.c_str());
  for (const Case& c : cases) {
    f.address = c.dest;
    err.clear();
    const bool ok = CheckForwardConfig(f, {Udp("gnss", c.listen, p)}, err);
    if (ok != c.ok) {
      std::printf("ÉCHEC boucle : écoute « %s », renvoi « %s » : %s (%s)\n", c.listen.c_str(), c.dest.c_str(),
                  ok ? "accepté" : "refusé", err.c_str());
      return 1;
    }
    if (!ok && err.find("renvoi refusé : HydroBridge écoute déjà") == std::string::npos) {
      std::printf("ÉCHEC message : %s\n", err.c_str());
      return 1;
    }
  }
  f.address = "127.0.0.1";
  CHECK(!CheckForwardConfig(f, {Udp("gnss", "", p)}, err));
  CHECK(err == "renvoi refusé : HydroBridge écoute déjà 0.0.0.0:47123 (connexion gnss) — choisir un autre port");
  // autre port, TCP sur le même port, port 0 (essais), renvoi inactif : acceptés
  CHECK(CheckForwardConfig(f, {Udp("gnss", "", p + 1)}, err));
  ConnectionConfig tcp = Udp("tcp", "127.0.0.1", p);
  tcp.kind = ConnectionKind::Tcp;
  CHECK(CheckForwardConfig(f, {tcp}, err));
  CHECK(CheckForwardConfig(f, {Udp("gnss", "", 0)}, err));
  ForwardConfig off = f;
  off.enabled = false;
  CHECK(CheckForwardConfig(off, {Udp("gnss", "", p)}, err));

  // réglages refusés
  const std::vector<ConnectionConfig> conns = {Udp("gnss", "", 10110), Udp("sonde", "", 10112)};
  ForwardConfig g;
  g.address = "opencpn.local";
  CHECK(!CheckForwardConfig(g, conns, err) && err.find("adresse invalide") != std::string::npos);
  g = ForwardConfig();
  g.port = 0;
  CHECK(!CheckForwardConfig(g, conns, err) && err.find("port invalide") != std::string::npos);
  g.port = 70000;
  CHECK(!CheckForwardConfig(g, conns, err));
  g = ForwardConfig();
  g.filters = {{"inconnue", ForwardSelect::All, {}}};
  CHECK(!CheckForwardConfig(g, conns, err) && err.find("connexion inconnue") != std::string::npos);
  g.filters = {{"gnss", ForwardSelect::Types, {}}};
  CHECK(!CheckForwardConfig(g, conns, err) && err.find("aucun type") != std::string::npos);
  g.filters = {{"gnss", ForwardSelect::Types, {"R-C"}}};
  CHECK(!CheckForwardConfig(g, conns, err) && err.find("type de phrase invalide") != std::string::npos);
  g.filters = {{"gnss", ForwardSelect::All, {}}, {"gnss", ForwardSelect::None, {}}};
  CHECK(!CheckForwardConfig(g, conns, err) && err.find("en double") != std::string::npos);
  g.filters = {{"gnss", ForwardSelect::Types, {"rmc", "GGA"}}, {"sonde", ForwardSelect::None, {}}};
  CHECK(CheckForwardConfig(g, conns, err));
  g.address = "::1";
  CHECK(CheckForwardConfig(g, conns, err));
  return 0;
}

// ================================================================ 2. renvoi seul
int TestForwarder() {
  Receiver r;
  CHECK(r.open());
  const std::vector<ConnectionConfig> conns = {Udp("gnss", "", 10110), Udp("sonde", "", 10112),
                                               Udp("ais", "", 10113)};
  const std::string rmc = Sentence("GPRMC,100000.00,A,4822.8072,N,00429.5386,W,6.0,90.0,261126,,,A");
  const std::string gga = Sentence("GNGGA,100000.00,4822.8072,N,00429.5386,W,1,12,0.8,1.0,M,50.0,M,,");
  const std::string zda = Sentence("GPZDA,100000.00,26,11,2026,00,00");
  const std::string dpt = Sentence("SDDPT,12.3,0.5");
  const std::string sim = Sentence("PHBSIM,1,t04ref00,essai,0.000,0");
  std::string bad = rmc;
  bad[bad.size() - 3] = bad[bad.size() - 3] == '0' ? '1' : '0';  // somme fausse
  const std::string cut = "$GPGGA,100001.00,4822.8";            // phrase coupée, sans somme
  const std::string vdm = "!" + Sentence("AIVDM,1,1,,A,13aEOK?P00PD2wVMdLDRhgvL289?,0").substr(1);

  // a) réglages par défaut, sauf AIS : liste de types
  {
    ForwardConfig f;
    f.port = r.port();
    f.filters = {{"ais", ForwardSelect::Types, {"vdm"}}};
    std::string err;
    CHECK(CheckForwardConfig(f, conns, err));
    NavForwarder fw;
    fw.start(f, conns);
    CHECK(fw.status().open && fw.status().enabled);
    CHECK(fw.status().destination == "127.0.0.1:" + std::to_string(r.port()));
    for (const auto& s : {rmc, bad, sim, gga, cut, zda}) fw.offer(0, s);
    for (const auto& s : {sim, dpt}) fw.offer(1, s);
    for (const auto& s : {rmc, vdm}) fw.offer(2, s);
    fw.offer(7, rmc);  // connexion inconnue : ignorée
    const int64_t end = MonoNs() + 3000000000LL;
    while (r.count() < 7 && MonoNs() < end) SleepMs(10);
    SleepMs(100);
    fw.stop();
    const std::vector<std::string> want = {rmc, sim, gga, zda, sim, dpt, vdm};
    CHECK(r.got() == want);
    const ForwardStatus st = fw.status();
    CHECK(st.sent == 7 && st.badChecksum == 2 && st.filtered == 1 && st.dropped == 0 && st.sendErrors == 0);
    CHECK(!st.open);
  }
  // b) réglages inverses : sommes fausses renvoyées, $PHBSIM non, GNSS « aucune », sondeur « DPT »
  {
    Receiver r2;
    CHECK(r2.open());
    ForwardConfig f;
    f.port = r2.port();
    f.badChecksum = true;
    f.hbsim = false;
    f.filters = {{"gnss", ForwardSelect::None, {}}, {"sonde", ForwardSelect::Types, {"DPT", "PHBSIM"}}};
    NavForwarder fw;
    fw.start(f, conns);
    for (const auto& s : {rmc, sim}) fw.offer(0, s);
    for (const auto& s : {sim, dpt, bad, cut}) fw.offer(1, s);
    for (const auto& s : {cut, sim}) fw.offer(2, s);
    const int64_t end = MonoNs() + 3000000000LL;
    while (r2.count() < 2 && MonoNs() < end) SleepMs(10);
    SleepMs(100);
    fw.stop();
    const std::vector<std::string> want = {dpt, cut};  // sonde : $PHBSIM réglé non ; AIS (toutes) : phrase coupée
    CHECK(r2.got() == want);
    const ForwardStatus st = fw.status();
    CHECK(st.sent == 2 && st.filtered == 6 && st.badChecksum == 0);
  }
  // c) inactif : rien n'est envoyé ni compté
  {
    Receiver r3;
    CHECK(r3.open());
    ForwardConfig f;
    f.enabled = false;
    f.port = r3.port();
    NavForwarder fw;
    fw.start(f, conns);
    fw.offer(0, rmc);
    SleepMs(200);
    CHECK(r3.count() == 0);
    const ForwardStatus st = fw.status();
    CHECK(!st.enabled && !st.open && st.sent == 0 && st.filtered == 0);
  }
  // d) file pleine : phrases abandonnées et comptées, jamais d'attente ; ce qui part garde l'ordre
  {
    Receiver r4;
    CHECK(r4.open());
    ForwardConfig f;
    f.port = r4.port();
    f.queueBytes = 2048;
    NavForwarder fw;
    fw.start(f, conns);
    const int n = 50000;
    std::vector<std::string> sent;
    sent.reserve(n);
    for (int i = 0; i < n; ++i) sent.push_back(Sentence("GPZDA,1000" + std::to_string(i) + ".00,26,11,2026,00,00"));
    const int64_t t0 = MonoNs();
    for (const auto& s : sent) fw.offer(0, s);
    const double ms = static_cast<double>(MonoNs() - t0) / 1e6;
    const int64_t end = MonoNs() + 5000000000LL;
    uint64_t last = 0;
    for (;;) {
      SleepMs(200);
      const ForwardStatus st = fw.status();
      if ((st.sent + st.dropped + st.sendErrors == static_cast<uint64_t>(n) && r4.count() >= st.sent &&
           st.sent == last) ||
          MonoNs() > end)
        break;
      last = st.sent;
    }
    fw.stop();
    const ForwardStatus st = fw.status();
    std::printf("  file pleine : %d phrases offertes en %.1f ms, %llu renvoyées, %llu abandonnées\n", n, ms,
                static_cast<unsigned long long>(st.sent), static_cast<unsigned long long>(st.dropped));
    CHECK(st.sent + st.dropped == static_cast<uint64_t>(n) && st.sendErrors == 0);
    CHECK(st.dropped > 0);
    const auto got = r4.got();
    CHECK(!got.empty() && got.size() <= st.sent);  // pertes du socket d'essai tolérées (tampon de réception)
    size_t k = 0;  // sous-suite dans l'ordre
    for (const auto& g : got) {
      while (k < sent.size() && sent[k] != g) ++k;
      CHECK(k < sent.size());
      ++k;
    }
  }
  return 0;
}

// ================================================================ 3. capture HydroSim rejouée
struct Expect {
  std::vector<std::string> gnss, sonde;  // phrases à renvoyer, ordre du brut (hors $PHBSIM)
  size_t sim = 0;                        // $PHBSIM à renvoyer
};

int TestReplay(const fs::path& base, const std::vector<Line>& capture, double speed) {
  Receiver ra, rb;
  CHECK(ra.open() && rb.open());
  const std::vector<ConnectionConfig> conns = {Udp("gnss", "127.0.0.1", 0), Udp("sonde", "127.0.0.1", 0)};
  ForwardConfig fa;
  fa.port = ra.port();
  ForwardConfig fb;
  fb.port = rb.port();
  fb.hbsim = false;
  fb.filters = {{"gnss", ForwardSelect::Types, {"RMC", "GGA"}}, {"sonde", ForwardSelect::None, {}}};
  Acquisition a, b;
  CHECK(a.start(Session(base / "a"), conns, SentenceSink(), &fa));
  CHECK(b.start(Session(base / "b"), conns, SentenceSink(), &fb));
  std::vector<int> pa, pb;
  CHECK(WaitPorts(a, pa) && WaitPorts(b, pb));

  Sock out = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(out != kNoSock);
  std::map<std::string, size_t> emitted;
  const int64_t t0 = MonoNs();
  for (const Line& l : capture) {
    const int k = l.output == "gnss0183" ? 0 : (l.output == "sonde0183" ? 1 : -1);
    if (k < 0) continue;
    const int64_t at = t0 + static_cast<int64_t>(l.t * 1e9 / speed);
    while (MonoNs() < at) SleepMs(1);
    for (const int port : {pa[static_cast<size_t>(k)], pb[static_cast<size_t>(k)]}) {
      const sockaddr_in to = Loopback(port);
      sendto(out, l.bytes.data(), static_cast<int>(l.bytes.size()), 0, reinterpret_cast<const sockaddr*>(&to),
             sizeof to);
    }
    ++emitted[l.output];
  }
  CloseSock(out);
  SleepMs(500);
  WaitDrained(a, ra);
  WaitDrained(b, rb);
  const ForwardStatus sa = a.forwardStatus(), sb = b.forwardStatus();
  const auto csa = a.status(), csb = b.status();
  const std::string sida = a.recorder().sessionId(), sidb = b.recorder().sessionId();
  CHECK(a.stop());
  CHECK(b.stop());

  // brut complet ; attendu tiré du brut relu (phrases telles que reçues)
  std::map<std::string, std::vector<std::string>> rawA, rawB;
  CHECK(ReadRaw(base / "a", sida, rawA) == 0);
  CHECK(ReadRaw(base / "b", sidb, rawB) == 0);
  CHECK(rawA["/raw/gnss"].size() == emitted["gnss0183"] && rawA["/raw/sonde"].size() == emitted["sonde0183"]);
  CHECK(rawB["/raw/gnss"] == rawA["/raw/gnss"] && rawB["/raw/sonde"] == rawA["/raw/sonde"]);
  for (const auto& st : csa) CHECK(!st.recordError);

  Expect e;
  size_t bad = 0;
  for (const char* topic : {"/raw/gnss", "/raw/sonde"})
    for (const auto& s : rawA[topic]) {
      if (!NmeaChecksumOk(s)) {
        ++bad;
        continue;
      }
      if (SentenceType(s) == "PHBSIM") {
        ++e.sim;
        continue;
      }
      (std::strcmp(topic, "/raw/gnss") == 0 ? e.gnss : e.sonde).push_back(s);
    }
  // A : chaque phrase reçue est celle du brut, octet pour octet, dans l'ordre de sa connexion
  const auto got = ra.got();
  Expect g;
  for (const auto& s : got) {
    const std::string t = SentenceType(s);
    if (t == "PHBSIM") ++g.sim;
    else if (t == "DPT" || t == "DBT") g.sonde.push_back(s);
    else g.gnss.push_back(s);
  }
  std::printf("  A : %zu phrases reçues (GNSS %zu, sondeur %zu, $PHBSIM %zu), %zu sommes fausses écartées\n",
              got.size(), g.gnss.size(), g.sonde.size(), g.sim, bad);
  CHECK(!e.gnss.empty() && !e.sonde.empty() && e.sim >= 2 && bad > 0);
  CHECK(g.gnss == e.gnss);
  CHECK(g.sonde == e.sonde);
  CHECK(g.sim == e.sim);
  CHECK(sa.sent == got.size() && sa.badChecksum == bad && sa.filtered == 0 && sa.dropped == 0 &&
        sa.sendErrors == 0);

  // B : GNSS RMC + GGA seulement
  std::vector<std::string> wantB;
  size_t gnssBad = 0, gnssOther = 0;
  for (const auto& s : rawA["/raw/gnss"]) {
    if (!NmeaChecksumOk(s)) ++gnssBad;
    else if (SentenceType(s) == "RMC" || SentenceType(s) == "GGA") wantB.push_back(s);
    else ++gnssOther;
  }
  const auto gotB = rb.got();
  std::printf("  B : %zu phrases reçues (RMC, GGA), %llu écartées par le choix\n", gotB.size(),
              static_cast<unsigned long long>(sb.filtered));
  CHECK(gotB == wantB);
  CHECK(sb.sent == wantB.size() && sb.badChecksum == gnssBad &&
        sb.filtered == gnssOther + rawA["/raw/sonde"].size() && sb.dropped == 0);
  return 0;
}

// ================================================================ 4. boucle volontaire
int TestLoop(const fs::path& base) {
  const int p = FreeUdpPort();
  CHECK(p > 0);
  for (const char* listen : {"", "127.0.0.1"}) {
    const fs::path dir = base / ("boucle" + std::to_string(std::strlen(listen)));
    ForwardConfig f;
    f.port = p;
    Acquisition a;
    CHECK(!a.start(Session(dir, false), {Udp("gnss", listen, p)}, SentenceSink(), &f));
    std::printf("  boucle refusée : %s\n", a.error().c_str());
    CHECK(a.error().find("renvoi refusé : HydroBridge écoute déjà") != std::string::npos);
    CHECK(a.error().find(":" + std::to_string(p) + " (connexion gnss)") != std::string::npos);
    CHECK(!a.running());
    std::error_code ec;
    CHECK(!fs::exists(dir, ec));  // aucun brut ouvert
  }
  return 0;
}

// ================================================================ 5. destination absente
int TestAbsent(const fs::path& base, const std::vector<Line>& capture, double speed) {
  const int dead = FreeUdpPort();  // personne n'écoute
  CHECK(dead > 0);
  ForwardConfig f;
  f.port = dead;
  Acquisition a;
  CHECK(a.start(Session(base / "absent"), {Udp("gnss", "127.0.0.1", 0)}, SentenceSink(), &f));
  std::vector<int> ports;
  CHECK(WaitPorts(a, ports));
  Sock out = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(out != kNoSock);
  const sockaddr_in to = Loopback(ports[0]);
  size_t emitted = 0, good = 0;
  const int64_t t0 = MonoNs();
  for (const Line& l : capture) {
    if (l.output != "gnss0183") continue;
    if (l.t > 60) break;
    const int64_t at = t0 + static_cast<int64_t>(l.t * 1e9 / speed);
    while (MonoNs() < at) SleepMs(1);
    sendto(out, l.bytes.data(), static_cast<int>(l.bytes.size()), 0, reinterpret_cast<const sockaddr*>(&to),
           sizeof to);
    ++emitted;
    if (NmeaChecksumOk(l.bytes)) ++good;
  }
  CloseSock(out);
  SleepMs(500);
  const ForwardStatus st = a.forwardStatus();
  const auto cs = a.status();
  const std::string sid = a.recorder().sessionId();
  CHECK(a.stop());
  std::map<std::string, std::vector<std::string>> raw;
  CHECK(ReadRaw(base / "absent", sid, raw) == 0);
  std::printf("  destination absente : %zu phrases dans le brut ; renvoi : %llu envoyées, %llu abandonnées, %llu "
              "erreurs%s%s\n",
              raw["/raw/gnss"].size(), static_cast<unsigned long long>(st.sent),
              static_cast<unsigned long long>(st.dropped), static_cast<unsigned long long>(st.sendErrors),
              st.lastError.empty() ? "" : " : ", st.lastError.c_str());
  CHECK(raw["/raw/gnss"].size() == emitted);
  CHECK(cs.size() == 1 && cs[0].sentences == emitted && cs[0].losses == 0 && !cs[0].recordError);
  CHECK(st.sent + st.dropped + st.sendErrors == good);
  return 0;
}

int Run(const std::vector<std::string>& args) {
  fs::path dir = fs::current_path() / "hb_test_forward";
  std::string capturePath;
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--dir" && i + 1 < args.size()) dir = fs::u8path(args[++i]);
    else if (args[i] == "--capture" && i + 1 < args.size()) capturePath = args[++i];
    else {
      std::printf("usage : test_forward --capture <capture.tsv> [--dir <dossier>]\n");
      return 2;
    }
  }
  std::vector<Line> capture;
  if (capturePath.empty() || !LoadCapture(capturePath, capture)) {
    std::printf("capture HydroSim illisible : %s\n", capturePath.c_str());
    return 1;
  }
  std::printf("capture HydroSim (données simulées) : %zu phrases\n", capture.size());
  const char* light = std::getenv("HB_TEST_LIGHT");
  const bool isLight = light && *light && std::strcmp(light, "0") != 0;
  const double speed = isLight ? 10.0 : 20.0;
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  CHECK(!ec);
  NetInit();
  int fail = 0;
  std::printf("1. type de phrase, réglages, boucles\n");
  fail = TestConfig();
  if (!fail) {
    std::printf("2. renvoi seul\n");
    fail = TestForwarder();
  }
  if (!fail) {
    std::printf("3. capture HydroSim rejouée (×%.0f)\n", speed);
    fail = TestReplay(dir, capture, speed);
  }
  if (!fail) {
    std::printf("4. boucle volontaire\n");
    fail = TestLoop(dir);
  }
  if (!fail) {
    std::printf("5. destination absente\n");
    fail = TestAbsent(dir, capture, speed);
  }
  if (fail) {
    std::printf("ÉCHEC : fichiers gardés dans %s\n", U8(dir).c_str());
    return 1;
  }
  fs::remove_all(dir, ec);
  std::printf("tous les essais du renvoi vers OpenCPN réussis\n");
  return 0;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> args;
  for (int i = 0; i < argc; ++i) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string u(n > 0 ? static_cast<size_t>(n) : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &u[0], n, nullptr, nullptr);
    if (!u.empty()) u.pop_back();
    args.push_back(u);
  }
  return Run(args);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
