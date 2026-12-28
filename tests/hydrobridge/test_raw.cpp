// OpenBathy - HydroBridge : essais de l'enregistreur et du lecteur du brut MCAP (T03)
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

// Essais de RawRecorder / RawReader (consigne T03) :
//  1. session simulée : 3 connexions (nmea0183, n2k-ydraw, bytes), 3 fils qui écrivent en même temps, événements
//     depuis un 4e fil ; relecture octet pour octet, log_time croissant (ordre du fichier), sequence sans trou,
//     repères /hb/clock, événements, pièces jointes, empreinte SHA-256 ;
//  2. découpage forcé (petits seuils) : suite relue, previous_file comparé aux empreintes recalculées ;
//  3. arrêt brutal : relecture sans résumé, perte au plus le dernier bloc ; puis 37 octets coupés en plus ;
//  4. chemin accentué, session réelle (simulated = false), appels refusés ;
//  5. outil `mcap` (doctor, info) s'il est présent (--mcap, variable HB_MCAP_TOOL), sinon sauté et signalé.
// Données SIMULÉES. Usage : test_raw [--dir <dossier temporaire>] [--mcap <outil mcap>]
//   HB_TEST_LIGHT=1 : essais allégés (émulation qemu) : session de 20 s au lieu de 120 s.
// Les fichiers temporaires sont effacés à la fin si tout a réussi, gardés sinon.

#include "io/RawReader.h"
#include "io/RawRecorder.h"

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Sha256.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

namespace fs = std::filesystem;
using bathycore::util::Json;
using bathycore::util::Sha256;
using namespace hb::io;

namespace {

fs::path P(const std::string& u8) { return fs::u8path(u8); }
std::string U8(const fs::path& p) { return p.u8string(); }

const char* kRegistry1 =
    R"({"schema":"hydrosim-set/1","devices":[{"id":"dst810","lever_arm_m":[1.2,0.0,0.9]}]})";
const char* kRegistry2 =
    R"({"schema":"hydrosim-set/1","devices":[{"id":"dst810","lever_arm_m":[1.25,0.0,0.9]}]})";

std::string Nmea(const std::string& body) {
  int c = 0;
  for (const char ch : body) c ^= static_cast<unsigned char>(ch);
  char b[8];
  std::snprintf(b, sizeof b, "*%02X\r\n", c);
  return "$" + body + b;
}

// Message n° k de la connexion `conn` (contenu déterministe, vérifiable à la relecture)
std::string Payload(int conn, uint32_t k) {
  char b[160];
  if (conn == 0) {
    std::snprintf(b, sizeof b, "SDDPT,%.2f,0.90,", 12.4 + 0.01 * (k % 30));
    std::string s = Nmea(b);
    if (k % 97 == 3) s[s.size() - 3] = s[s.size() - 3] == '0' ? '1' : '0';  // somme fausse, gardée telle quelle
    return s;
  }
  if (conn == 1) {
    std::snprintf(b, sizeof b, "08:00:%02u.%03u R 09F80103 31 A6 F2 1C 4C D6 52 %02X\r\n", (k / 50) % 60,
                  (k % 50) * 20, k & 0xFF);
    return b;
  }
  // octets quelconques (zéros compris), de 0 à 1500 octets
  std::string s(static_cast<size_t>((k * 37u) % 1501u), '\0');
  for (size_t i = 0; i < s.size(); ++i) s[i] = static_cast<char>((k * 131u + i * 7u) & 0xFF);
  return s;
}

RawSessionOptions Options(const fs::path& dir, bool simulated = true) {
  RawSessionOptions o;
  o.dir = U8(dir);
  o.hbVersion = "0.0.0-essai";
  o.simulated = simulated;
  if (simulated) o.hydrosimSession = "test_raw";
  o.hostId = "0c6b3c2e-5a1f-4d0e-9a51-6f1d2b7c8e90";  // identifiant anonyme d'essai
  o.registryJson = kRegistry1;
  return o;
}

int AddThree(RawRecorder& rec, int ids[3]) {
  ids[0] = rec.addConnection({"udp10110", "nmea0183", "UDP:10110", "direct", true});
  ids[1] = rec.addConnection({"ydwg", "n2k-ydraw", "TCP:192.168.4.1:1457", "direct", true});
  ids[2] = rec.addConnection({"sondeur-com7", "bytes", "COM7 115200 8N1", "direct", true});
  CHECK(ids[0] == 0 && ids[1] == 1 && ids[2] == 2);
  return 0;
}

const char* kTopics[3] = {"/raw/udp10110", "/raw/ydwg", "/raw/sondeur-com7"};

struct Readback {
  std::map<std::string, std::vector<std::string>> data;      // par canal
  std::map<std::string, std::vector<uint32_t>> seq;          // par canal
  std::vector<Json> events, clocks;
  uint64_t count = 0;
  bool fileOrderSorted = true;
};

int ReadAll(RawSessionReader& s, Readback& rb) {
  uint64_t last = 0;
  const bool ok = s.forEach(
      [&](const RawMessage& m) {
        ++rb.count;
        if (m.logTime < last) rb.fileOrderSorted = false;
        last = m.logTime;
        if (m.publishTime != m.logTime) rb.fileOrderSorted = false;
        const std::string& t = m.channel->topic;
        rb.seq[t].push_back(m.sequence);
        if (t == "/hb/events" || t == "/hb/clock") {
          Json j;
          std::string err;
          if (!Json::Parse(m.text(), j, err)) return false;
          (t == "/hb/events" ? rb.events : rb.clocks).push_back(j);
        } else {
          rb.data[t].push_back(m.text());
        }
        return true;
      },
      RawOrder::File);
  if (!ok) std::printf("lecture : %s\n", s.error().c_str());
  CHECK(ok);
  return 0;
}

bool NoGap(const std::vector<uint32_t>& v) {
  for (size_t i = 0; i < v.size(); ++i)
    if (v[i] != i + 1) return false;
  return true;
}

std::string Mcap() {
  const char* e = std::getenv("HB_MCAP_TOOL");
  return e ? e : "";
}

// Lance l'outil mcap ; code de sortie
int RunTool(const std::string& tool, const std::string& verb, const std::string& file) {
#if defined(_WIN32)
  // cmd.exe : la commande entière entre guillemets ; chemins UTF-8 passés en UTF-16
  const std::string cmd = "\"\"" + tool + "\" " + verb + " \"" + file + "\"\"";
  const int n = MultiByteToWideChar(CP_UTF8, 0, cmd.c_str(), -1, nullptr, 0);
  std::wstring w(static_cast<size_t>(n > 0 ? n : 1), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, cmd.c_str(), -1, &w[0], n);
  std::fflush(stdout);
  return _wsystem(w.c_str());
#else
  const std::string c = "\"" + tool + "\" " + verb + " \"" + file + "\"";
  std::fflush(stdout);
  const int r = std::system(c.c_str());
  return r;
#endif
}

std::vector<std::string> g_toolFiles;  // fichiers complets à passer à `mcap doctor`

// ---- 1. session simulée, 3 fils
int TestSession(const fs::path& base, int seconds) {
  const fs::path dir = base / "session";
  fs::create_directories(dir);
  RawRecorder rec;
  CHECK(rec.open(Options(dir)));
  int ids[3];
  if (AddThree(rec, ids)) return 1;
  std::atomic<bool> run{true};
  std::atomic<int> errors{0};
  uint32_t written[3] = {0, 0, 0};
  const int periodMs[3] = {100, 20, 50};  // 10 Hz, 50 Hz, 20 Hz
  std::vector<std::thread> th;
  for (int c = 0; c < 3; ++c)
    th.emplace_back([&, c] {
      while (run) {
        const std::string s = Payload(c, written[c]);
        if (!rec.write(ids[c], s.data(), s.size())) ++errors;
        ++written[c];
        std::this_thread::sleep_for(std::chrono::milliseconds(periodMs[c]));
      }
    });
  // événements depuis ce fil
  const auto t0 = std::chrono::steady_clock::now();
  auto at = [&](double s) { std::this_thread::sleep_until(t0 + std::chrono::milliseconds(static_cast<int>(s * 1000))); };
  at(0.5);
  CHECK(rec.lineStart(1));
  CHECK(rec.note(u8"Note de l'opérateur : « roche » à tribord\n2e ligne"));
  at(seconds * 0.3);
  CHECK(rec.sourceLost(ids[1], u8"délai dépassé"));
  CHECK(rec.sourceBack(ids[1]));
  at(seconds * 0.5);
  CHECK(rec.configChanged(kRegistry2));
  at(seconds * 0.9);
  CHECK(rec.lineEnd(1));
  at(seconds);
  run = false;
  for (auto& t : th) t.join();
  CHECK(errors == 0);
  std::vector<RawFileInfo> files;
  const bool closed = rec.close(&files);
  if (!closed) std::printf("fermeture : %s\n", rec.error().c_str());
  CHECK(closed);
  CHECK(files.size() == 1);
  CHECK(files[0].index == 1 && files[0].sha256.size() == 64);
  CHECK(files[0].sha256 == Sha256::OfFile(files[0].path));
  CHECK(files[0].size == fs::file_size(P(files[0].path)));
  // nom : AAAAMMJJ_hhmmss_<session8>_001.hbr.mcap
  const std::string sid = rec.sessionId();
  CHECK(files[0].name.size() == 15 + 1 + 8 + 1 + 3 + 9);
  CHECK(files[0].name.substr(15, 10) == "_" + sid.substr(0, 8) + "_" && files[0].name.substr(25) == "001.hbr.mcap");
  g_toolFiles.push_back(files[0].path);

  RawSessionReader s;
  CHECK(s.open(RawSessionReader::FindFiles(U8(dir), sid)));
  CHECK(s.size() == 1);
  RawReader& r = s.file(0);
  CHECK(r.complete() && r.problems() == 0);
  CHECK(r.profile() == "hydrobridge" && r.library().rfind("HydroBridge/0.0.0-essai mcap-cpp/", 0) == 0);
  CHECK(r.sessionId() == sid && r.fileIndex() == 1 && r.simulated());
  CHECK(r.session().at("hydrosim_session") == "test_raw" && r.session().at("hb_version") == "0.0.0-essai");
  CHECK(r.session().at("host_id") == "0c6b3c2e-5a1f-4d0e-9a51-6f1d2b7c8e90");
  CHECK(r.channels().size() == 5);
  for (int c = 0; c < 3; ++c) {
    const RawChannelInfo* ch = r.channel(kTopics[c]);
    CHECK(ch && ch->metadata.at("simulated") == "true" && ch->metadata.at("via") == "direct");
  }
  CHECK(r.channel("/raw/udp10110")->encoding == "nmea0183" && r.channel("/raw/ydwg")->encoding == "n2k-ydraw");
  CHECK(r.channel("/raw/sondeur-com7")->metadata.at("transport") == "COM7 115200 8N1");
  CHECK(r.channel("/hb/events")->encoding == "json" && r.channel("/hb/clock")->encoding == "json");
  std::vector<std::string> reg;
  CHECK(r.attachments("registry.json", reg));
  CHECK(reg.size() == 2 && reg[0] == kRegistry1 && reg[1] == kRegistry2);

  Readback rb;
  if (ReadAll(s, rb)) return 1;
  CHECK(rb.fileOrderSorted);  // log_time croissant dans l'ordre du fichier
  for (int c = 0; c < 3; ++c) {
    const auto& v = rb.data[kTopics[c]];
    CHECK(v.size() == written[c]);
    for (uint32_t k = 0; k < written[c]; ++k) CHECK(v[k] == Payload(c, k));
    CHECK(NoGap(rb.seq[kTopics[c]]));
  }
  CHECK(NoGap(rb.seq["/hb/events"]) && NoGap(rb.seq["/hb/clock"]));
  // repères d'horloge : à l'ouverture puis toutes les 10 s
  CHECK(rb.clocks.size() >= static_cast<size_t>(seconds / 10) && rb.clocks.size() <= static_cast<size_t>(seconds / 10 + 2));
  for (const Json& j : rb.clocks) CHECK(j.has("mono_ns") && j["system_utc_ns"].num() > 1.7e18);
  std::vector<std::string> types;
  for (const Json& j : rb.events) types.push_back(j["type"].str());
  const std::vector<std::string> want = {"session_start", "line_start", "note",    "source_lost",
                                         "source_back",   "config_changed", "line_end", "session_end"};
  CHECK(types == want);
  CHECK(rb.events[0]["session"].str() == sid && rb.events[0]["simulated"].boolean());
  CHECK(rb.events[1]["line"].integer() == 1 && rb.events[6]["line"].integer() == 1);
  CHECK(rb.events[2]["text"].str() == u8"Note de l'opérateur : « roche » à tribord\n2e ligne");
  CHECK(rb.events[3]["connection"].str() == "ydwg" && rb.events[3]["reason"].str() == u8"délai dépassé");
  CHECK(rb.events[5]["attachment"].str() == "registry.json" && rb.events[7]["files"].integer() == 1);
  // ordre par temps et filtre par canal
  uint64_t n = 0, last = 0;
  bool sorted = true;
  CHECK(r.forEach([&](const RawMessage& m) {
    ++n;
    if (m.logTime < last) sorted = false;
    last = m.logTime;
    return m.channel->topic == "/raw/ydwg";
  }, RawOrder::LogTime, "/raw/ydwg"));
  CHECK(sorted && n == written[1]);
  std::printf("session simulée (%d s, 3 fils) : OK, %u + %u + %u messages, %zu repères, empreinte %s…\n", seconds,
              written[0], written[1], written[2], rb.clocks.size(), files[0].sha256.substr(0, 12).c_str());
  return 0;
}

// ---- 2. découpage forcé
int TestSplit(const fs::path& base, int seconds) {
  const fs::path dir = base / "decoupage";
  fs::create_directories(dir);
  RawRecorder rec;
  RawSessionOptions o = Options(dir);
  o.maxFileDurationNs = 3LL * 1000000000LL;
  o.maxFileBytes = 64u << 10;
  CHECK(rec.open(o));
  int ids[3];
  if (AddThree(rec, ids)) return 1;
  uint32_t written = 0;
  const auto t0 = std::chrono::steady_clock::now();
  while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(seconds)) {
    for (int k = 0; k < 10; ++k) {
      const std::string s = Payload(2, written);
      CHECK(rec.write(ids[2], s.data(), s.size()));
      ++written;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  std::vector<RawFileInfo> files;
  CHECK(rec.close(&files));
  CHECK(files.size() >= 3);
  for (size_t i = 0; i < files.size(); ++i) {
    CHECK(files[i].index == i + 1);
    CHECK(files[i].sha256 == Sha256::OfFile(files[i].path));
  }
  g_toolFiles.push_back(files[1].path);

  RawSessionReader s;
  const auto found = RawSessionReader::FindFiles(U8(dir), rec.sessionId());
  CHECK(found.size() == files.size());
  CHECK(s.open(found));
  std::map<uint32_t, Json> previous;  // previous_file relus, par n° du fichier décrit
  std::vector<uint32_t> nextIn;       // fichiers qui annoncent le suivant
  for (size_t i = 0; i < s.size(); ++i) {
    RawReader& r = s.file(i);
    CHECK(r.complete() && r.fileIndex() == i + 1 && r.sessionId() == rec.sessionId() && r.simulated());
    CHECK(r.channels().size() == 5);
    std::vector<std::string> reg;
    CHECK(r.attachments("registry.json", reg) && reg.size() == 1 && reg[0] == kRegistry1);
    CHECK(r.forEach([&](const RawMessage& m) {
      Json j;
      std::string err;
      if (!Json::Parse(m.text(), j, err)) return false;
      if (j["type"].str() == "previous_file") previous[static_cast<uint32_t>(j["file_index"].integer())] = j;
      if (j["type"].str() == "next_file") {
        if (j["file_index"].integer() != static_cast<long long>(i + 2)) return false;
        nextIn.push_back(static_cast<uint32_t>(i + 1));
      }
      return true;
    }, RawOrder::File, "/hb/events"));
  }
  CHECK(nextIn.size() == files.size() - 1);
  CHECK(previous.size() == files.size() - 1);  // le dernier n'est rendu qu'à l'appelant
  for (size_t i = 0; i + 1 < files.size(); ++i) {
    const Json& j = previous[files[i].index];
    CHECK(j["name"].str() == files[i].name && static_cast<uint64_t>(j["size"].num()) == files[i].size);
    CHECK(j["sha256"].str() == Sha256::OfFile(files[i].path));  // recalculée à la relecture
  }
  Readback rb;
  if (ReadAll(s, rb)) return 1;
  CHECK(rb.fileOrderSorted);
  const auto& v = rb.data["/raw/sondeur-com7"];
  CHECK(v.size() == written);
  for (uint32_t k = 0; k < written; ++k) CHECK(v[k] == Payload(2, k));
  CHECK(NoGap(rb.seq["/raw/sondeur-com7"]) && NoGap(rb.seq["/hb/events"]) && NoGap(rb.seq["/hb/clock"]));
  CHECK(rb.clocks.size() >= files.size());  // un repère à l'ouverture de chaque fichier
  // suite incomplète : refusée
  std::vector<std::string> gap = found;
  gap.erase(gap.begin() + 1);
  RawSessionReader bad;
  CHECK(!bad.open(gap) && !bad.error().empty());
  std::printf("découpage : OK, %zu fichiers, %u messages, empreintes previous_file vérifiées\n", files.size(),
              written);
  return 0;
}

// ---- 3. arrêt brutal
int TestCrash(const fs::path& base) {
  const fs::path dir = base / "arret";
  fs::create_directories(dir);
  RawRecorder rec;
  CHECK(rec.open(Options(dir)));
  int ids[3];
  if (AddThree(rec, ids)) return 1;
  uint32_t written = 0;
  const auto t0 = std::chrono::steady_clock::now();
  while (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(3500)) {
    const std::string s = Payload(0, written);
    CHECK(rec.write(ids[0], s.data(), s.size()));
    ++written;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  const std::string sid = rec.sessionId();
  rec.crashForTests();
  const auto found = RawSessionReader::FindFiles(U8(dir), sid);
  CHECK(found.size() == 1);

  for (int pass = 0; pass < 2; ++pass) {
    if (pass == 1) {  // 37 octets coupés en plus (comme T01)
      const uint64_t size = fs::file_size(P(found[0]));
      fs::resize_file(P(found[0]), size - 37);
    }
    RawSessionReader s;
    CHECK(s.open(found));
    RawReader& r = s.file(0);
    CHECK(!r.complete() && r.simulated());
    // canaux relus par balayage, même ceux qui n'ont aucun message (écrits dans la partie données)
    CHECK(r.channels().size() == 5 && r.channel("/raw/ydwg") && r.channel("/raw/sondeur-com7"));
    std::vector<std::string> reg;
    CHECK(r.attachments("registry.json", reg) && reg.size() == 1);
    Readback rb;
    if (ReadAll(s, rb)) return 1;
    const auto& v = rb.data["/raw/udp10110"];
    for (uint32_t k = 0; k < v.size(); ++k) CHECK(v[k] == Payload(0, k));
    CHECK(NoGap(rb.seq["/raw/udp10110"]));
    // perte : au plus le dernier bloc (≈ 1 s à 100 Hz ; marge pour la cadence réelle du fil de service)
    const uint32_t lost = written - static_cast<uint32_t>(v.size());
    std::printf("arrêt brutal%s : %u messages écrits, %zu relus, %u perdus\n", pass ? " + 37 octets" : "", written,
                v.size(), lost);
    CHECK(v.size() > 0 && lost <= (pass ? 260u : 130u));
    // ordre par défaut (heure), celui d'info, du rejeu et des exports : mêmes messages, dans l'ordre du temps
    uint32_t n = 0, udp = 0;
    uint64_t last = 0;
    bool sorted = true;
    CHECK(s.forEach([&](const RawMessage& m) {
      ++n;
      if (m.channel->topic == "/raw/udp10110") ++udp;
      sorted = sorted && m.logTime >= last;
      last = m.logTime;
      return true;
    }));
    CHECK(n == rb.count && udp == v.size() && sorted);
  }
  return 0;
}

// ---- 4. chemin accentué, session réelle, appels refusés
int TestAccentsAndRules(const fs::path& base) {
  const fs::path dir = base / P(u8"Données été");
  fs::create_directories(dir);
  RawRecorder rec;
  RawSessionOptions o = Options(dir, false);
  o.sessionId = "3F2A0000-0000-4000-8000-0000000000AB";
  o.hostId.clear();
  CHECK(rec.open(o));
  CHECK(rec.sessionId() == "3f2a0000-0000-4000-8000-0000000000ab");
  CHECK(rec.addConnection({"sim", "nmea0183", "UDP:10110", "direct", true}) == -1);  // simulé dans du réel
  CHECK(rec.addConnection({"x", "nmea2000", "UDP:1", "direct", false}) == -1);       // encodage inconnu
  CHECK(rec.addConnection({"a b", "bytes", "COM1", "direct", false}) == -1);         // nom invalide
  CHECK(rec.addConnection({"y", "bytes", "COM1", "signalk", false}) == -1);          // via inconnu
  const int c = rec.addConnection({"ocpn", "n2k-ocpn", "API OpenCPN", "opencpn", false});
  CHECK(c == 0 && rec.addConnection({"ocpn", "bytes", "COM1", "direct", false}) == -1);  // en double
  CHECK(!rec.write(5, "x", 1));
  const std::string m = "129025 3 2 0d0a";
  for (int k = 0; k < 20; ++k) CHECK(rec.write(c, m.data(), m.size()));
  std::vector<RawFileInfo> files;
  CHECK(rec.close(&files) && files.size() == 1);
  CHECK(!rec.write(c, m.data(), m.size()) && !rec.note("après"));
  CHECK(files[0].sha256 == Sha256::OfFile(files[0].path));

  RawReader r;
  CHECK(r.open(files[0].path));
  CHECK(r.complete() && !r.simulated() && r.session().at("simulated") == "false");
  CHECK(!r.session().count("host_id") && !r.session().count("hydrosim_session"));
  CHECK(r.channel("/raw/ocpn")->metadata.at("simulated") == "false");
  CHECK(r.channel("/raw/ocpn")->metadata.at("via") == "opencpn");
  uint64_t n = 0;
  CHECK(r.forEach([&](const RawMessage& msg) { n += msg.text() == m; return true; }, RawOrder::LogTime,
                  "/raw/ocpn"));
  CHECK(n == 20);
  r.close();

  // bloc abîmé : refusé par défaut (somme de contrôle), lisible sans contrôle
  {
    const std::string f = files[0].path;
    std::FILE* h = bathycore::util::OpenUtf8(f, "r+b");
    CHECK(h);
    CHECK(bathycore::util::Seek64(h, 0, SEEK_SET) == 0);
    // premier octet « 129025 » dans le fichier : dans un bloc
    std::vector<char> all(static_cast<size_t>(fs::file_size(P(f))));
    CHECK(std::fread(all.data(), 1, all.size(), h) == all.size());
    const std::string hay(all.begin(), all.end());
    const size_t pos = hay.find("129025 3 2");
    CHECK(pos != std::string::npos);
    CHECK(bathycore::util::Seek64(h, static_cast<int64_t>(pos), SEEK_SET) == 0);
    CHECK(std::fputc('7', h) != EOF);
    CHECK(std::fclose(h) == 0);
    RawReader bad;
    CHECK(!bad.open(f) && bad.error().find("somme de contrôle") != std::string::npos);
    RawReader lax;
    CHECK(lax.open(f, false));
  }
  // dossier absent, identifiant invalide, version manquante
  RawRecorder r2;
  RawSessionOptions o2 = Options(base / "absent");
  CHECK(!r2.open(o2) && !r2.error().empty());
  o2 = Options(dir);
  o2.sessionId = "pas-un-uuid";
  CHECK(!r2.open(o2));
  o2 = Options(dir);
  o2.hbVersion.clear();
  CHECK(!r2.open(o2));
  std::printf("chemin accentué, session réelle, refus : OK\n");
  return 0;
}

// ---- 5. outil mcap
int TestTool(const std::string& tool) {
  if (tool.empty()) {
    std::printf("outil mcap absent (--mcap ou HB_MCAP_TOOL) : essai « mcap doctor » SAUTÉ\n");
    return 0;
  }
  for (const auto& f : g_toolFiles) {
    std::printf("== mcap doctor %s\n", f.c_str());
    CHECK(RunTool(tool, "doctor", f) == 0);
    std::printf("== mcap info %s\n", f.c_str());
    CHECK(RunTool(tool, "info", f) == 0);
  }
  std::printf("outil mcap : doctor et info sans erreur sur %zu fichiers\n", g_toolFiles.size());
  return 0;
}

int Run(const std::vector<std::string>& args) {
  fs::path dir = fs::current_path() / "hb_test_raw";
  std::string tool = Mcap();
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--dir" && i + 1 < args.size()) dir = P(args[++i]);
    else if (args[i] == "--mcap" && i + 1 < args.size()) tool = args[++i];
    else {
      std::printf("usage : test_raw [--dir <dossier>] [--mcap <outil mcap>]\n");
      return 2;
    }
  }
  if (!tool.empty() && !fs::exists(P(tool))) {
    std::printf("outil mcap introuvable : %s\n", tool.c_str());
    return 1;
  }
  const char* light = std::getenv("HB_TEST_LIGHT");
  const bool isLight = light && *light && std::strcmp(light, "0") != 0;
  const int seconds = isLight ? 20 : 120;

  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  CHECK(!ec);
  std::printf("dossier temporaire : %s\n", U8(dir).c_str());

  int fail = TestSession(dir, seconds);
  if (!fail) fail = TestSplit(dir, isLight ? 8 : 12);
  if (!fail) fail = TestCrash(dir);
  if (!fail) fail = TestAccentsAndRules(dir);
  if (!fail) fail = TestTool(tool);
  if (fail) {
    std::printf("ÉCHEC : fichiers gardés dans %s\n", U8(dir).c_str());
    return 1;
  }
  fs::remove_all(dir, ec);
  std::printf("tous les essais du brut réussis\n");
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
