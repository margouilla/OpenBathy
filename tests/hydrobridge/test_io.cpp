// HydroBridge_pi - acquisition et traitement des instruments pour OpenCPN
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

// Essais de la couche fichier MCAP (hb_io), repris de l'essai MCAP du 2026-11-27
// (essais/mcap/hb_mcap_essai.cpp, docs/HydroBridge_pi-essai-mcap.md) :
//  1. écriture de 10 min au profil « hydrobridge », relecture : 6063 messages,
//     1 phrase NMEA à somme fausse conservée ;
//  2. arrêt brutal (ni résumé ni pied) + coupure de 37 octets : 6062 messages ;
//  3. chemin accentué (dossier « Données été ») : 609 messages (60 s) ;
//  4. --gros : fichier > 4 Gio, positions 64 bits (non lancé par défaut).
// Données SIMULÉES (marquées « simulated » dans le fichier).
//
// Usage : test_io [--dir <dossier temporaire>] [--gros]
//   HB_TEST_LIGHT=1 : essais allégés (émulation qemu) : 60 s au lieu de 600 s.
// Les fichiers temporaires sont effacés à la fin si tout a réussi, gardés sinon.

#include "bathycore/util/FileOpen.h"
#include "io/McapFile.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

namespace fs = std::filesystem;
using hb::io::HbFileReader;
using hb::io::HbFileWriter;

namespace {

constexpr uint64_t T0 = 1795780800000000000ull;  // 2026-11-27 12:00:00 UTC en ns (brut MCAP)
constexpr uint64_t kSec = 1000000000ull;

fs::path P(const std::string& u8) { return fs::u8path(u8); }
std::string U8(const fs::path& p) { return p.u8string(); }

double Since(std::chrono::steady_clock::time_point t) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}

// ---- simulation d'un arrêt brutal : à partir de cut(), plus rien n'atteint le disque.
// Le fichier contient alors exactement ce qui était écrit et vidé avant l'arrêt
// (blocs fermés, sans enregistrement DataEnd, résumé ni pied).
class CutSink final : public mcap::IWritable {
 public:
  explicit CutSink(HbFileWriter& out) : out_(out) {}
  void cut() { cut_ = true; }
  void handleWrite(const std::byte* data, uint64_t size) override {
    if (!cut_) out_.handleWrite(data, size);
    size_ += size;
  }
  void end() override { out_.end(); }
  void flush() override { if (!cut_) out_.flush(); }
  uint64_t size() const override { return size_; }

 private:
  HbFileWriter& out_;
  bool cut_ = false;
  uint64_t size_ = 0;
};

int Checksum(const std::string& body) {
  int c = 0;
  for (char ch : body) c ^= static_cast<unsigned char>(ch);
  return c;
}

std::string Nmea(const std::string& body) {
  char buf[8];
  std::snprintf(buf, sizeof buf, "*%02X\r\n", Checksum(body));
  return "$" + body + buf;
}

// Écrit `seconds` secondes simulées au profil « hydrobridge » (même contenu que l'essai MCAP).
// brutal : arrêt brutal après le dernier bloc (ni résumé ni pied de fichier).
int WriteSession(const std::string& path, int seconds, bool brutal) {
  HbFileWriter file;
  CHECK(file.open(path));
  CutSink out(file);
  mcap::McapWriter w;
  mcap::McapWriterOptions opt("hydrobridge");
  opt.library = "hydrobridge-test/0.0.1 mcap-cpp/" MCAP_LIBRARY_VERSION;
  opt.compression = mcap::Compression::None;  // défaut de la bibliothèque : zstd
  opt.chunkSize = 1 << 20;                    // garde-fou ; le bloc est aussi fermé chaque seconde
  w.open(out, opt);

  mcap::Metadata meta;
  meta.name = "session";
  meta.metadata = {{"session", "3f2a0000-0000-4000-8000-000000000001"},
                   {"file_index", "1"},
                   {"hb_version", "0.0.1"},
                   {"simulated", "true"},
                   {"hydrosim_session", "test_io"}};
  CHECK(w.write(meta).ok());

  const std::string reg =
      R"({"schema":"hydrosim-set/1","devices":[{"id":"dst810","lever_arm_m":[1.2,0.0,0.9]}]})";
  mcap::Attachment att;
  att.name = "registry.json";
  att.mediaType = "application/json";
  att.logTime = T0;
  att.createTime = T0;
  att.data = reinterpret_cast<const std::byte*>(reg.data());
  att.dataSize = reg.size();
  CHECK(w.write(att).ok());

  // schéma 0 = pas de schéma ; encodages propres au profil
  mcap::Channel c0183("/raw/udp10110", "nmea0183", 0,
                      {{"transport", "UDP:10110"}, {"via", "direct"}, {"simulated", "true"}});
  mcap::Channel cyd("/raw/udp1457", "n2k-ydraw", 0,
                    {{"transport", "UDP:1457"}, {"via", "direct"}, {"simulated", "true"}});
  mcap::Schema evs("hb.event", "jsonschema", std::string("{}"));
  w.addSchema(evs);
  mcap::Channel cev("/hb/events", "json", evs.id);
  mcap::Channel cclk("/hb/clock", "json", evs.id);
  w.addChannel(c0183);
  w.addChannel(cyd);
  w.addChannel(cev);
  w.addChannel(cclk);

  std::map<uint16_t, uint32_t> seq;
  bool ok = true;
  auto put = [&](const mcap::Channel& c, uint64_t t, const std::string& s) {
    mcap::Message m;
    m.channelId = c.id;
    m.sequence = ++seq[c.id];
    m.logTime = t;
    m.publishTime = t;
    m.data = reinterpret_cast<const std::byte*>(s.data());
    m.dataSize = s.size();
    const auto r = w.write(m);
    if (!r.ok()) {
      std::printf("écriture : %s\n", r.message.c_str());
      ok = false;
    }
  };

  put(cev, T0, R"({"type":"line_start","line":1})");
  for (int s = 0; s < seconds; ++s) {
    const uint64_t ts = T0 + static_cast<uint64_t>(s) * kSec;
    char body[160];
    // messages écrits dans l'ordre de leur heure de réception (log_time croissant)
    if (s % 10 == 0) {
      std::snprintf(body, sizeof body, R"({"mono_ns":%llu,"system_utc_ns":%llu})",
                    static_cast<unsigned long long>(static_cast<uint64_t>(s) * kSec),
                    static_cast<unsigned long long>(ts));
      put(cclk, ts, body);
    }
    // une phrase à somme de contrôle fausse, gardée telle quelle
    if (s == 3) put(c0183, ts + 1000000, "$SDDPT,12.40,0.90,*00\r\n");
    for (int k = 0; k < 5; ++k) {  // sondeur à 5 Hz
      const uint64_t t = ts + static_cast<uint64_t>(k) * 200000000ull;
      std::snprintf(body, sizeof body, "SDDPT,%.2f,0.90,", 12.4 + 0.01 * ((s * 5 + k) % 30));
      put(c0183, t + 1500000, Nmea(body));
      // trame YD RAW : heure locale, sens, identifiant CAN, octets
      std::snprintf(body, sizeof body, "08:00:%02d.%03d R 09F80103 31 A6 F2 1C 4C D6 52 FD\r\n",
                    s % 60, k * 200);
      put(cyd, t + 2100000, body);
    }
    w.closeLastChunk();     // un bloc par seconde
    w.dataSink()->flush();  // vidé sur disque : perte maximale ≈ 1 s
  }
  put(cev, T0 + static_cast<uint64_t>(seconds) * kSec, R"({"type":"line_end","line":1})");

  if (brutal) {
    w.closeLastChunk();
    w.dataSink()->flush();
    out.cut();  // arrêt brutal : la suite (DataEnd, résumé, pied) n'atteint pas le disque
  }
  w.close();
  file.end();
  CHECK(ok);
  CHECK(!file.failed());
  return 0;
}

struct ReadResult {
  std::string profile;
  std::map<std::string, long long> byTopic;
  long long total = 0;
  long long badChecksum = 0;
  long long problems = 0;
  bool logTimeOrdered = true;
  bool allSimulated = true;
  bool hasSummary = false;
  bool hasSessionMeta = false;
  bool hasRegistry = false;
};

// Relit un fichier, avec reprise sans résumé (fichier tronqué).
int ReadSession(const std::string& path, ReadResult& res) {
  HbFileReader in;
  CHECK(in.open(path));
  mcap::McapReader r;
  const auto st = r.open(in);
  if (!st.ok()) std::printf("ouverture : %s\n", st.message.c_str());
  CHECK(st.ok());
  (void)r.readSummary(mcap::ReadSummaryMethod::AllowFallbackScan, [](const mcap::Status&) {});
  res.profile = r.header() ? r.header()->profile : "?";
  res.hasSummary = r.footer().has_value();
  res.hasSessionMeta = r.metadataIndexes().count("session") == 1;
  res.hasRegistry = r.attachmentIndexes().count("registry.json") == 1;
  uint64_t last = 0;
  auto onProblem = [&](const mcap::Status&) { ++res.problems; };
  for (const auto& mv : r.readMessages(onProblem)) {
    ++res.total;
    ++res.byTopic[mv.channel->topic];
    if (mv.message.logTime < last) res.logTimeOrdered = false;
    last = mv.message.logTime;
    if (mv.channel->topic.rfind("/raw/", 0) == 0) {
      const auto it = mv.channel->metadata.find("simulated");
      if (it == mv.channel->metadata.end() || it->second != "true") res.allSimulated = false;
    }
    if (mv.channel->messageEncoding == "nmea0183") {
      const std::string s(reinterpret_cast<const char*>(mv.message.data),
                          static_cast<size_t>(mv.message.dataSize));
      const auto star = s.find('*');
      CHECK(s.size() > 4 && s[0] == '$' && star != std::string::npos);
      const int want = static_cast<int>(std::strtol(s.c_str() + star + 1, nullptr, 16));
      if (Checksum(s.substr(1, star - 1)) != want) ++res.badChecksum;
    }
  }
  r.close();
  return 0;
}

void Print(const char* what, const ReadResult& r) {
  std::printf("  %s : %lld messages, %lld phrase(s) à somme fausse, résumé %s\n", what, r.total,
              r.badChecksum, r.hasSummary ? "présent" : "absent");
  for (const auto& [k, v] : r.byTopic) std::printf("    %-16s %lld\n", k.c_str(), v);
}

// Nombre de messages attendus par canal pour `seconds` secondes (multiple de 10).
std::map<std::string, long long> Expected(int seconds, bool withLineEnd) {
  return {{"/raw/udp10110", 5LL * seconds + 1},
          {"/raw/udp1457", 5LL * seconds},
          {"/hb/events", withLineEnd ? 2 : 1},
          {"/hb/clock", seconds / 10}};
}

long long Sum(const std::map<std::string, long long>& m) {
  long long n = 0;
  for (const auto& kv : m) n += kv.second;
  return n;
}

// ---- 1 et 2 : fichier complet, puis arrêt brutal + coupure
int TestSession(const fs::path& dir, int seconds) {
  const auto t = std::chrono::steady_clock::now();
  const std::string ok = U8(dir / "ok.hbr.mcap");
  CHECK(WriteSession(ok, seconds, false) == 0);
  ReadResult r;
  CHECK(ReadSession(ok, r) == 0);
  Print("fichier complet", r);
  const auto want = Expected(seconds, true);
  CHECK(r.profile == "hydrobridge");
  CHECK(r.hasSummary && r.hasSessionMeta && r.hasRegistry);
  CHECK(r.byTopic == want);
  CHECK(r.total == Sum(want));
  CHECK(seconds != 600 || r.total == 6063);
  CHECK(r.badChecksum == 1);
  CHECK(r.problems == 0);
  CHECK(r.logTimeOrdered && r.allSimulated);

  const std::string cut = U8(dir / "tronque.hbr.mcap");
  CHECK(WriteSession(cut, seconds, true) == 0);
  std::error_code ec;
  const auto size = fs::file_size(P(cut), ec);
  CHECK(!ec && size > 37);
  fs::resize_file(P(cut), size - 37, ec);  // coupure au milieu du dernier enregistrement
  CHECK(!ec);
  ReadResult rc;
  CHECK(ReadSession(cut, rc) == 0);
  Print("arrêt brutal, 37 octets coupés", rc);
  CHECK(rc.profile == "hydrobridge" && !rc.hasSummary);
  CHECK(rc.byTopic == Expected(seconds, false));  // seul le dernier bloc (line_end) est perdu
  CHECK(rc.total == r.total - 1);
  CHECK(seconds != 600 || rc.total == 6062);
  CHECK(rc.badChecksum == 1);
  CHECK(rc.logTimeOrdered && rc.allSimulated);
  std::printf("session de %d s : OK (%.1f s)\n", seconds, Since(t));
  return 0;
}

// ---- 3 : chemin accentué et espace (dossiers « Documents\Données » des utilisateurs)
int TestAccents(const fs::path& dir) {
  const fs::path sub = dir / P(u8"Données été");
  std::error_code ec;
  fs::create_directories(sub, ec);
  CHECK(!ec);
  const std::string f = U8(sub / P(u8"accents_été.hbr.mcap"));
  CHECK(WriteSession(f, 60, false) == 0);
  CHECK(fs::exists(sub / P(u8"accents_été.hbr.mcap")));
  ReadResult r;
  CHECK(ReadSession(f, r) == 0);
  CHECK(r.total == 609 && r.badChecksum == 1 && r.hasSummary);
  // la fonction d'ouverture seule, en lecture et en écriture
  const std::string g = U8(sub / P(u8"crème brûlée.txt"));
  std::FILE* w = bathycore::util::OpenUtf8(g, "wb");
  CHECK(w != nullptr);
  CHECK(std::fputs(u8"Données été", w) >= 0);
  CHECK(std::fclose(w) == 0);
  CHECK(fs::file_size(sub / P(u8"crème brûlée.txt")) == std::strlen(u8"Données été"));
  HbFileReader rd;
  CHECK(!rd.open(U8(sub / P(u8"absent é.mcap"))));
  std::printf("chemin accentué (%s) : OK, %lld messages\n", U8(sub.filename()).c_str(), r.total);
  return 0;
}

// ---- 4 : fichier > 4 Gio (positions 64 bits, aussi en 32 bits)
int TestBig(const fs::path& dir) {
  const auto t = std::chrono::steady_clock::now();
  const std::string f = U8(dir / "gros.hbr.mcap");
  constexpr uint32_t kPayload = 256 * 1024;
  constexpr uint64_t kTarget = (4ull << 30) + (64ull << 20);  // 4 Gio + 64 Mio
  constexpr uint32_t kCount = static_cast<uint32_t>(kTarget / kPayload);
  {
    HbFileWriter out;
    CHECK(out.open(f));
    mcap::McapWriter w;
    mcap::McapWriterOptions opt("hydrobridge");
    opt.compression = mcap::Compression::None;
    opt.chunkSize = 1 << 20;
    w.open(out, opt);
    mcap::Channel c("/test/gros", "octets", 0, {{"simulated", "true"}});
    w.addChannel(c);
    std::vector<std::byte> buf(kPayload);
    for (uint32_t i = 0; i < kCount; ++i) {
      std::memcpy(buf.data(), &i, sizeof i);  // numéro du message en tête
      std::memset(buf.data() + sizeof i, static_cast<int>(i & 0xFF), 16);
      mcap::Message m;
      m.channelId = c.id;
      m.sequence = i;
      m.logTime = m.publishTime = T0 + static_cast<uint64_t>(i) * 1000000ull;
      m.data = buf.data();
      m.dataSize = buf.size();
      CHECK(w.write(m).ok());
      if (i % 4 == 3) w.closeLastChunk();
    }
    w.close();
    out.end();
    CHECK(!out.failed());
    std::printf("  écrit : %.2f Gio en %.0f s\n", out.size() / double(1ull << 30), Since(t));
  }
  HbFileReader in;
  CHECK(in.open(f));
  CHECK(in.size() > (4ull << 30));
  CHECK(in.size() == fs::file_size(P(f)));
  // lecture directe au-delà de 4 Gio : magie de fin de fichier
  std::byte* p = nullptr;
  CHECK(in.read(&p, in.size() - 8, 8) == 8);
  CHECK(std::memcmp(p, "\x89MCAP0\r\n", 8) == 0);
  mcap::McapReader r;
  CHECK(r.open(in).ok());
  CHECK(r.readSummary(mcap::ReadSummaryMethod::NoFallbackScan).ok());
  CHECK(r.chunkIndexes().size() >= kCount / 4);
  CHECK(r.chunkIndexes().back().chunkStartOffset > (4ull << 30));
  uint32_t n = 0;
  bool inOrder = true;
  for (const auto& mv : r.readMessages()) {
    uint32_t id = 0;
    if (mv.message.dataSize != kPayload) { inOrder = false; break; }
    std::memcpy(&id, mv.message.data, sizeof id);
    if (id != n || mv.message.data[sizeof id + 15] != static_cast<std::byte>(id & 0xFF)) {
      inOrder = false;
      break;
    }
    ++n;
  }
  r.close();
  in.close();
  CHECK(inOrder);
  CHECK(n == kCount);
  std::printf("fichier > 4 Gio : OK, %u messages relus (%.0f s)\n", n, Since(t));
  fs::remove(P(f));
  return 0;
}

int Run(const std::vector<std::string>& args) {
  fs::path dir = fs::current_path() / "hb_test_io";
  bool big = false;
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--gros") big = true;
    else if (args[i] == "--dir" && i + 1 < args.size()) dir = P(args[++i]);
    else {
      std::printf("usage : test_io [--dir <dossier>] [--gros]\n");
      return 2;
    }
  }
  const char* light = std::getenv("HB_TEST_LIGHT");
  const int seconds = (light && *light && std::strcmp(light, "0") != 0) ? 60 : 600;

  {  // std::mutex avec la msvcp140.dll d'OpenCPN (_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
    std::mutex m;
    std::lock_guard<std::mutex> lock(m);
  }

  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  CHECK(!ec);
  std::printf("dossier temporaire : %s\n", U8(dir).c_str());

  int fail = TestSession(dir, seconds);
  if (!fail) fail = TestAccents(dir);
  if (!fail && big) fail = TestBig(dir);
  if (fail) {
    std::printf("ÉCHEC : fichiers gardés dans %s\n", U8(dir).c_str());
    return 1;
  }
  fs::remove_all(dir, ec);
  std::printf("tous les essais hb_io réussis%s\n", big ? " (fichier > 4 Gio compris)" : "");
  return 0;
}

}  // namespace

#if defined(_WIN32)
// Arguments en UTF-8 (wmain) et console en UTF-8 (accents lisibles)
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
