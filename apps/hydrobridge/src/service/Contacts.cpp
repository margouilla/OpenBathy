// OpenBathy - HydroBridge : contacts repérés sur le sonar latéral (rangement avec la session, GPX, vignettes)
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
#include "service/Contacts.h"

#include "bathycore/sonar/Contact.h"
#include "bathycore/geo/WebMerc.h"
#include "bathycore/sonar/Echogram.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Png.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>

namespace hb::service {

namespace c2 = bathycore::c2;
namespace fs = std::filesystem;
namespace geo = bathycore::geo;
namespace sonar = bathycore::sonar;
namespace util = bathycore::util;
using util::Format;
using util::Json;
using util::JsonWriter;
using util::Tr;

namespace {

constexpr const char* kFormat = "hydrobridge-contacts";
constexpr int kMajor = 1;
constexpr const char* kVersion = "1.0";

fs::path Folder(const std::string& dir) { return util::U8Path(dir) / "contacts"; }
std::string FileOf(const std::string& dir) { return (Folder(dir) / "contacts.json").u8string(); }
std::string ThumbOf(const std::string& dir, const std::string& id) { return (Folder(dir) / (id + ".png")).u8string(); }

double Real(const Json& j) {
  return j.type() == Json::Number ? j.num() : std::numeric_limits<double>::quiet_NaN();
}

std::string IsoUtc(int64_t us) {
  int64_t s = us / 1000000, r = us % 1000000;
  if (r < 0) {
    r += 1000000;
    --s;
  }
  const std::time_t t = static_cast<std::time_t>(s);
  std::tm tm{};
#if defined(_WIN32)
  if (gmtime_s(&tm, &t) != 0) return std::string();
#else
  if (!gmtime_r(&t, &tm)) return std::string();
#endif
  char b[64], o[80];
  std::strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%S", &tm);
  std::snprintf(o, sizeof o, "%s.%03dZ", b, static_cast<int>(r / 1000));
  return o;
}

// Texte d'un élément XML ; caractères de commande interdits en XML 1.0 retirés
std::string Xml(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (static_cast<unsigned char>(c) >= 0x20 || c == '\n' || c == '\t') o += c;
  }
  return o;
}

std::string Num(double v, const char* fmt) {
  char b[64];
  std::snprintf(b, sizeof b, fmt, v);
  for (char* p = b; *p; ++p)
    if (*p == ',') *p = '.';
  return b;
}

const char* KindText(const std::string& k) {
  return k == "wreck" ? Tr("épave") : k == "rock" ? Tr("roche") : k == "structure" ? Tr("structure") : Tr("autre");
}

}  // namespace

bool ContactSet::simulated() const {
  for (const auto& s : contacts)
    if (s.c.simulated) return true;
  return false;
}

std::string ContactsProductId(const std::string& session) { return StableUuid("hydrobridge/contacts/" + session); }

c2::Contact WireContact(const StoredContact& s) {
  c2::Contact c = s.c;
  if (s.logPosition) c.note += (c.note.empty() ? "" : "\n") + std::string(Tr("position du journal"));
  c.thumbBin = 0;
  return c;
}

std::string ContactsGpx(const ContactSet& s) {
  std::string o = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                  "<gpx version=\"1.1\" creator=\"HydroBridge\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n";
  for (const auto& x : s.contacts) {
    const c2::Contact c = WireContact(x);
    std::string desc;
    if (std::isfinite(c.heightM)) desc = Format(Tr("hauteur ≈ {0} m"), {Num(c.heightM, "%.1f")});
    if (std::isfinite(c.lengthM)) desc += (desc.empty() ? "" : "\n") + Format(Tr("longueur {0} m"), {Num(c.lengthM, "%.1f")});
    if (std::isfinite(c.widthM)) desc += (desc.empty() ? "" : "\n") + Format(Tr("largeur {0} m"), {Num(c.widthM, "%.1f")});
    if (c.outline.size() >= 3) {  // contour (T19e, suite) : sommets « lat lon » en degrés
      std::string v;
      for (const auto& p : c.outline) v += (v.empty() ? "" : " ; ") + Num(p[0], "%.7f") + " " + Num(p[1], "%.7f");
      desc += (desc.empty() ? "" : "\n") + Format(Tr("contour : {0}"), {v});
    }
    if (!c.note.empty()) desc += (desc.empty() ? "" : "\n") + c.note;
    if (c.simulated) desc += (desc.empty() ? "" : "\n") + std::string("SIMULATION");
    o += "  <wpt lat=\"" + Num(c.lat, "%.8f") + "\" lon=\"" + Num(c.lon, "%.8f") + "\">\n";
    o += "    <time>" + IsoUtc(c.t) + "</time>\n";
    o += "    <name>" + Xml((c.simulated ? "SIMULATION " : "") + c.label) + "</name>\n";
    if (!desc.empty()) o += "    <desc>" + Xml(desc) + "</desc>\n";
    o += "    <type>" + Xml(KindText(c.kind)) + "</type>\n  </wpt>\n";
  }
  return o + "</gpx>\n";
}

bool ContactThumb(const ImageryProduct& p, double lat, double lon, std::string& png, double bbox[4], size_t& filled) {
  png.clear();
  filled = 0;
  std::map<std::pair<int64_t, int64_t>, std::vector<uint8_t>> open;  // tuiles touchées (au plus quatre en pratique)
  const auto tile = [&](int64_t x, int64_t y) -> const uint8_t* {
    auto it = open.find({x, y});
    if (it == open.end()) {
      std::vector<uint8_t> px;
      for (auto b = p.batches.rbegin(); b != p.batches.rend() && px.empty(); ++b)  // dernière version d'abord
        for (size_t k = 0; k < b->refs.size(); ++k)
          if (b->refs[k].x == x && b->refs[k].y == y) {
            if (!c2::InflateTile(b->z[k], px)) px.clear();
            break;
          }
      it = open.emplace(std::make_pair(x, y), std::move(px)).first;
    }
    return it->second.empty() ? nullptr : it->second.data();
  };
  const double pixel = std::isfinite(p.info.pixelM) && p.info.pixelM > 0 ? p.info.pixelM
                                                                         : geo::PixelGroundSize(p.info.level, lat);
  sonar::MosaicThumb t;
  if (!sonar::CutMosaicThumb(p.info.level, tile, lat, lon, pixel, kThumbSide, p.info.hasStretch ? p.info.lo : 0,
                             p.info.hasStretch ? p.info.hi : 0, t) ||
      !t.center)
    return false;
  // palette grise de l'échogramme sur 255 niveaux ; 0 (sans donnée) : bleu-gris sombre
  uint8_t rgb[256 * 3];
  for (int k = 0; k < 256; ++k) rgb[3 * k] = rgb[3 * k + 1] = rgb[3 * k + 2] = static_cast<uint8_t>(k);
  rgb[0] = 38;
  rgb[1] = 50;
  rgb[2] = 56;
  if (!util::EncodePngIndexed(kThumbSide, kThumbSide, t.px.data(), rgb, 256, png)) return false;
  for (int k = 0; k < 4; ++k) bbox[k] = t.bbox[k];
  filled = t.filled;
  return true;
}

bool LoadContactSet(const std::string& dir, ContactSet& set, std::string& err) {
  set = ContactSet();
  set.dir = dir;
  set.name = util::U8Path(dir).filename().u8string();
  const std::string path = FileOf(dir);
  if (util::FileSize(path) < 0) return true;
  std::string text, e;
  Json j;
  const auto bad = [&](const std::string& what) {
    err = Format(Tr("contacts illisibles : {0} ({1})"), {path, what});
    return false;
  };
  if (!util::ReadWholeFile(path, text)) return bad(Tr("lecture impossible"));
  if (!Json::Parse(text, j, e)) return bad(e);
  if (j["format"].str() != kFormat || std::atoi(j["version"].str().c_str()) != kMajor)
    return bad(j["format"].str() + " " + j["version"].str());
  set.session = j["session"].str();
  if (set.session.empty()) return bad("session");
  set.product = ContactsProductId(set.session);
  set.seq = static_cast<int64_t>(j["seq"].integer());
  set.sent = static_cast<int64_t>(j["sent"].integer());
  for (const Json& x : j["contacts"].items()) {
    // mêmes contrôles que le message : lu par le même décodeur (vignette à part)
    StoredContact s;
    c2::Contacts one;
    c2::Contact& c = s.c;
    c.id = x["id"].str();
    c.t = static_cast<int64_t>(x["t"].integer());
    c.lat = Real(x["lat"]);
    c.lon = Real(x["lon"]);
    c.kind = x["kind"].str();
    c.label = x["label"].str();
    c.note = x["note"].str();
    c.lengthM = Real(x["length_m"]);
    c.widthM = Real(x["width_m"]);
    c.heightM = Real(x["height_m"]);
    c.recipe = x["recipe"].str();
    c.simulated = x["simulated"].boolean();
    for (const Json& p : x["outline"].items())  // contrôlé par le décodeur du message, comme le reste
      c.outline.push_back({{p.items().size() == 2 ? p.items()[0].num() : 1e9, p.items().size() == 2 ? p.items()[1].num() : 1e9}});
    one.session = set.session;
    one.product = set.product;
    one.contacts.push_back(c);
    Json msg;
    c2::Contacts back;
    if (!Json::Parse(c2::Encode(one), msg, e) || !c2::Decode(msg, back, e)) return bad(e);
    s.seq = static_cast<int64_t>(x["seq"].integer());
    s.log = x["log"].str();
    s.file = x["file"].str();
    s.channel = static_cast<int>(x["channel"].integer(-1));
    s.chan = static_cast<int>(x["chan"].integer(-1));
    s.tLogUs = static_cast<int64_t>(x["t_log_us"].integer());
    s.slantM = x["slant_m"].num();
    s.altitudeM = Real(x["altitude_m"]);
    s.shadowStartM = Real(x["shadow_start_m"]);
    s.shadowEndM = Real(x["shadow_end_m"]);
    s.logPosition = x["log_position"].boolean();
    s.mosaic = x["mosaic"].str();
    for (const Json& p : x["outline_img"].items())
      if (p.items().size() == 2) s.outlineImg.push_back({{p.items()[0].num(), p.items()[1].num()}});
    if (s.outlineImg.size() != c.outline.size()) return bad(Tr("contour invalide"));
    s.pointLat = x.has("point_lat") ? Real(x["point_lat"]) : c.lat;
    s.pointLon = x.has("point_lon") ? Real(x["point_lon"]) : c.lon;
    const Json& b = x["thumb_bbox"];
    if (b.size() == 4 && util::ReadWholeFile(ThumbOf(dir, c.id), s.thumb) && c2::CheckThumb(s.thumb, e)) {
      for (size_t k = 0; k < 4; ++k) s.c.thumbBox[k] = b.items()[k].num();
    } else {
      s.thumb.clear();  // vignette absente ou abîmée : contact gardé sans elle
    }
    set.contacts.push_back(std::move(s));
  }
  for (const auto& kv : j["deleted"].members()) set.deleted[kv.first] = static_cast<int64_t>(kv.second.integer());
  return true;
}

bool SaveContactSet(const ContactSet& set, std::string& err) {
  std::error_code ec;
  fs::create_directories(Folder(set.dir), ec);
  JsonWriter w;
  w.beginObject().key("format").value(kFormat).key("version").value(kVersion).key("session").value(set.session);
  w.key("seq").value(set.seq).key("sent").value(set.sent).key("contacts").beginArray();
  for (const auto& s : set.contacts) {
    const c2::Contact& c = s.c;
    w.beginObject().key("id").value(c.id).key("seq").value(s.seq).key("t").value(c.t);
    w.key("lat").value(c.lat).key("lon").value(c.lon).key("kind").value(c.kind).key("label").value(c.label);
    w.key("note").value(c.note).key("length_m").value(c.lengthM).key("width_m").value(c.widthM);
    w.key("height_m").value(c.heightM).key("recipe").value(c.recipe).key("simulated").value(c.simulated);
    w.key("log").value(s.log).key("file").value(s.file).key("channel").value(s.channel).key("chan").value(s.chan);
    w.key("t_log_us").value(s.tLogUs).key("slant_m").value(s.slantM).key("altitude_m").value(s.altitudeM);
    w.key("shadow_start_m").value(s.shadowStartM).key("shadow_end_m").value(s.shadowEndM);
    w.key("log_position").value(s.logPosition).key("mosaic").value(s.mosaic);
    w.key("point_lat").value(s.pointLat).key("point_lon").value(s.pointLon);
    if (!c.outline.empty()) {
      w.key("outline").beginArray();
      for (const auto& p : c.outline) w.beginArray().value(p[0]).value(p[1]).endArray();
      w.endArray().key("outline_img").beginArray();
      for (const auto& p : s.outlineImg) w.beginArray().value(static_cast<int64_t>(p[0])).value(p[1]).endArray();
      w.endArray();
    }
    if (!s.thumb.empty()) {
      w.key("thumb_bbox").beginArray();
      for (double v : c.thumbBox) w.value(v);
      w.endArray();
    }
    w.endObject();
  }
  w.endArray().key("deleted").beginObject();
  for (const auto& kv : set.deleted) w.key(kv.first).value(kv.second);
  w.endObject().endObject();
  return util::WriteFileReplace(FileOf(set.dir), w.str() + "\n", err);
}

// ------------------------------------------------------------------------------------------------ toutes les sessions

ContactSetPtr ContactBook::load(const std::string& dir, std::string& err) {
  auto s = std::make_shared<ContactSet>();
  if (!LoadContactSet(dir, *s, err)) {
    bad_[dir] = err;
    sets_.erase(dir);
    return nullptr;
  }
  bad_.erase(dir);
  if (s->session.empty()) return nullptr;  // pas de contact
  sets_[dir] = s;
  return s;
}

void ContactBook::setPlaces(const std::string& dataDir, const std::string& currentDir,
                            std::vector<std::string>* notes) {
  std::lock_guard<std::mutex> lk(m);
  const std::string cur = currentDir.empty() ? std::string() : util::U8Path(currentDir).u8string();
  std::vector<std::string> dirs;
  std::error_code ec;
  if (dataDir != data_) {
    sets_.clear();
    bad_.clear();
    if (!dataDir.empty())
      for (fs::directory_iterator it(util::U8Path(dataDir), ec), end; !ec && it != end; it.increment(ec))
        dirs.push_back(it->path().u8string());
    if (!cur.empty()) dirs.push_back(cur);
  } else if (cur != current_ && !cur.empty() && !sets_.count(cur)) {
    dirs.push_back(cur);
  }
  data_ = dataDir;
  current_ = cur;
  for (const auto& d : dirs) {
    std::string e;
    if (!sets_.count(d) && !load(d, e) && !e.empty() && notes) notes->push_back(e);
  }
}

ContactSetPtr ContactBook::find(const std::string& dir) const {
  std::lock_guard<std::mutex> lk(m);
  auto it = sets_.find(util::U8Path(dir).u8string());
  return it == sets_.end() ? nullptr : it->second;
}

ContactSetPtr ContactBook::findByName(const std::string& name) const {
  std::lock_guard<std::mutex> lk(m);
  for (const auto& kv : sets_)
    if (kv.second->name == name) return kv.second;
  return nullptr;
}

std::vector<ContactSetPtr> ContactBook::served() const {
  std::lock_guard<std::mutex> lk(m);
  std::vector<ContactSetPtr> out;
  for (const auto& kv : sets_)
    if (kv.first == current_ || touched_.count(kv.first) || kv.second->sent < kv.second->seq) out.push_back(kv.second);
  return out;
}

bool ContactBook::store(std::shared_ptr<ContactSet> s, std::string& err) {
  std::string e;
  if (!SaveContactSet(*s, e)) {
    err = Format(Tr("écriture impossible de {0} : {1}"), {FileOf(s->dir), e});
    return false;
  }
  touched_[s->dir] = true;
  sets_[s->dir] = std::move(s);
  return true;
}

bool ContactBook::put(const std::string& dirIn, const std::string& session, StoredContact& s, std::string& err) {
  std::lock_guard<std::mutex> lk(m);
  const std::string dir = util::U8Path(dirIn).u8string();
  if (bad_.count(dir)) {
    err = bad_[dir];
    return false;
  }
  auto it = sets_.find(dir);
  auto n = std::make_shared<ContactSet>();
  if (it != sets_.end()) {
    *n = *it->second;
  } else {
    n->dir = dir;
    n->name = util::U8Path(dir).filename().u8string();
    n->session = session;
    n->product = ContactsProductId(session);
  }
  StoredContact* at = nullptr;
  for (auto& x : n->contacts)
    if (!s.c.id.empty() && x.c.id == s.c.id) at = &x;
  if (!s.c.id.empty() && !at) {
    err = Tr("contact inconnu (supprimé sur un autre appareil ?)");
    return false;
  }
  if (s.c.id.empty()) s.c.id = util::Uuid::Random().str();
  if (s.c.label.empty()) {  // « Contact N » : premier numéro au-dessus de ceux déjà pris
    int num = 1;
    for (int k = 1; k <= static_cast<int>(n->contacts.size()) + 1; ++k)
      for (const auto& x : n->contacts)
        if (x.c.id != s.c.id && x.c.label == Format(Tr("Contact {0}"), {std::to_string(k)})) num = std::max(num, k + 1);
    s.c.label = Format(Tr("Contact {0}"), {std::to_string(num)});
  }
  s.seq = ++n->seq;
  if (at) *at = s;
  else n->contacts.push_back(s);
  if (!s.thumb.empty()) {
    std::error_code ec;
    fs::create_directories(Folder(dir), ec);
    std::string e;
    if (!util::WriteFileReplace(ThumbOf(dir, s.c.id), s.thumb, e)) {
      err = Format(Tr("écriture impossible de {0} : {1}"), {ThumbOf(dir, s.c.id), e});
      return false;
    }
  }
  return store(std::move(n), err);
}

bool ContactBook::remove(const std::string& dirIn, const std::string& id, std::string& err) {
  std::lock_guard<std::mutex> lk(m);
  const std::string dir = util::U8Path(dirIn).u8string();
  auto it = sets_.find(dir);
  auto n = std::make_shared<ContactSet>();
  if (it != sets_.end()) *n = *it->second;
  const auto at = std::find_if(n->contacts.begin(), n->contacts.end(), [&](const StoredContact& x) { return x.c.id == id; });
  if (at == n->contacts.end()) {
    err = Tr("contact inconnu (supprimé sur un autre appareil ?)");
    return false;
  }
  n->contacts.erase(at);
  n->deleted[id] = ++n->seq;
  if (!store(std::move(n), err)) return false;
  std::error_code ec;
  fs::remove(util::U8Path(ThumbOf(dir, id)), ec);  // vignette du contact supprimé
  return true;
}

bool ContactBook::setThumb(const std::string& dirIn, const std::string& id, const std::string& png, const double bbox[4],
                           std::string& err) {
  const std::string dir = util::U8Path(dirIn).u8string();
  std::lock_guard<std::mutex> lk(m);
  auto it = sets_.find(dir);
  if (it == sets_.end()) return false;
  auto n = std::make_shared<ContactSet>(*it->second);
  for (auto& x : n->contacts)
    if (x.c.id == id) {
      x.thumb = png;
      for (int k = 0; k < 4; ++k) x.c.thumbBox[k] = bbox[k];
      x.seq = ++n->seq;
      std::string e;
      if (!util::WriteFileReplace(ThumbOf(dir, id), png, e)) {
        err = Format(Tr("écriture impossible de {0} : {1}"), {ThumbOf(dir, id), e});
        return false;
      }
      return store(std::move(n), err);
    }
  return false;
}

void ContactBook::markSent(const std::map<std::string, int64_t>& sent) {
  std::lock_guard<std::mutex> lk(m);
  for (auto& kv : sets_) {
    auto s = sent.find(kv.second->product);
    if (s == sent.end() || s->second <= kv.second->sent) continue;
    auto n = std::make_shared<ContactSet>(*kv.second);
    n->sent = std::min(s->second, n->seq);
    if (n->sent <= kv.second->sent) continue;
    std::string e;
    if (SaveContactSet(*n, e)) {
      touched_[kv.first] = true;  // reste servie aux autres clients jusqu'à l'arrêt
      kv.second = n;
    }
  }
}

}  // namespace hb::service
