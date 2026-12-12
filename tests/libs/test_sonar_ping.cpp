// OpenBathy - essais : protocole Ping de Blue Robotics (libs/sonar PingProtocol, T19c)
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

// Essais (données SIMULÉES : trames synthétiques écrites ici, flux HydroSim du set essai_ping_cibles réduit) :
//   - trames écrites puis relues ; découpage indépendant du découpage en lectures (tout d'un coup, octet par octet,
//     morceaux au hasard) ; chaque octet rendu une fois, dans l'ordre ;
//   - flux abîmé : parasites, sommes fausses, trames coupées, longueur aberrante, trame valide cachée dans une trame
//     à longueur abîmée, messages inconnus, messages connus de taille fausse ; vérification coupée ;
//   - flux abîmé au hasard (octets changés, ajoutés, retirés) : toutes les trames intactes retrouvées (taux de
//     resynchronisation) ;
//   - messages → pings : Ping 1D (distance puis profil, distance seule, distance_simple, désaccord), Omniscan (deux
//     bords, bord manquant, échelles différentes, points 8 bits, bord tiré du cap du transducteur) ; pings latéraux
//     pris par LiveSideScan, pings de sondeur par PingBottom, sans changement ;
//   - copies HydroSim (ping1d.bin, omniscan450.bin) relues et comparées champ par champ au TSV de l'encodeur de
//     HydroSim et à sa vérité (tools/make_t19c_data.py) ;
//   - débit de décodage (trames par seconde) et charge à 10 et 5 pings/s.
// Usage : test_sonar_ping [--data <dossier des copies HydroSim>]
//         test_sonar_ping --compare <flux .bin> <hydrosim_ping_t19c.tsv>   (outil make_t19c_data.py --exe)

#include "bathycore/sonar/BottomAttributes.h"
#include "bathycore/sonar/LiveSideScan.h"
#include "bathycore/sonar/PingProtocol.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

using namespace bathycore::sonar;
using Bytes = std::vector<uint8_t>;

namespace {

// ---- écriture des charges (essai seulement) -----------------------------------------------------------------------
void P8(Bytes& b, unsigned v) { b.push_back(static_cast<uint8_t>(v)); }
void P16(Bytes& b, unsigned v) {
  P8(b, v & 0xFF);
  P8(b, (v >> 8) & 0xFF);
}
void P32(Bytes& b, uint32_t v) {
  P16(b, v & 0xFFFF);
  P16(b, v >> 16);
}
void PF(Bytes& b, float f) {
  uint32_t u = 0;
  std::memcpy(&u, &f, 4);
  P32(b, u);
}
Bytes Frame(uint16_t id, const Bytes& pl, uint8_t src = 1, uint8_t dst = 0) {
  return PingEncodeFrame(id, pl.data(), pl.size(), src, dst);
}
Bytes Distance(uint32_t mm, unsigned conf, uint32_t ping, uint32_t len = 20000) {
  Bytes b;
  P32(b, mm);
  P16(b, conf);
  P16(b, 120);
  P32(b, ping);
  P32(b, 0);
  P32(b, len);
  P32(b, 2);
  return b;
}
Bytes Profile(uint32_t mm, unsigned conf, uint32_t ping, int points, uint32_t len = 20000) {
  Bytes b = Distance(mm, conf, ping, len);
  P16(b, static_cast<unsigned>(points));
  for (int i = 0; i < points; ++i) {
    // écho de fond à la distance : saut net
    const double d = (i + 0.5) * len / 1000.0 / points;
    P8(b, d < mm / 1000.0 ? 10 : (d < mm / 1000.0 + 0.5 ? 220 : 60));
  }
  return b;
}
Bytes Mono(uint32_t ping, int ch, int n, uint32_t lenMm = 40000, uint32_t startMm = 0, float th = 0,
           int bits = 16, uint16_t base = 0) {
  Bytes b;
  P32(b, ping);
  P32(b, startMm);
  P32(b, lenMm);
  P32(b, ping * 200);
  P32(b, 450000);
  P16(b, 0);
  P16(b, static_cast<unsigned>(n));
  P16(b, 15000);
  P8(b, static_cast<unsigned>(ch));
  P8(b, 0);
  PF(b, 5e-5f);
  PF(b, 1.0f);
  PF(b, 96.0f);
  PF(b, 0.0f);
  PF(b, th != 0 ? th : (ch == 0 ? -90.0f : 90.0f));
  PF(b, 90.0f);
  for (int i = 0; i < n; ++i) {
    const unsigned v = static_cast<unsigned>((base + i * 97u + ch * 5000u) & (bits == 16 ? 0xFFFF : 0xFF));
    if (bits == 16) P16(b, v);
    else P8(b, v);
  }
  return b;
}
Bytes Params() {
  Bytes b;
  P32(b, 0);
  P32(b, 40000);
  P32(b, 200);
  PF(b, 0);
  PF(b, 0);
  PF(b, 0.002f);
  PF(b, 0.0015f);
  P16(b, 0);
  P16(b, 1000);
  P8(b, 1);
  P8(b, 0);
  P8(b, 0);
  P8(b, 0);
  return b;
}
Bytes Text(const std::string& s) { return Bytes(s.begin(), s.end()); }
void Append(Bytes& a, const Bytes& b) { a.insert(a.end(), b.begin(), b.end()); }

// ---- relecture d'un flux --------------------------------------------------------------------------------------------
struct Cut {
  std::vector<Bytes> frames;   // trames rendues
  Bytes all;                   // concaténation de tous les morceaux
  size_t pieces = 0;
  PingFramerStats st;
};
Cut Split(const Bytes& in, const std::vector<size_t>& chunks, const PingFramerOptions& o = PingFramerOptions()) {
  Cut c;
  PingFramer f(o);
  const auto sink = [&](const PingFramer::Piece& p) {
    ++c.pieces;
    c.all.insert(c.all.end(), p.data, p.data + p.size);
    if (p.frame) c.frames.emplace_back(p.data, p.data + p.size);
  };
  size_t pos = 0, k = 0;
  while (pos < in.size()) {
    const size_t n = chunks.empty() ? in.size() : std::min(chunks[k++ % chunks.size()], in.size() - pos);
    f.Push(in.data() + pos, n, sink);
    pos += n;
  }
  f.Flush(sink);
  c.st = f.Stats();
  return c;
}
bool SameStats(const PingFramerStats& a, const PingFramerStats& b) {
  return a.bytes == b.bytes && a.frames == b.frames && a.badChecksum == b.badChecksum && a.badLength == b.badLength &&
         a.lostBytes == b.lostBytes && a.resyncs == b.resyncs && a.cutFrames == b.cutFrames;
}

// ---- TSV de HydroSim ------------------------------------------------------------------------------------------------
struct Row {
  std::string dev;
  size_t k = 0, off = 0, size = 0;
  unsigned id = 0, src = 0, dst = 0;
  bool ok = false;
  std::map<std::string, std::string> f;
};
bool ReadFile(const std::string& path, Bytes& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}
std::vector<Row> ReadTsv(const std::string& path, const std::string& dev) {
  std::vector<Row> rows;
  std::ifstream in(path, std::ios::binary);
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> c;
    std::stringstream ss(line);
    std::string x;
    while (std::getline(ss, x, '\t')) c.push_back(x);
    if (c.size() < 8 || c[0] != dev) continue;
    Row r;
    r.dev = c[0];
    r.k = std::stoul(c[1]);
    r.off = std::stoul(c[2]);
    r.size = std::stoul(c[3]);
    r.id = static_cast<unsigned>(std::stoul(c[4]));
    r.src = static_cast<unsigned>(std::stoul(c[5]));
    r.dst = static_cast<unsigned>(std::stoul(c[6]));
    r.ok = c[7] == "1";
    if (c.size() > 8) {
      std::stringstream fs(c[8]);
      while (std::getline(fs, x, ';')) {
        const size_t eq = x.find('=');
        if (eq != std::string::npos) r.f[x.substr(0, eq)] = x.substr(eq + 1);
      }
    }
    rows.push_back(r);
  }
  return rows;
}
uint32_t Fnv(const uint8_t* d, size_t n) {
  uint32_t h = 0x811C9DC5u;
  for (size_t i = 0; i < n; ++i) h = (h ^ d[i]) * 0x01000193u;
  return h;
}
bool EqU(const Row& r, const char* k, uint64_t v) {
  auto it = r.f.find(k);
  return it != r.f.end() && std::strtoull(it->second.c_str(), nullptr, 10) == v;
}
bool EqI(const Row& r, const char* k, int64_t v) {
  auto it = r.f.find(k);
  return it != r.f.end() && std::strtoll(it->second.c_str(), nullptr, 10) == v;
}
bool EqF(const Row& r, const char* k, float v) {  // %.9g : aller-retour exact d'un flottant 32 bits
  auto it = r.f.find(k);
  if (it == r.f.end()) return false;
  const float w = std::strtof(it->second.c_str(), nullptr);
  return std::memcmp(&w, &v, sizeof v) == 0 || (std::isnan(w) && std::isnan(v));
}
double Num(const Row& r, const char* k) {
  auto it = r.f.find(k);
  return it == r.f.end() ? std::nan("") : std::strtod(it->second.c_str(), nullptr);
}

#define CMP(c) do { if (!(c)) { std::printf("ÉCART trame %zu (id %u) : %s\n", r.k, r.id, #c); return 1; } } while (0)

// Flux relu et comparé trame par trame au TSV (champs de l'encodeur et vérité de HydroSim)
int Compare(const std::string& bin, const std::string& tsv, PingStreamStats* stats = nullptr,
            std::vector<PingEcho>* echoes = nullptr, std::vector<PingSideScan>* sides = nullptr) {
  Bytes data;
  if (!ReadFile(bin, data)) {
    std::printf("flux illisible : %s\n", bin.c_str());
    return 1;
  }
  const std::string dev = bin.find("omniscan") != std::string::npos ? "omniscan450" : "ping1d";
  const std::vector<Row> rows = ReadTsv(tsv, dev);
  if (rows.empty()) {
    std::printf("aucune ligne %s dans %s\n", dev.c_str(), tsv.c_str());
    return 1;
  }
  std::vector<PingFrameView> frames;
  std::vector<size_t> offs;
  size_t pos = 0;
  PingStream ps;
  int bad = 0;
  PingDecoder::Sinks sinks;
  sinks.echo = [&](const PingEcho& e) { if (echoes) echoes->push_back(e); };
  sinks.side = [&](const PingSideScan& s) { if (sides) sides->push_back(s); };
  ps.Push(data.data(), data.size(), sinks, [&](const PingFramer::Piece& p) {
    if (!p.frame) {
      ++bad;
      return;
    }
    PingFrameView f;
    PingParseFrame(data.data() + pos, p.size, f);  // pointeurs dans `data` (le morceau pointe dans le tampon)
    frames.push_back(f);
    offs.push_back(pos);
    pos += p.size;
  });
  ps.Flush(sinks);
  if (stats) *stats = ps.Stats();
  if (bad || frames.size() != rows.size()) {
    std::printf("%s : %zu trames lues, %zu attendues, %d morceaux perdus\n", bin.c_str(), frames.size(), rows.size(),
                bad);
    return 1;
  }
  for (size_t i = 0; i < rows.size(); ++i) {
    const Row& r = rows[i];
    const PingFrameView& f = frames[i];
    CMP(r.off == offs[i] && r.size == f.size && r.id == f.id && r.src == f.src && r.dst == f.dst &&
        r.ok == f.checksumOk);
    const uint8_t* p = f.payload;
    const size_t n = f.payloadSize;
    switch (f.id) {
      case kPingAsciiText:
        CMP(r.f.at("text") == std::string(reinterpret_cast<const char*>(p), n));
        break;
      case kPingProtocolVersion: {
        PingProtocolVersionMsg m;
        CMP(ReadPingProtocolVersion(p, n, m));
        CMP(r.f.at("version") == std::to_string(m.major) + "." + std::to_string(m.minor) + "." + std::to_string(m.patch));
        break;
      }
      case kPingDeviceInformation: {
        PingDeviceInfoMsg m;
        CMP(ReadPingDeviceInfo(p, n, m));
        char b[64];
        std::snprintf(b, sizeof b, "%u,%u,%u,%u,%u", m.deviceType, m.revision, m.major, m.minor, m.patch);
        CMP(r.f.at("device") == b);
        break;
      }
      case kPingDistance:
      case kPingProfile: {
        PingProfileMsg m;
        if (f.id == kPingProfile) CMP(ReadPingProfile(p, n, m));
        else CMP(ReadPingDistance(p, n, m));
        CMP(EqU(r, "distance", m.distanceMm) && EqU(r, "confidence", m.confidence));
        CMP(EqU(r, "transmit_duration", m.transmitDurationUs) && EqU(r, "ping_number", m.pingNumber));
        CMP(EqU(r, "scan_start", m.scanStartMm) && EqU(r, "scan_length", m.scanLengthMm));
        CMP(EqU(r, "gain_setting", m.gainSetting));
        if (f.id == kPingProfile)
          CMP(EqU(r, "points", m.data.size()) && EqU(r, "fnv", Fnv(m.data.data(), m.data.size())));
        // vérité : distance = mesure du ping (truth_depth.csv, au mm près)
        const double meas = Num(r, "measured_m");
        CMP((std::isnan(meas) && m.distanceMm == 0) || std::fabs(m.distanceMm / 1000.0 - meas) <= 0.0005);
        break;
      }
      case kOsPingParams: {
        OsPingParamsMsg m;
        CMP(ReadOsPingParams(p, n, m));
        CMP(EqU(r, "start_mm", m.startMm) && EqU(r, "length_mm", m.lengthMm) && EqU(r, "msec_per_ping", m.msecPerPing));
        CMP(EqF(r, "reserved_1", m.reserved1) && EqF(r, "reserved_2", m.reserved2));
        CMP(EqF(r, "pulse_len_percent", m.pulseLenPercent) &&
            EqF(r, "filter_duration_percent", m.filterDurationPercent));
        CMP(EqI(r, "gain_index", m.gainIndex) && EqU(r, "num_results", m.numResults) && EqU(r, "enable", m.enable));
        break;
      }
      case kOsMonoProfile: {
        OsMonoProfileMsg m;
        CMP(ReadOsMonoProfile(p, n, 16, m));
        CMP(EqU(r, "ping_number", m.pingNumber) && EqU(r, "start_mm", m.startMm) && EqU(r, "length_mm", m.lengthMm));
        CMP(EqU(r, "timestamp_ms", m.timestampMs) && EqU(r, "ping_hz", m.pingHz) && EqU(r, "gain_index", m.gainIndex));
        CMP(EqU(r, "num_results", m.numResults) && EqU(r, "sos_dmps", m.sosDmps) &&
            EqU(r, "channel_number", m.channel));
        CMP(EqF(r, "pulse_duration_sec", m.pulseDurationS) && EqF(r, "analog_gain", m.analogGain));
        CMP(EqF(r, "max_pwr_db", m.maxPwrDb) && EqF(r, "min_pwr_db", m.minPwrDb));
        CMP(EqF(r, "transducer_heading_deg", m.transducerHeadingDeg) &&
            EqF(r, "vehicle_heading_deg", m.vehicleHeadingDeg));
        Bytes le;
        for (uint16_t v : m.pwr) P16(le, v);
        CMP(EqU(r, "points", m.pwr.size()) && EqU(r, "fnv", Fnv(le.data(), le.size())));
        // vérité : heure du ping de HydroSim (ms)
        CMP(std::fabs(m.timestampMs / 1000.0 - Num(r, "t_sim")) <= 0.0005);
        break;
      }
      default:
        CMP(false);  // HydroSim n'émet pas d'autre message
    }
  }
  return 0;
}

int64_t NowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ---- essais ---------------------------------------------------------------------------------------------------------

int FramesAndChunks() {
  // trame écrite puis relue
  const Bytes d = Distance(12345, 90, 7);
  const Bytes f = Frame(kPingDistance, d, 1, 0);
  CHECK(f.size() == kPingHeaderSize + d.size() + kPingChecksumSize && f[0] == 'B' && f[1] == 'R');
  PingFrameView v;
  CHECK(PingParseFrame(f.data(), f.size(), v) && v.checksumOk && v.id == kPingDistance && v.src == 1 && v.dst == 0);
  CHECK(v.payloadSize == 24 && std::memcmp(v.payload, d.data(), 24) == 0);
  CHECK(!PingParseFrame(f.data(), f.size() - 1, v));
  Bytes g = f;
  g[10] ^= 1;
  CHECK(PingParseFrame(g.data(), g.size(), v) && !v.checksumOk);
  CHECK(PingChecksum(f.data(), f.size() - 2) == (f[f.size() - 2] | (f[f.size() - 1] << 8)));

  // flux propre : même résultat quel que soit le découpage en lectures
  Bytes s;
  std::vector<Bytes> want;
  for (uint32_t k = 0; k < 50; ++k) {
    want.push_back(Frame(kPingDistance, Distance(10000 + k, 100, k)));
    want.push_back(Frame(kPingProfile, Profile(10000 + k, 100, k, 200)));
    want.push_back(Frame(kOsMonoProfile, Mono(k, k % 2, 300)));
  }
  for (const auto& x : want) Append(s, x);
  const Cut whole = Split(s, {});
  CHECK(whole.frames == want && whole.all == s && whole.st.lostBytes == 0 && whole.st.resyncs == 0);
  CHECK(whole.st.frames == want.size() && whole.st.badChecksum == 0 && whole.st.bytes == s.size());
  const Cut ones = Split(s, {1});
  CHECK(ones.frames == want && ones.all == s && SameStats(ones.st, whole.st));
  std::mt19937 rng(19);
  std::vector<size_t> rnd;
  for (int i = 0; i < 997; ++i) rnd.push_back(1 + rng() % 700);
  const Cut some = Split(s, rnd);
  CHECK(some.frames == want && some.all == s && SameStats(some.st, whole.st));
  std::printf("trames : écrites et relues ; découpage indépendant des lectures (%zu trames, %zu octets)\n",
              want.size(), s.size());
  return 0;
}

int DamagedStream() {
  std::vector<Bytes> intact;
  Bytes s;
  const auto add = [&](const Bytes& f, bool keep) {
    Append(s, f);
    if (keep) intact.push_back(f);
  };
  // 1. parasites en tête (dont de faux « B »)
  const Bytes junk = {0x00, 'B', 0x42, 'x', 'B', 0x07};
  Append(s, junk);
  add(Frame(kPingAsciiText, Text("essai")), true);
  // 2. somme fausse (octet de la charge changé)
  Bytes bad = Frame(kPingDistance, Distance(5000, 100, 1));
  bad[12] ^= 0x40;
  add(bad, false);
  add(Frame(kPingDistance, Distance(5001, 100, 2)), true);
  // 3. trame coupée au milieu, suivie d'une trame entière
  const Bytes cut = Frame(kPingProfile, Profile(5002, 100, 3, 200));
  Append(s, Bytes(cut.begin(), cut.begin() + 60));
  add(Frame(kPingProfile, Profile(5003, 100, 4, 200)), true);
  // 4. longueur abîmée (grande) : les trames qui suivent, cachées dans l'étendue annoncée, sont retrouvées
  Bytes lng = Frame(kPingDistance, Distance(5004, 100, 5));
  lng[3] = 0x08;  // 2 048 + 24 octets annoncés
  add(lng, false);
  for (uint32_t k = 0; k < 20; ++k) add(Frame(kOsMonoProfile, Mono(10 + k / 2, k % 2, 100)), true);
  // 5. message inconnu (gardé), message connu de taille fausse (illisible), parasites entre deux trames
  add(Frame(4242, Text("inconnu")), true);
  add(Frame(kPingDistance, Bytes(10, 1)), true);
  Append(s, Bytes{0xFF, 0xFE, 'R', 'B'});
  add(Frame(kOsPingParams, Params()), true);
  // 6. trame coupée en fin de flux
  Append(s, Bytes(cut.begin(), cut.begin() + 30));

  const Cut c = Split(s, {});
  CHECK(c.all == s);
  CHECK(c.frames == intact);
  // la trame abîmée, la trame coupée au milieu et celle à longueur abîmée (les fausses trames à l'intérieur : non)
  CHECK(c.st.badChecksum == 3);
  CHECK(c.st.cutFrames == 1 && c.st.frames == intact.size());
  size_t good = 0;
  for (const auto& f : intact) good += f.size();
  CHECK(c.st.lostBytes == s.size() - good);
  CHECK(c.st.resyncs == 6);  // tête, somme fausse, coupée, longueur, parasites, coupée en fin
  // même résultat octet par octet
  const Cut ones = Split(s, {1});
  CHECK(ones.frames == intact && ones.all == s && SameStats(ones.st, c.st));
  // longueur aberrante rejetée tout de suite avec une limite basse (sans attendre 2 Kio)
  PingFramerOptions lim;
  lim.maxPayload = 1024;
  const Cut l = Split(s, {7}, lim);
  CHECK(l.frames == intact && l.st.badLength >= 1 && l.st.badChecksum == 2 && l.all == s);
  // vérification coupée : les trames à somme fausse sont rendues (marquées) ; une trame coupée avale alors la suivante
  PingFramerOptions nv;
  nv.verifyChecksum = false;
  PingFramer fr(nv);
  int flagged = 0, frames = 0;
  const PingFramer::Sink count = [&](const PingFramer::Piece& p) {
    if (!p.frame) return;
    ++frames;
    if (!p.frame->checksumOk) ++flagged;
  };
  fr.Push(s.data(), s.size(), count);
  fr.Flush(count);
  CHECK(flagged >= 2 && frames > 0);

  // messages : inconnu compté, connu de taille fausse illisible, texte gardé
  PingStream ps;
  ps.Push(s.data(), s.size(), PingDecoder::Sinks());
  ps.Flush(PingDecoder::Sinks());
  const PingStreamStats st = ps.Stats();
  CHECK(st.decoder.unknown == 1 && st.decoder.byId.at(4242) == 1 && st.decoder.unreadable == 1);
  CHECK(st.decoder.text == "essai" && !st.decoder.simulated && st.decoder.hasParams);
  CHECK(st.decoder.sidePings == 10 && st.decoder.sideIncomplete == 0);
  std::printf("flux abîmé : %llu trames retrouvées sur %zu intactes, %llu sommes fausses, %llu coupées, %llu octets "
              "perdus, %llu resynchronisations\n",
              static_cast<unsigned long long>(c.st.frames), intact.size(),
              static_cast<unsigned long long>(c.st.badChecksum), static_cast<unsigned long long>(c.st.cutFrames),
              static_cast<unsigned long long>(c.st.lostBytes), static_cast<unsigned long long>(c.st.resyncs));
  return 0;
}

// Flux abîmé au hasard : une trame sur `every` reçoit un octet changé, ajouté ou retiré
int RandomDamage(int every, double& recovered, PingFramerStats& out) {
  std::mt19937 rng(static_cast<unsigned>(2026 + every));
  Bytes s;
  std::vector<Bytes> intact;
  size_t damaged = 0;
  for (uint32_t k = 0; k < 3000; ++k) {
    Bytes f = k % 3 == 2 ? Frame(kOsMonoProfile, Mono(k, k % 2, 200)) :
              (k % 3 ? Frame(kPingProfile, Profile(8000 + k, 100, k, 200)) : Frame(kPingDistance, Distance(8000 + k, 100, k)));
    if (static_cast<int>(rng() % static_cast<unsigned>(every)) == 0) {
      ++damaged;
      const size_t at = 1 + rng() % (f.size() - 1);  // un octet ajouté avant « B » laisserait la trame intacte
      switch (rng() % 3) {
        case 0: f[at] ^= static_cast<uint8_t>(1 + rng() % 255); break;
        case 1: f.insert(f.begin() + static_cast<std::ptrdiff_t>(at), static_cast<uint8_t>(rng())); break;
        default: f.erase(f.begin() + static_cast<std::ptrdiff_t>(at)); break;
      }
      Append(s, f);
      continue;
    }
    Append(s, f);
    intact.push_back(f);
  }
  const Cut c = Split(s, {1500});
  CHECK(c.all == s);
  // toutes les trames intactes retrouvées, dans l'ordre (aucune fausse trame acceptée)
  size_t j = 0;
  for (const auto& f : c.frames)
    if (j < intact.size() && f == intact[j]) ++j;
  CHECK(j == intact.size() && c.frames.size() == intact.size());
  recovered = static_cast<double>(j) / static_cast<double>(intact.size());
  out = c.st;
  std::printf("flux abîmé au hasard (1 trame sur %d, %zu abîmées sur 3000) : %zu trames intactes retrouvées sur %zu "
              "(%.1f %%), %llu resynchronisations, %llu sommes fausses, %llu octets perdus\n",
              every, damaged, j, intact.size(), 100.0 * recovered, static_cast<unsigned long long>(c.st.resyncs),
              static_cast<unsigned long long>(c.st.badChecksum), static_cast<unsigned long long>(c.st.lostBytes));
  return 0;
}

int EchoPings() {
  Bytes s;
  Append(s, Frame(kPingAsciiText, Text("HydroSim SIMULATED DATA - essai")));
  Append(s, Frame(kPingDeviceInformation, Bytes{1, 2, 3, 29, 0, 0}));
  Append(s, Frame(kPingProtocolVersion, Bytes{1, 0, 0, 0}));
  Append(s, Frame(kPingDistance, Distance(12000, 100, 0)));        // + profil du même ping
  Append(s, Frame(kPingProfile, Profile(12000, 100, 0, 200)));
  Append(s, Frame(kPingDistance, Distance(12100, 90, 1)));         // distance seule
  Append(s, Frame(kPingDistance, Distance(0, 0, 2)));              // sans fond, + profil
  Append(s, Frame(kPingProfile, Profile(0, 0, 2, 200)));
  Append(s, Frame(kPingDistance, Distance(12200, 100, 3)));        // désaccord avec le profil
  Append(s, Frame(kPingProfile, Profile(12250, 100, 3, 200)));
  Bytes ds;
  P32(ds, 12300);
  P8(ds, 77);
  Append(s, Frame(kPingDistanceSimple, ds));
  Append(s, Frame(kPingDistance, Distance(12400, 100, 5)));        // dernier : rendu au Flush
  std::vector<PingEcho> e;
  PingDecoder::Sinks sk;
  sk.echo = [&](const PingEcho& x) { e.push_back(x); };
  sk.side = [&](const PingSideScan&) {};
  PingStream ps;
  ps.Push(s.data(), s.size(), sk);
  CHECK(e.size() == 5);  // le dernier 1212 attend le message suivant
  ps.Flush(sk);
  CHECK(e.size() == 6);
  CHECK(e[0].source == kPingProfile && e[0].pingNumber == 0 && e[0].distanceM == 12.0 && e[0].samples.size() == 200);
  CHECK(e[0].upperM == 0 && e[0].lowerM == 20.0 && e[0].confidence == 100 && !e[0].distanceMismatch && e[0].chan == 0);
  CHECK(e[1].source == kPingDistance && e[1].samples.empty() && std::fabs(e[1].distanceM - 12.1) < 1e-9);
  CHECK(e[2].source == kPingProfile && std::isnan(e[2].distanceM) && e[2].confidence == 0);
  CHECK(e[3].distanceMismatch && std::fabs(e[3].distanceM - 12.25) < 1e-9);
  CHECK(e[4].source == kPingDistanceSimple && !e[4].hasPingNumber && e[4].confidence == 77 && e[4].transmitDurationUs < 0);
  CHECK(e[5].source == kPingDistance && e[5].pingNumber == 5);
  const PingDecoderStats& st = ps.Stats().decoder;
  CHECK(st.simulated && st.hasDeviceInfo && st.deviceInfo.deviceType == 1 && st.deviceInfo.minor == 29);
  CHECK(st.hasProtocolVersion && st.protocolVersion.major == 1 && st.echoPings == 6 && st.echoProfiles == 3);
  CHECK(st.echoNoBottom == 1 && st.distanceMismatch == 1);
  // forme prise par PingBottom sans changement
  BottomPing b;
  PingBottom(e[0].samples.data(), static_cast<int>(e[0].samples.size()), e[0].upperM, e[0].lowerM, e[0].distanceM,
             false, BottomOptions(), b);
  CHECK(b.status == BottomStatus::kOk && std::fabs(b.pickM - 12.0) < 0.2);
  std::printf("Ping 1D : distance + profil, distance seule, sans fond, désaccord, distance_simple ; PingBottom : fond "
              "à %.2f m\n", b.pickM);
  return 0;
}

int SidePings() {
  // deux bords, puis bord tribord manquant, puis échelles différentes, puis bords dans l'ordre inverse
  Bytes s;
  Append(s, Frame(kOsPingParams, Params()));
  Append(s, Frame(kOsMonoProfile, Mono(0, 0, 400)));
  Append(s, Frame(kOsMonoProfile, Mono(0, 1, 400)));
  Append(s, Frame(kOsMonoProfile, Mono(1, 0, 400)));               // tribord manquant
  Append(s, Frame(kOsMonoProfile, Mono(2, 0, 400, 40000)));
  Append(s, Frame(kOsMonoProfile, Mono(2, 1, 200, 30000)));         // échelle différente
  Append(s, Frame(kOsMonoProfile, Mono(3, 1, 400)));
  Append(s, Frame(kOsMonoProfile, Mono(3, 0, 400)));
  std::vector<PingSideScan> v;
  PingDecoder::Sinks sk;
  sk.side = [&](const PingSideScan& x) { v.push_back(x); };
  PingStream ps;
  ps.Push(s.data(), s.size(), sk);
  ps.Flush(sk);
  CHECK(v.size() == 4);
  OsMonoProfileMsg port, stbd;
  const Bytes mp = Mono(0, 0, 400), ms = Mono(0, 1, 400);
  CHECK(ReadOsMonoProfile(mp.data(), mp.size(), 16, port) && ReadOsMonoProfile(ms.data(), ms.size(), 16, stbd));
  const PingSideScan& a = v[0];
  CHECK(a.port && a.stbd && !a.resampled && a.rangeM == 40.0 && a.samples.size() == 800 && a.freqHz == 450000);
  CHECK(a.soundSpeedMps == 1500.0 && a.vehicleHeadingDeg == 90.0f && a.transducerHeadingDeg[0] == -90.0f);
  for (int i = 0; i < 400; ++i) {
    CHECK(a.samples[399 - i] == std::min(255u, (port.pwr[i] + 128u) >> 8));  // bâbord retourné
    CHECK(a.samples[400 + i] == std::min(255u, (stbd.pwr[i] + 128u) >> 8));
  }
  CHECK(v[1].port && !v[1].stbd && v[1].samples.size() == 800 &&
        std::all_of(v[1].samples.begin() + 400, v[1].samples.end(), [](uint8_t x) { return x == 0; }));
  CHECK(v[2].resampled && v[2].rangeM == 40.0 && v[2].samples.size() == 800);  // pas le plus fin : 0,1 m
  CHECK(v[2].samples[400 + 310] == 0 && v[2].samples[400 + 290] != 0);  // tribord : 30 m seulement
  CHECK(v[3].port && v[3].stbd && v[3].pingNumber == 3 && v[3].samples == a.samples);
  const PingDecoderStats& st = ps.Stats().decoder;
  CHECK(st.sidePings == 4 && st.sideIncomplete == 1 && st.sideResampled == 1 && st.hasParams &&
        st.params.numResults == 1000);

  // points sur 8 bits ; bord tiré du cap du transducteur (voies inversées)
  Bytes s8;
  Append(s8, Frame(kOsMonoProfile, Mono(0, 0, 100, 40000, 0, 0, 8)));
  Append(s8, Frame(kOsMonoProfile, Mono(0, 1, 100, 40000, 0, 0, 8)));
  PingDecoderOptions o8;
  o8.pwrBits = 8;
  PingStream p8(PingFramerOptions(), o8);
  v.clear();
  p8.Push(s8.data(), s8.size(), sk);
  CHECK(v.size() == 1 && v[0].samples[99] == 0 && v[0].samples[100] == static_cast<uint8_t>(5000u & 0xFF));
  Bytes sh;
  Append(sh, Frame(kOsMonoProfile, Mono(0, 1, 100, 40000, 0, -90.0f)));  // voie 1 mais à bâbord
  Append(sh, Frame(kOsMonoProfile, Mono(0, 0, 100, 40000, 0, 90.0f)));
  PingDecoderOptions oh;
  oh.side = PingSideRule::kTransducerHeading;
  PingStream phd(PingFramerOptions(), oh);
  v.clear();
  phd.Push(sh.data(), sh.size(), sk);
  CHECK(v.size() == 1 && v[0].transducerHeadingDeg[0] == -90.0f && v[0].transducerHeadingDeg[1] == 90.0f);
  CHECK(v[0].samples[99] == std::min(255u, (5000u + 128u) >> 8));  // voie 1 (base 5000) côté bâbord
  // 16 bits annoncés, 8 bits reçus : illisible
  PingStream pbad;
  pbad.Push(s8.data(), s8.size(), sk);
  CHECK(pbad.Stats().decoder.unreadable == 2);

  // pings pris par LiveSideScan sans changement (navigation synthétique : route à l'est, 3 m/s)
  LiveSideScan live;
  std::vector<PingSideScan> pings;
  Bytes ls;
  for (uint32_t k = 0; k < 400; ++k) {
    for (int ch = 0; ch < 2; ++ch) {  // colonne d'eau faible jusqu'au fond (10 m), puis écho du fond
      Bytes m = Mono(k, ch, 400);
      for (int i = 0; i < 400; ++i) {
        const unsigned v = i < 100 ? 600u + (i * 37u + k * 11u) % 400u : 30000u + (i * 997u + k * 131u + ch) % 20000u;
        m[52 + 2 * i] = static_cast<uint8_t>(v & 0xFF);
        m[53 + 2 * i] = static_cast<uint8_t>(v >> 8);
      }
      Append(ls, Frame(kOsMonoProfile, m));
    }
  }
  PingDecoder::Sinks lk;
  lk.side = [&](const PingSideScan& x) {
    LivePing p = x.ToLive(static_cast<int64_t>(x.timestampMs) * 1000);
    p.navOk = true;
    p.nav.lat = 48.38;
    p.nav.lon = -4.49 + x.pingNumber * 0.6 / 73900.0;
    p.nav.headingRad = M_PI / 2;
    p.nav.rollRad = p.nav.pitchRad = 0;
    live.Push(p);
  };
  PingStream pl;
  pl.Push(ls.data(), ls.size(), lk);
  pl.Flush(lk);
  live.Finish();
  CHECK(live.Stats().pings == 400 && live.Stats().rejected == 0 && live.Stats().placed == 400);
  CHECK(!live.Mosaic().blocks.empty());
  std::printf("Omniscan : bords réunis, bord manquant, échelles différentes, 8 bits, bord par le cap ; "
              "LiveSideScan : %lld pings placés\n", live.Stats().placed);
  return 0;
}

int HydroSimCopies(const std::string& dir) {
  const std::string tsv = dir + "/hydrosim_ping_t19c.tsv";
  PingStreamStats s1, s2;
  std::vector<PingEcho> echoes;
  std::vector<PingSideScan> sides;
  if (Compare(dir + "/simule_ping1d_t19c.bin", tsv, &s1, &echoes, nullptr)) return 1;
  if (Compare(dir + "/simule_omniscan450_t19c.bin", tsv, &s2, nullptr, &sides)) return 1;
  CHECK(s1.decoder.simulated && s2.decoder.simulated);  // « HydroSim SIMULATED DATA » au démarrage
  CHECK(s1.framer.lostBytes == 0 && s1.framer.badChecksum == 0 && s2.framer.lostBytes == 0);
  CHECK(s1.decoder.hasDeviceInfo && s1.decoder.deviceInfo.deviceType == 1 && !s2.decoder.hasDeviceInfo);
  CHECK(s1.decoder.unknown == 0 && s2.decoder.unknown == 0 && s1.decoder.unreadable == 0 && s2.decoder.unreadable == 0);
  CHECK(echoes.size() == s1.decoder.byId[kPingProfile] && s1.decoder.distanceMismatch == 0);
  CHECK(sides.size() * 2 == s2.decoder.byId[kOsMonoProfile] && s2.decoder.sideIncomplete == 0);
  int ok = 0;
  for (const auto& e : echoes) {
    BottomPing b;
    PingBottom(e.samples.data(), static_cast<int>(e.samples.size()), e.upperM, e.lowerM, e.distanceM, false,
               BottomOptions(), b);
    if (b.status == BottomStatus::kOk) ++ok;
  }
  CHECK(ok * 10 >= static_cast<int>(echoes.size()) * 9);
  for (const auto& s : sides) CHECK(s.rangeM == 40.0 && s.samples.size() == 2000 && s.port && s.stbd);
  std::printf("HydroSim : Ping 1D %zu pings (profils identiques champ par champ, distance = vérité au mm), PingBottom "
              "%d / %zu ; Omniscan %zu pings (2 × 1 000 points, heure = vérité) ; données marquées simulées\n",
              echoes.size(), ok, echoes.size(), sides.size());
  return 0;
}

int Speed(const std::string& dir) {
  for (const char* name : {"simule_ping1d_t19c.bin", "simule_omniscan450_t19c.bin"}) {
    Bytes d;
    CHECK(ReadFile(dir + "/" + name, d));
    const int reps = 40;
    uint64_t frames = 0, pings = 0;
    PingDecoder::Sinks sk;
    sk.echo = [&](const PingEcho&) { ++pings; };
    sk.side = [&](const PingSideScan&) { ++pings; };
    const int64_t t0 = NowNs();
    for (int r = 0; r < reps; ++r) {
      PingStream ps;
      for (size_t pos = 0; pos < d.size(); pos += 1460)  // lectures de la taille d'un paquet TCP
        ps.Push(d.data() + pos, std::min<size_t>(1460, d.size() - pos), sk);
      ps.Flush(sk);
      frames += ps.Stats().framer.frames;
    }
    const double s = (NowNs() - t0) * 1e-9;
    const bool omni = std::strstr(name, "omniscan") != nullptr;
    const double rate = omni ? 5.0 : 10.0;
    const double perPing = s / static_cast<double>(pings);
    std::printf("débit %s : %.0f trames/s, %.0f pings/s, %.1f Mo/s ; %.1f µs par ping, charge à %.0f pings/s : "
                "%.4f %% d'un cœur\n", omni ? "Omniscan" : "Ping 1D", frames / s, pings / s,
                d.size() * static_cast<double>(reps) / s / 1e6, perPing * 1e6, rate, 100.0 * perPing * rate);
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::string data;
#ifdef BATHYCORE_TEST_DATA
  data = std::string(BATHYCORE_TEST_DATA) + "/sonar";
#endif
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--data") == 0 && i + 1 < argc) {
      data = argv[++i];
    } else if (std::strcmp(argv[i], "--compare") == 0 && i + 2 < argc) {
      return Compare(argv[i + 1], argv[i + 2]);
    } else {
      std::printf("usage : test_sonar_ping [--data <dossier>] | --compare <flux .bin> <tsv>\n");
      return 2;
    }
  }
  if (FramesAndChunks() || DamagedStream() || EchoPings() || SidePings()) return 1;
  double rec = 0;
  PingFramerStats st;
  for (int every : {50, 10, 3})
    if (RandomDamage(every, rec, st)) return 1;
  if (data.empty()) {
    std::printf("copies HydroSim : dossier non donné\n");
    return 1;
  }
  if (HydroSimCopies(data) || Speed(data)) return 1;
  std::printf("sonar_ping : tout est juste\n");
  return 0;
}
