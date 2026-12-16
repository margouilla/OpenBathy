// OpenBathy - libs/sonar : lecture des journaux Humminbird (.DAT, dossier des .SON et .IDX), T19f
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

// Écrit d'après les descriptions publiques du format (PINGVerter et PING-Mapper de C. Bodine, licence MIT : aucune
// ligne de code reprise, seulement la disposition des champs ; HydroSim, encodeur HumminbirdLog et lecteur
// read_humminbird). Hypothèses notées dans docs/DECISIONS.md (T19f).
//
// <nom>.DAT : 64 octets gros-boutiens (9xx, Helix : octet 0 = 0xC1), 96 ou 100 octets petit-boutiens (Solix :
// 0xC3), ou balises texte « <Clé=valeur> » (Onix). Champs : eau (+1), date Unix (+20), position de départ (+24,
// +28), nom du .SON (+32), nombre de pings (+44), durée en ms (+48), taille d'une ligne (+52).
// <nom>/B00n.SON : pings bout à bout ; entête étiqueté gros-boutien : C0 DE AB 21, puis des champs « étiquette,
// valeur » (étiquette >= 0x80 : 4 octets, sinon 1) jusqu'à l'octet 0x21, puis les échantillons (8 bits, du plus
// près au plus loin, pas fixe de 2 cm). Étiquettes lues : 0x80 n° d'enregistrement, 0x81 heure (ms), 0x82 / 0x83
// est / nord (Mercator Humminbird), 0x84 qualité et cap (1/10 °), 0x85 qualité et vitesse (dm/s), 0x87 profondeur
// (dm), 0x50 faisceau, 0x92 fréquence (Hz), 0xA0 nombre d'échantillons ; les autres sont gardés tels quels
// (SonarLog::Header). <nom>/B00n.IDX : (heure ms, position) gros-boutiens par ping, comparés aux pings.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "SonarLogFormats.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Text.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace bathycore::sonar {

using util::Tr;

namespace detail {

bool BlockFile::Open(const std::string& path) {
  Close();
  f_ = util::OpenUtf8(path, "rb");
  if (!f_) return false;
  size_ = (long long)util::FileSize(path);
  if (size_ < 0) {
    Close();
    return false;
  }
  return true;
}

void BlockFile::Close() {
  if (f_) std::fclose(f_);
  f_ = nullptr;
  buf_.clear();
  buf_.shrink_to_fit();
  base_ = -1;
  have_ = 0;
  size_ = 0;
}

const uint8_t* BlockFile::At(long long pos, size_t n) {
  if (!f_ || pos < 0 || n > block_ || pos + (long long)n > size_) return nullptr;
  if (pos < base_ || pos + (long long)n > base_ + have_) {
    if (buf_.size() != block_) buf_.resize(block_);
    if (util::Seek64(f_, pos, SEEK_SET) != 0) {
      base_ = -1;
      have_ = 0;
      return nullptr;
    }
    base_ = pos;
    have_ = (long long)std::fread(buf_.data(), 1, buf_.size(), f_);
    if (have_ < (long long)n) return nullptr;
  }
  return buf_.data() + (pos - base_);
}

}  // namespace detail

namespace {

using detail::BeU16;
using detail::BeU32;
using detail::LeU32;

constexpr size_t kSonBlock = 2u << 20;  // lecture par blocs de 2 Mio par .SON
constexpr size_t kMaxHead = 512;        // entête de ping le plus long accepté
constexpr double kPixM = 0.02;          // pas des échantillons (m), PING-Mapper et HydroSim
constexpr double kFt = 0.3048;

std::string Lower(std::string s) {
  for (auto& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}

bool ReadSmall(const std::string& path, std::vector<uint8_t>& out, size_t maxBytes) {
  out.clear();
  const long long n = (long long)util::FileSize(path);
  if (n < 0 || n > (long long)maxBytes) return false;
  std::FILE* f = util::OpenUtf8(path, "rb");
  if (!f) return false;
  out.resize((size_t)n);
  const size_t got = n > 0 ? std::fread(out.data(), 1, (size_t)n, f) : 0;
  std::fclose(f);
  return got == (size_t)n;
}

// Balises « <Clé=valeur> » d'un .DAT d'Onix (valeurs entières)
std::map<std::string, long long> OnixTags(const std::vector<uint8_t>& d) {
  std::map<std::string, long long> kv;
  const std::string s(d.begin(), d.end());
  size_t p = 0;
  while ((p = s.find('<', p)) != std::string::npos) {
    const size_t eq = s.find('=', p), gt = s.find('>', p);
    if (eq == std::string::npos || gt == std::string::npos || eq > gt) break;
    const std::string key = s.substr(p + 1, eq - p - 1), val = s.substr(eq + 1, gt - eq - 1);
    char* end = nullptr;
    const long long v = std::strtoll(val.c_str(), &end, 10);
    if (end && *end == '\0' && !val.empty()) kv[key] = v;
    p = gt + 1;
  }
  return kv;
}

bool IsOnixText(const std::vector<uint8_t>& d) {
  return !d.empty() && d[0] == '<' && std::string(d.begin(), d.end()).find("<NumberOfPings=") != std::string::npos;
}

bool IsBinaryDat(const std::vector<uint8_t>& d) {
  return (d.size() == 64 || d.size() == 96 || d.size() == 100) && d[0] >= 0xC0 && d[0] <= 0xC3;
}

// Dossier des .SON : <dossier du .DAT>/<nom sans extension>, casse ignorée si besoin (Linux)
std::filesystem::path SonDir(const std::string& datPath) {
  std::error_code ec;
  const std::filesystem::path dat = util::U8Path(datPath);
  const std::filesystem::path want = dat.parent_path() / dat.stem();
  if (std::filesystem::is_directory(want, ec)) return want;
  const std::filesystem::path parent = dat.parent_path().empty() ? std::filesystem::path(".") : dat.parent_path();
  const std::string stem = Lower(dat.stem().u8string());
  for (std::filesystem::directory_iterator it(parent, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_directory(ec) && Lower(it->path().filename().u8string()) == stem) return it->path();
  return want;
}

// Faisceau d'après le nom « B00n.SON » (-1 : inconnu)
int BeamOfName(const std::string& name) {
  const std::string l = Lower(name);
  if (l.size() == 8 && l[0] == 'b' && l.substr(4) == ".son" && std::isdigit((unsigned char)l[1]) &&
      std::isdigit((unsigned char)l[2]) && std::isdigit((unsigned char)l[3]))
    return std::atoi(l.substr(1, 3).c_str());
  return -1;
}

// Voie (numéro Lowrance gardé pour les traitements) d'un faisceau Humminbird
uint16_t ChannelOfBeam(int beam) {
  switch (beam) {
    case 0: return kChanSecondary;  // 83 kHz (50 kHz selon les modèles)
    case 1: return kChanPrimary;    // 200 kHz
    case 2:
    case 3: return kChanSideComposite;  // latéral bâbord / tribord, réunis
    case 4: return kChanDownScan;
    default: return static_cast<uint16_t>(100 + std::max(0, beam));
  }
}

// Ping suivant d'un .SON (entête lu, échantillons non lus) ; erreur gardée dans le fichier
void Peek(HumFile& f, uint32_t lineSize) {
  if (f.hasPeek || f.done || f.err != LogEnd::kNone) return;
  const long long remain = f.bf.Size() - f.next;
  if (remain <= 0) {
    f.done = true;
    return;
  }
  const size_t avail = (size_t)std::min<long long>(remain, (long long)kMaxHead);
  const uint8_t* h = f.bf.At(f.next, avail);
  auto fail = [&](LogEnd why, const std::string& what) {
    f.err = why;
    f.errDetail = util::Format(Tr("{0} : {1} (octet {2})"), {f.name, what, std::to_string(f.next)});
  };
  if (!h) return fail(LogEnd::kReadError, Tr("lecture impossible"));
  if (avail < 4) return fail(LogEnd::kTruncated, Tr("ping coupé par la fin du fichier"));
  if (!(h[0] == 0xC0 && h[1] == 0xDE && h[2] == 0xAB && h[3] == 0x21))
    return fail(LogEnd::kBadRecord, Tr("début de ping attendu"));
  HumPing p;
  p.pos = f.next;
  p.beam = f.beam;
  bool hasN = false;
  size_t q = 4;
  for (;;) {
    if (q >= avail) {
      return fail(avail == (size_t)remain ? LogEnd::kTruncated : LogEnd::kBadRecord,
                  avail == (size_t)remain ? Tr("ping coupé par la fin du fichier") : Tr("entête de ping trop long"));
    }
    const uint8_t t = h[q];
    if (t == 0x21) break;
    const size_t len = t >= 0x80 ? 4 : 1;
    if (q + 1 + len > avail) {
      return fail(avail == (size_t)remain ? LogEnd::kTruncated : LogEnd::kBadRecord,
                  avail == (size_t)remain ? Tr("ping coupé par la fin du fichier") : Tr("entête de ping trop long"));
    }
    const uint8_t* v = h + q + 1;
    switch (t) {
      case 0x80: p.record = BeU32(v); p.hasRecord = true; break;
      case 0x81: p.timeMs = BeU32(v); break;
      case 0x82: p.east = detail::AsI32(BeU32(v)); break;
      case 0x83: p.north = detail::AsI32(BeU32(v)); break;
      case 0x84: p.headQ = BeU16(v); p.headDeci = BeU16(v + 2); break;
      case 0x85: p.speedQ = BeU16(v); p.speedDm = BeU16(v + 2); break;
      case 0x87: p.depthDm = BeU32(v); break;
      case 0x50: p.beam = v[0]; break;
      case 0x92: p.freqHz = BeU32(v); break;
      case 0xA0: p.n = BeU32(v); hasN = true; break;
      default: break;  // champ inconnu : gardé dans l'entête (Header), non interprété
    }
    q += 1 + len;
  }
  p.headLen = (uint32_t)(q + 1);
  if (!hasN) {
    if (lineSize <= p.headLen) return fail(LogEnd::kBadRecord, Tr("nombre d'échantillons inconnu"));
    p.n = lineSize - p.headLen;
  }
  if (p.n > 32767) return fail(LogEnd::kBadSize, Tr("nombre d'échantillons trop grand"));
  p.data = p.pos + p.headLen;
  p.truncated = p.data + (long long)p.n > f.bf.Size();
  // index : (heure, position) du ping de même rang ; un écart est compté, l'index n'est pas utilisé
  if (f.hasIdx) {
    const size_t k = (size_t)f.count * 8;
    if (k + 8 <= f.idx.size()) {
      if (BeU32(&f.idx[k + 4]) != (uint32_t)(p.pos & 0xFFFFFFFFLL) || BeU32(&f.idx[k]) != p.timeMs) ++f.idxMismatch;
    } else {
      ++f.idxMismatch;
    }
  }
  f.peek = p;
  f.hasPeek = true;
}

uint64_t KeyOf(const HumPing& p) { return p.hasRecord ? p.record : p.timeMs; }

void FillCommon(SonarFrame& fr, const HumPing& p, uint32_t startDate) {
  fr.date = startDate;
  fr.timeMs = detail::AsI32(p.timeMs);
  fr.posCode = kPosHumminbird;
  fr.east = p.east;
  fr.north = p.north;
  fr.freqHz = p.freqHz;
  fr.freqCode = 255;
  fr.depthFt = p.depthDm > 0 ? (float)(p.depthDm * 0.1 / kFt) : 0.f;
  fr.flags = 0;
  if (fr.east != 0 || fr.north != 0) fr.flags |= kFlagPosition;
  if (p.headQ != 0) {
    fr.headingRad = (float)(p.headDeci * 0.1 * M_PI / 180.0);
    fr.flags |= kFlagHeading;
  }
  if (p.speedQ != 0) {
    fr.gpsSpeedKn = (float)(p.speedDm * 0.1 * 3600.0 / 1852.0);
    fr.flags |= kFlagGpsSpeed;
  }
}

}  // namespace

bool IsHumminbirdDat(const std::string& path) {
  if (Lower(util::U8Path(path).extension().u8string()) != ".dat") return false;
  std::vector<uint8_t> d;
  if (!ReadSmall(path, d, 4096)) return false;
  return IsBinaryDat(d) || IsOnixText(d);
}

bool SonarLog::OpenHumminbird(const std::string& path, std::string& err) {
  std::vector<uint8_t> d;
  if (!ReadSmall(path, d, 4096)) {
    err = Tr("Impossible d'ouvrir ") + path;
    return false;
  }
  auto st = std::make_unique<HumminbirdState>();
  uint32_t unix = 0;
  if (IsOnixText(d)) {
    const auto kv = OnixTags(d);
    auto get = [&](const char* k) { auto it = kv.find(k); return it == kv.end() ? 0LL : it->second; };
    st->datRecords = (uint32_t)get("NumberOfPings");
    st->datLengthMs = (uint32_t)get("TotalTimeMs");
    st->lineSize = (uint32_t)get("PingSizeBytes");
    unix = (uint32_t)get("StartTimeUnix");
    variant_ = "onix";
  } else if (IsBinaryDat(d)) {
    const bool be = d.size() == 64;  // 9xx / Helix : gros-boutien ; Solix (96, 100 octets) : petit-boutien
    auto u32 = [&](size_t off) { return be ? BeU32(&d[off]) : LeU32(&d[off]); };
    st->water = d[1];
    unix = u32(20);
    st->datRecords = u32(44);
    st->datLengthMs = u32(48);
    st->lineSize = u32(52);
    variant_ = be ? "9xx" : "solix";
  } else {
    err = Tr("Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD, XTF, EdgeTech JSF)");
    return false;
  }
  const std::filesystem::path dir = SonDir(path);
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) {
    err = util::Format(Tr("Dossier des pings Humminbird introuvable : {0}"), {dir.u8string()});
    return false;
  }
  std::vector<std::filesystem::path> sons;
  for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_regular_file(ec) && Lower(it->path().extension().u8string()) == ".son") sons.push_back(it->path());
  std::sort(sons.begin(), sons.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
    return a.filename().u8string() < b.filename().u8string();
  });
  if (sons.empty()) {
    err = util::Format(Tr("Aucun fichier de pings (.SON) dans {0}"), {dir.u8string()});
    return false;
  }
  for (const auto& sp : sons) {
    auto f = std::make_unique<HumFile>(kSonBlock);
    f->path = sp.u8string();
    f->name = sp.filename().u8string();
    if (!f->bf.Open(f->path)) {
      err = Tr("Impossible d'ouvrir ") + f->path;
      return false;
    }
    std::filesystem::path ip = sp;
    ip.replace_extension(sp.extension().u8string() == ".SON" ? ".IDX" : ".idx");
    if (!std::filesystem::exists(ip, ec)) {
      ip.replace_extension(sp.extension().u8string() == ".SON" ? ".idx" : ".IDX");
    }
    f->hasIdx = ReadSmall(ip.u8string(), f->idx, (size_t)1 << 30);
    if (!f->hasIdx) st->openNotes.push_back(util::Format(Tr("{0} : index (.IDX) absent ou illisible"), {f->name}));
    f->beam = BeamOfName(f->name);
    // faisceau donné par le premier ping (étiquette 0x50), sinon par le nom du fichier
    Peek(*f, st->lineSize);
    if (f->hasPeek && f->peek.beam >= 0) f->beam = f->peek.beam;
    total_ += f->bf.Size();
    dataFiles_.push_back(f->path);
    st->files.push_back(std::move(f));
  }
  for (size_t i = 0; i < st->files.size(); ++i) {
    const int b = st->files[i]->beam;
    if (b == 2 && st->port < 0) st->port = (int)i;
    if (b == 3 && st->stbd < 0) st->stbd = (int)i;
  }
  if ((st->port < 0) != (st->stbd < 0))
    st->openNotes.push_back(st->port < 0 ? Tr("latéral : fichier bâbord (faisceau 2) absent, bord laissé vide")
                                         : Tr("latéral : fichier tribord (faisceau 3) absent, bord laissé vide"));
  // taille de l'entête de ping : variante (67 : 9xx ; 72 : Helix, Onix ; 152 : Solix)
  for (const auto& f : st->files)
    if (f->hasPeek) {
      version_ = (int)f->peek.headLen;
      break;
    }
  if (variant_ == "9xx" && version_ == 72) variant_ = "helix";
  format_ = kFormatHumminbird;
  startDate_ = unix;
  startSeen_ = true;
  hum_ = std::move(st);
  Rewind();
  return true;
}

bool SonarLog::NextHumminbird(SonarFrame& fr) {
  HumminbirdState& st = *hum_;
  auto finish = [&](LogEnd why, const std::string& detail) {
    Stop(why, detail);
    long long mis = 0;
    for (const auto& f : st.files) mis += f->idxMismatch;
    if (mis > 0)
      notes_.push_back(util::Format(Tr("{0} entrée(s) des index (.IDX) différente(s) des pings des .SON (index non utilisé)"),
                              {std::to_string(mis)}));
    if (st.sideUnpaired > 0)
      notes_.push_back(util::Format(Tr("latéral : {0} ping(s) sans l'autre bord (bord complété par des 0)"),
                              {std::to_string(st.sideUnpaired)}));
    if (why == LogEnd::kEnd && st.datRecords > 0 && st.datRecords != (uint32_t)st.pings)
      notes_.push_back(util::Format(Tr("le .DAT annonce {0} pings, {1} lus"),
                              {std::to_string(st.datRecords), std::to_string(st.pings)}));
    return false;
  };
  // fichier dont le prochain ping a le plus petit n° d'enregistrement (à égalité : ordre des fichiers) ; un fichier
  // en erreur se place juste après son dernier ping lu
  int best = -1;
  uint64_t bestKey = 0;
  bool bestErr = false;
  for (size_t i = 0; i < st.files.size(); ++i) {
    HumFile& f = *st.files[i];
    Peek(f, st.lineSize);
    if (f.done) continue;
    const bool isErr = f.err != LogEnd::kNone;
    // f.peek garde le dernier ping lu quand le suivant est illisible
    const uint64_t key = !isErr ? KeyOf(f.peek) : (f.count ? KeyOf(f.peek) + 1 : 0);
    if (best < 0 || key < bestKey) {
      best = (int)i;
      bestKey = key;
      bestErr = isErr;
    }
  }
  if (best < 0) return finish(LogEnd::kEnd, std::string());
  if (bestErr) return finish(st.files[(size_t)best]->err, st.files[(size_t)best]->errDetail);

  fr = SonarFrame();
  int cutFile = -1;  // fichier coupé par sa fin
  long long cutPos = 0;
  const bool side = best == st.port || best == st.stbd;
  if (!side) {
    HumFile& f = *st.files[(size_t)best];
    const HumPing p = f.peek;
    FillCommon(fr, p, startDate_);
    fr.pos = p.pos;
    fr.dataPos = p.data;
    fr.samples = (uint16_t)p.n;
    fr.size = p.headLen + p.n;
    fr.truncated = p.truncated;
    if (p.truncated) {
      cutFile = best;
      cutPos = p.pos;
    }
    fr.file = (uint8_t)best;
    fr.channel = ChannelOfBeam(p.beam >= 0 ? p.beam : f.beam);
    fr.chan = ChanCode(fr.channel);
    fr.index = st.counters[fr.channel]++;
    fr.upperFt = 0.f;
    fr.lowerFt = (float)(p.n * kPixM / kFt);
    f.next = p.data + p.n;
    ++f.count;
    f.hasPeek = false;
    ++st.pings;
  } else {
    // latéral : ping de même rang de chaque bord (bâbord [0], tribord [1])
    const int fi[2] = {st.port, st.stbd};
    const HumPing* sp[2] = {nullptr, nullptr};
    for (int k = 0; k < 2; ++k) {
      if (fi[k] < 0) continue;
      HumFile& f = *st.files[(size_t)fi[k]];
      if (f.hasPeek && f.err == LogEnd::kNone) sp[k] = &f.peek;
    }
    const HumPing& lead = sp[0] ? *sp[0] : *sp[1];
    if (!sp[0] || !sp[1]) ++st.sideUnpaired;
    FillCommon(fr, lead, startDate_);
    fr.split = true;
    uint32_t half = 0;
    fr.size = 0;
    for (int k = 0; k < 2; ++k) {
      if (!sp[k]) continue;
      fr.sideFile[k] = (uint8_t)fi[k];
      fr.sidePos[k] = sp[k]->pos;
      fr.sideData[k] = sp[k]->data;
      fr.sideSamples[k] = (uint16_t)sp[k]->n;
      fr.size += sp[k]->headLen;
      if (sp[k]->truncated && cutFile < 0) {
        fr.truncated = true;
        cutFile = fi[k];
        cutPos = sp[k]->pos;
      }
      half = std::max(half, sp[k]->n);
    }
    fr.file = (uint8_t)(sp[0] ? fi[0] : fi[1]);
    fr.pos = lead.pos;
    fr.dataPos = lead.data;
    fr.samples = (uint16_t)(2 * half);
    fr.size += 2 * half;  // entêtes des deux bords + échantillons réunis
    fr.channel = kChanSideComposite;
    fr.chan = kChanSideComposite;
    fr.index = st.counters[fr.channel]++;
    const float rFt = (float)(half * kPixM / kFt);
    fr.upperFt = -rFt;
    fr.lowerFt = rFt;
    for (int k = 0; k < 2; ++k) {
      if (!sp[k]) continue;
      HumFile& f = *st.files[(size_t)fi[k]];
      f.next = sp[k]->data + sp[k]->n;
      ++f.count;
      f.hasPeek = false;
      ++st.pings;
    }
  }
  if (fr.truncated) {
    finish(LogEnd::kTruncated, util::Format(Tr("{0} : {1} (octet {2})"), {st.files[(size_t)cutFile]->name,
                                                                          Tr("ping coupé par la fin du fichier"),
                                                                          std::to_string(cutPos)}));
  }
  return true;
}

const uint8_t* SonarLog::SamplesHumminbird(const SonarFrame& fr) {
  if (!hum_) return nullptr;
  HumminbirdState& st = *hum_;
  if (!fr.split) {
    if (fr.file >= st.files.size()) return nullptr;
    return st.files[fr.file]->bf.At(fr.dataPos, fr.samples);
  }
  const size_t half = fr.samples / 2;
  side_.assign(fr.samples, 0);
  for (int k = 0; k < 2; ++k) {
    if (fr.sideFile[k] == 255) continue;
    if (fr.sideFile[k] >= st.files.size() || fr.sideSamples[k] > half) return nullptr;
    const uint8_t* p = st.files[fr.sideFile[k]]->bf.At(fr.sideData[k], fr.sideSamples[k]);
    if (!p) return nullptr;
    const size_t n = fr.sideSamples[k];
    if (k == 0) {
      for (size_t j = 0; j < n; ++j) side_[half - 1 - j] = p[j];  // bâbord : du loin vers le centre
    } else {
      std::memcpy(&side_[half], p, n);  // tribord : du centre vers le loin
    }
  }
  return side_.data();
}

const uint8_t* SonarLog::HeaderHumminbird(const SonarFrame& fr, size_t& n, int side) {
  n = 0;
  if (!hum_ || side < 0 || side > 1) return nullptr;
  size_t file = fr.file;
  long long pos = fr.pos, data = fr.dataPos;
  if (fr.split) {
    if (fr.sideFile[side] == 255) return nullptr;
    file = fr.sideFile[side];
    pos = fr.sidePos[side];
    data = fr.sideData[side];
  } else if (side != 0) {
    return nullptr;
  }
  if (file >= hum_->files.size() || data < pos || data - pos > (long long)kMaxHead) return nullptr;
  const uint8_t* p = hum_->files[file]->bf.At(pos, (size_t)(data - pos));
  if (p) n = (size_t)(data - pos);
  return p;
}

}  // namespace bathycore::sonar
