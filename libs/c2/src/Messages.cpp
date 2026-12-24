// OpenBathy - libs/c2 : messages du contrat C2 (protocole 2.0, docs/contrat-C2.md § 4)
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

#include "bathycore/c2/Messages.h"

#include "bathycore/geo/WebMerc.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Png.h"
#include "bathycore/util/Uuid.h"
#include "bathycore/util/Zlib.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>

namespace bathycore::c2 {

using util::Json;
using util::JsonWriter;

namespace {


// Arrondi d'écriture à `scale` (1e3 : mm) : la précision des mesures, sans chiffres inutiles dans le texte (division
// par une puissance de 10 exacte : le double le plus proche du décimal, écrit court par JsonWriter)
double Round(double v, double scale) { return std::isfinite(v) ? std::round(v * scale) / scale : v; }

void Head(JsonWriter& w, const char* type) {
  w.beginObject().key("type").value(type).key("proto").value(kProto);
}

void IntColumn(JsonWriter& w, const char* name, const std::vector<int>& v) {
  if (v.empty()) return;
  w.key(name).beginArray();
  for (int x : v) {
    if (x < 0)
      w.null();
    else
      w.value(x);
  }
  w.endArray();
}

void RealColumn(JsonWriter& w, const char* name, const std::vector<double>& v, double scale) {
  if (v.empty()) return;
  w.key(name).beginArray();
  for (double x : v) w.value(Round(x, scale));  // non fini : null
  w.endArray();
}

void StrOrNull(JsonWriter& w, const char* name, const std::string& s) {
  w.key(name);
  if (s.empty())
    w.null();
  else
    w.value(s);
}

// ---- lecture

bool IsInt(const Json& j) { return j.type() == Json::Number && std::floor(j.num()) == j.num(); }

// Colonne d'entiers ; null → -1 si `nullOk`
bool ReadInts(const Json& j, const char* name, std::vector<int>& out, bool nullOk, std::string& err) {
  out.clear();
  if (!j.isArray()) {
    err = std::string("colonne « ") + name + " » : tableau attendu";
    return false;
  }
  out.reserve(j.size());
  for (const Json& x : j.items()) {
    if (x.isNull() && nullOk) {
      out.push_back(-1);
    } else if (IsInt(x) && x.num() >= 0 && x.num() <= 2147483647.0) {
      out.push_back(static_cast<int>(x.num()));
    } else {
      err = std::string("colonne « ") + name + " » : valeur invalide";
      return false;
    }
  }
  return true;
}

bool ReadReals(const Json& j, const char* name, std::vector<double>& out, bool nullOk, std::string& err) {
  out.clear();
  if (!j.isArray()) {
    err = std::string("colonne « ") + name + " » : tableau attendu";
    return false;
  }
  out.reserve(j.size());
  for (const Json& x : j.items()) {
    if (x.isNull() && nullOk) {
      out.push_back(kNaN);
    } else if (x.type() == Json::Number && std::isfinite(x.num())) {
      out.push_back(x.num());
    } else {
      err = std::string("colonne « ") + name + " » : valeur invalide";
      return false;
    }
  }
  return true;
}

int64_t Int64(const Json& j, int64_t def) { return IsInt(j) ? static_cast<int64_t>(j.num()) : def; }
int IntOr(const Json& j, int def) { return IsInt(j) ? static_cast<int>(j.num()) : def; }

// Emprise [ouest, sud, est, nord] ; false si absente ou invalide
bool ReadBox(const Json& j, double box[4]) {
  if (!j.isArray() || j.size() != 4) return false;
  size_t k = 0;
  for (const Json& x : j.items()) {
    if (x.type() != Json::Number || !std::isfinite(x.num())) return false;
    box[k++] = x.num();
  }
  return box[0] <= box[2] && box[1] <= box[3];
}

// Réel facultatif : nombre fini, sinon NaN (null ou absent) ; false si présent et ni nombre ni null
bool OptReal(const Json& j, double& v) {
  v = kNaN;
  if (j.type() == Json::Number) {
    if (!std::isfinite(j.num())) return false;
    v = j.num();
    return true;
  }
  return j.isNull();
}

void WriteBox(JsonWriter& w, const char* name, const double box[4]) {
  w.key(name).beginArray();
  for (int k = 0; k < 4; ++k) w.value(Round(box[k], 1e8));
  w.endArray();
}

}  // namespace

// ============================================================ écriture

std::string Encode(const Hello& m) {
  JsonWriter w;
  Head(w, "hello");
  w.key("from").value(m.from).key("version").value(m.version).key("client").value(m.client);
  w.key("subscribe").beginArray();
  for (const auto& s : m.subscribe) w.value(s);
  w.endArray();
  if (m.hasResume) {
    w.key("resume").beginObject().key("session").value(m.resumeSession).key("soundings").beginObject();
    for (const auto& kv : m.resumeSoundings) w.key(std::to_string(kv.first)).value(kv.second);
    w.endObject();
    if (!m.resumeTiles.empty()) {
      w.key("tiles").beginObject();
      for (const auto& kv : m.resumeTiles) w.key(kv.first).value(kv.second);
      w.endObject();
    }
    if (!m.resumeContacts.empty()) {
      w.key("contacts").beginObject();
      for (const auto& kv : m.resumeContacts) w.key(kv.first).value(kv.second);
      w.endObject();
    }
    w.endObject();
  }
  w.endObject();
  return w.str();
}

std::string Encode(const Status& m) {
  JsonWriter w;
  Head(w, "status");
  w.key("hb_version").value(m.hbVersion).key("host").value(m.host).key("session").value(m.session);
  w.key("state").value(m.state).key("simulated").value(m.simulated);
  w.key("sources").beginArray();
  for (const auto& s : m.sources)
    w.beginObject().key("sensor").value(s.sensor).key("name").value(s.name).key("simulated").value(s.simulated)
        .endObject();
  w.endArray();
  w.key("gnss").beginArray();
  for (const auto& g : m.gnss) {
    w.beginObject().key("sensor").value(g.sensor).key("fix");
    if (g.fix < 0) w.null(); else w.value(g.fix);
    w.key("valid").value(g.valid).key("sats_used");
    if (g.satsUsed < 0) w.null(); else w.value(g.satsUsed);
    w.key("hdop").value(Round(g.hdop, 100.0)).key("dr_since");
    if (g.drSince < 0) w.null(); else w.value(g.drSince);
    w.endObject();
  }
  w.endArray();
  w.key("streams").beginArray();
  for (const auto& s : m.streams) {
    w.beginObject().key("id").value(s.id).key("kind").value(s.kind).key("sensor").value(s.sensor);
    w.key("zref").value(s.zref).key("rate_hz").value(Round(s.rateHz, 100.0)).key("simulated").value(s.simulated);
    if (s.chan >= 0) w.key("chan").value(s.chan);
    if (s.fkhz >= 0) w.key("f_khz").value(s.fkhz);
    w.key("order_refused").value(s.orderRefused).endObject();
  }
  w.endArray();
  w.key("products").beginArray();
  for (const auto& p : m.products) {
    w.beginObject().key("id").value(p.id).key("kind").value(p.kind);
    if (p.chan >= 0) w.key("chan").value(p.chan);
    if (p.fkhz >= 0) w.key("f_khz").value(p.fkhz);
    if (!p.unit.empty()) w.key("unit").value(p.unit);
    if (std::isfinite(p.pixelM)) w.key("pixel_m").value(Round(p.pixelM, 1e4));
    if (p.level >= 0) w.key("level").value(p.level);
    w.key("simulated").value(p.simulated);
    if (!p.rev.empty()) w.key("rev").value(p.rev);
    if (!p.log.empty()) w.key("log").value(p.log);
    if (p.t0 >= 0) w.key("t0").value(p.t0);
    if (p.t1 >= 0) w.key("t1").value(p.t1);
    if (p.hasBbox) WriteBox(w, "bbox", p.bbox);
    if (p.hasGrid) {  // valeurs exactes (17 chiffres) : géométrie de l'import d'un GeoTIFF dans BathyView
      w.key("grid").beginObject().key("lon_west").value(p.lonWest).key("lat_north").value(p.latNorth);
      w.key("d_lon").value(p.dLon).key("d_lat").value(p.dLat).key("width").value(p.width);
      w.key("height").value(p.height).endObject();
    }
    if (p.hasStretch) w.key("stretch").beginArray().value(p.lo).value(p.hi).endArray();
    if (p.kind == "classes") {
      w.key("classes").beginArray();
      for (const auto& c : p.classes) {
        w.beginObject().key("n").value(c.n).key("name").value(c.name);
        if (std::isfinite(c.levelDb)) w.key("level_db").value(Round(c.levelDb, 100.0));
        w.key("area_m2").value(c.areaM2).endObject();
      }
      w.endArray().key("undetermined").value(Round(p.undetermined, 1e4));
      if (!p.device.empty()) w.key("device").value(p.device);
    }
    if (p.kind != "contacts") {
      w.key("tiles").value(p.tiles).key("seq").value(p.seq).key("final").value(p.isFinal);
    } else {
      w.key("seq").value(p.seq);
      if (!p.session.empty()) w.key("session").value(p.session);
    }
    w.endObject();
  }
  w.endArray();
  if (m.hasNav) {
    const auto src = [&w](const char* k, const StatusNavSource& x) {
      w.key(k);
      if (x.sentence.empty()) {
        w.null();
        return;
      }
      w.beginObject().key("sensor").value(x.sensor).key("sentence").value(x.sentence);
      if (!x.variant.empty()) w.key("variant").value(x.variant);
      w.key("rate_hz").value(Round(x.rateHz, 100.0)).endObject();
    };
    w.key("nav").beginObject();
    src("heading", m.nav.heading);
    src("attitude", m.nav.attitude);
    src("heave", m.nav.heave);
    w.key("pashr_variant_missing").value(m.nav.pashrVariantMissing).endObject();
  }
  if (m.hasJournal)
    w.key("journal").beginObject().key("name").value(m.journalName).key("records").value(m.journalRecords)
        .endObject();
  w.endObject();
  return w.str();
}

std::string Encode(const Soundings& m) {
  JsonWriter w;
  Head(w, "soundings");
  w.key("session").value(m.session).key("stream").value(m.stream).key("seq").value(m.seq);
  w.key("zref").value(m.zref);
  StrOrNull(w, "datum", m.datum);
  w.key("simulated").value(m.simulated);
  if (m.replay) w.key("replay").value(true);
  if (m.req >= 0) w.key("req").value(m.req);
  w.key("t0").value(m.t0);
  w.key("dt").beginArray();
  for (int64_t d : m.dt) w.value(d);
  w.endArray();
  RealColumn(w, "lat", m.lat, 1e8);  // ≈ 1 mm
  RealColumn(w, "lon", m.lon, 1e8);
  RealColumn(w, "z", m.z, 1e3);
  IntColumn(w, "q", m.q);
  IntColumn(w, "fix", m.fix);
  RealColumn(w, "tvu", m.tvu, 1e3);
  RealColumn(w, "thu", m.thu, 1e3);
  RealColumn(w, "bi", m.bi, 1e2);
  RealColumn(w, "e1", m.e1, 1e4);
  RealColumn(w, "e2", m.e2, 1e4);
  IntColumn(w, "chan", m.chan);
  IntColumn(w, "f_khz", m.fkhz);
  w.endObject();
  return w.str();
}

std::string Encode(const Journal& m) {
  JsonWriter w;
  Head(w, "journal");
  w.key("session").value(m.session).key("name").value(m.name).key("records").value(m.records).endObject();
  return w.str();
}

std::string Encode(const SessionEnd& m) {
  JsonWriter w;
  Head(w, "session_end");
  w.key("session").value(m.session).key("records").value(m.records).key("recipe").value(m.recipe).endObject();
  return w.str();
}

std::string Encode(const Tiles& m) {
  JsonWriter w;
  Head(w, "tiles");
  w.key("session").value(m.session).key("product").value(m.product).key("seq").value(m.seq);
  w.key("kind").value(m.kind).key("level").value(m.level);
  w.key("tiles").beginArray();
  for (const auto& t : m.tiles)
    w.beginObject().key("x").value(t.x).key("y").value(t.y).key("bin").value(t.bin).endObject();
  w.endArray();
  if (m.hasBbox) WriteBox(w, "bbox", m.bbox);
  w.key("final").value(m.isFinal).key("simulated").value(m.simulated);
  if (m.replay) w.key("replay").value(true);
  if (m.req >= 0) w.key("req").value(m.req);
  w.endObject();
  return w.str();
}

std::string Encode(const Contacts& m) {
  JsonWriter w;
  Head(w, "contacts");
  w.key("session").value(m.session).key("product").value(m.product).key("seq").value(m.seq);
  w.key("op").value(m.remove ? "delete" : "upsert").key("contacts").beginArray();
  for (const Contact& c : m.contacts) {
    w.beginObject().key("id").value(c.id);
    if (!m.remove) {
      w.key("t").value(c.t).key("lat").value(Round(c.lat, 1e9)).key("lon").value(Round(c.lon, 1e9));
      w.key("kind").value(c.kind).key("label").value(c.label).key("note").value(c.note);
      w.key("size_m").beginArray();
      for (double v : {c.lengthM, c.widthM, c.heightM}) w.value(Round(v, 1e2));  // non fini : null
      w.endArray();
      w.key("origin").value(c.origin).key("state").value(c.state).key("confidence").value(Round(c.confidence, 1e3));
      if (!c.recipe.empty()) w.key("recipe").value(c.recipe);
      if (c.thumbBin > 0) {
        w.key("thumb").beginObject().key("bin").value(c.thumbBin);
        WriteBox(w, "bbox", c.thumbBox);
        w.endObject();
      }
      if (c.outline.size() >= kMinOutlinePoints) {
        w.key("outline").beginArray();
        for (const auto& p : c.outline) w.beginArray().value(Round(p[0], 1e9)).value(Round(p[1], 1e9)).endArray();
        w.endArray();
      }
      w.key("simulated").value(c.simulated);
    }
    w.endObject();
  }
  w.endArray();
  if (m.replay) w.key("replay").value(true);
  if (m.req >= 0) w.key("req").value(m.req);
  w.endObject();
  return w.str();
}

std::string Encode(const Fetch& m) {
  JsonWriter w;
  Head(w, "fetch");
  w.key("session").value(m.session).key("req").value(m.req);
  if (m.hasSoundings) {
    w.key("soundings").beginObject().key("stream").value(m.stream);
    if (m.fromSeq >= 0)
      w.key("from_seq").value(m.fromSeq);
    else
      w.key("from_t").value(m.fromT < 0 ? 0 : m.fromT);
    w.endObject();
  }
  if (m.hasTiles) {
    w.key("tiles").beginObject().key("product").value(m.tilesProduct);
    if (m.tilesHasBbox) WriteBox(w, "bbox", m.tilesBbox);
    w.endObject();
  }
  if (m.hasContacts) w.key("contacts").beginObject().key("product").value(m.contactsProduct).endObject();
  w.endObject();
  return w.str();
}

std::string Encode(const FetchEnd& m) {
  JsonWriter w;
  Head(w, "fetch_end");
  w.key("req").value(m.req).endObject();
  return w.str();
}

std::string Encode(const Error& m) {
  JsonWriter w;
  Head(w, "error");
  w.key("code").value(m.code).key("message").value(m.message);
  if (m.req >= 0) w.key("req").value(m.req);
  if (!m.reason.empty()) w.key("reason").value(m.reason);
  w.endObject();
  return w.str();
}

namespace {
void RealOrNull(JsonWriter& w, const char* name, double v, double scale) {
  w.key(name).value(Round(v, scale));  // non fini : null
}
}  // namespace

void WriteCursorFields(JsonWriter& w, const Cursor& m) {
  w.key("session").value(m.session).key("log").value(m.log);
  if (!m.file.empty()) w.key("file").value(m.file);
  w.key("channel").value(m.channel).key("chan").value(m.chan).key("ping").value(m.ping);
  w.key("t_log_us").value(m.tLogUs).key("t_gnss_us");
  if (m.tGnssUs >= 0) w.value(m.tGnssUs);
  else w.null();
  w.key("alignment").value(m.alignment);
  w.key("position").beginObject().key("source").value(m.positionSource);
  RealOrNull(w, "lat", m.hasPosition() ? m.lat : kNaN, 1e9);  // 1e-9° : 0,1 mm
  RealOrNull(w, "lon", m.hasPosition() ? m.lon : kNaN, 1e9);
  w.key("transducer").value(m.transducer).endObject();
  RealOrNull(w, "depth_m", m.depthM, 1e3);
  RealOrNull(w, "pick_m", m.pickM, 1e3);
  RealOrNull(w, "f_khz", m.fKHz, 1e3);
  RealOrNull(w, "upper_m", m.upperM, 1e3);
  RealOrNull(w, "lower_m", m.lowerM, 1e3);
  w.key("samples").value(m.samples);
  if (m.hasSimulated) w.key("simulated").value(m.simulated);
  if (std::isfinite(m.distanceM)) w.key("distance_m").value(Round(m.distanceM, 1e2));
}

std::string Encode(const Cursor& m) {
  JsonWriter w;
  Head(w, "cursor");
  if (m.req >= 0) w.key("req").value(m.req);
  if (m.clear) {
    w.key("clear").value(true).endObject();
    return w.str();
  }
  if (!m.origin.empty()) w.key("origin").value(m.origin);
  WriteCursorFields(w, m);
  w.endObject();
  return w.str();
}

std::string Encode(const CursorAt& m) {
  JsonWriter w;
  Head(w, "cursor_at");
  w.key("req").value(m.req).key("lat").value(Round(m.lat, 1e9)).key("lon").value(Round(m.lon, 1e9));
  w.key("radius_m").value(Round(m.radiusM, 1e2));
  if (!m.session.empty()) w.key("session").value(m.session);
  w.endObject();
  return w.str();
}

std::string Encode(const ContactAt& m) {
  JsonWriter w;
  Head(w, "contact_at");
  w.key("req").value(m.req).key("lat").value(Round(m.lat, 1e9)).key("lon").value(Round(m.lon, 1e9));
  if (!m.session.empty()) w.key("session").value(m.session);
  w.endObject();
  return w.str();
}

std::string Encode(const ContactAtOk& m) {
  JsonWriter w;
  Head(w, "contact_at_ok");
  w.key("req").value(m.req).key("id").value(m.id).key("pages").value(m.pages).key("passes").value(m.passes);
  w.endObject();
  return w.str();
}

// ============================================================ lecture

bool ParseEnvelope(const std::string& text, Json& root, std::string& type, bool& majorOk, std::string& err) {
  majorOk = false;
  if (!Json::Parse(text, root, err)) return false;
  if (!root.isObject() || root["type"].type() != Json::String) {
    err = "message sans « type »";
    return false;
  }
  type = root["type"].str();
  const std::string proto = root["proto"].str();
  // « majeure.mineure » ; un message sans proto (fetch_end de la v0.5 : exemple sans proto) est lu comme 2.x
  if (proto.empty()) {
    majorOk = true;
  } else {
    char* end = nullptr;
    const long major = std::strtol(proto.c_str(), &end, 10);
    majorOk = end != proto.c_str() && major == kProtoMajor;
  }
  return true;
}

bool Decode(const Json& j, Hello& m, std::string& err) {
  m = Hello();
  m.from = j["from"].str();
  m.version = j["version"].str();
  m.client = j["client"].str();
  for (const Json& s : j["subscribe"].items())
    if (s.type() == Json::String) m.subscribe.push_back(s.str());
  const Json& r = j["resume"];
  if (r.isObject()) {
    m.hasResume = true;
    m.resumeSession = r["session"].str();
    for (const auto& kv : r["soundings"].members()) {
      char* end = nullptr;
      const long id = std::strtol(kv.first.c_str(), &end, 10);
      if (end == kv.first.c_str() || *end || id < 0 || id > model::kStreamMax || !IsInt(kv.second)) {
        err = "hello : resume.soundings invalide";
        return false;
      }
      m.resumeSoundings[static_cast<int>(id)] = static_cast<int64_t>(kv.second.num());
    }
    for (const auto& kv : r["tiles"].members()) {
      if (kv.first.empty() || !IsInt(kv.second) || kv.second.num() < 0) {
        err = "hello : resume.tiles invalide";
        return false;
      }
      m.resumeTiles[kv.first] = static_cast<int64_t>(kv.second.num());
    }
    for (const auto& kv : r["contacts"].members()) {
      if (kv.first.empty() || !IsInt(kv.second) || kv.second.num() < 0) {
        err = "hello : resume.contacts invalide";
        return false;
      }
      m.resumeContacts[kv.first] = static_cast<int64_t>(kv.second.num());
    }
  }
  return true;
}

bool Decode(const Json& j, Status& m, std::string& err) {
  m = Status();
  m.hbVersion = j["hb_version"].str();
  m.host = j["host"].str();
  m.session = j["session"].str();
  m.state = j["state"].str("idle");
  m.simulated = j["simulated"].boolean();
  for (const Json& s : j["sources"].items())
    m.sources.push_back({IntOr(s["sensor"], 0), s["name"].str(), s["simulated"].boolean()});
  for (const Json& g : j["gnss"].items()) {
    StatusGnss x;
    x.sensor = IntOr(g["sensor"], 0);
    x.fix = IntOr(g["fix"], -1);
    x.valid = g["valid"].boolean();
    x.satsUsed = IntOr(g["sats_used"], -1);
    x.hdop = g["hdop"].type() == Json::Number ? g["hdop"].num() : kNaN;
    x.drSince = Int64(g["dr_since"], -1);
    m.gnss.push_back(x);
  }
  for (const Json& s : j["streams"].items()) {
    StatusStream x;
    x.id = IntOr(s["id"], 0);
    x.kind = s["kind"].str("soundings");
    x.sensor = s["sensor"].str();
    x.zref = s["zref"].str();
    x.rateHz = s["rate_hz"].num(0);
    x.simulated = s["simulated"].boolean();
    x.chan = IntOr(s["chan"], -1);
    x.fkhz = IntOr(s["f_khz"], -1);
    x.orderRefused = static_cast<uint64_t>(Int64(s["order_refused"], 0));
    m.streams.push_back(x);
  }
  const Json& jn = j["nav"];
  if (jn.isObject()) {
    m.hasNav = true;
    const auto src = [](const Json& x, StatusNavSource& o) {
      if (!x.isObject()) return;
      o.sensor = IntOr(x["sensor"], 0);
      o.sentence = x["sentence"].str();
      o.variant = x["variant"].str();
      o.rateHz = x["rate_hz"].num(0);
    };
    src(jn["heading"], m.nav.heading);
    src(jn["attitude"], m.nav.attitude);
    src(jn["heave"], m.nav.heave);
    m.nav.pashrVariantMissing = jn["pashr_variant_missing"].boolean();
  }
  for (const Json& p : j["products"].items()) {
    StatusProduct x;
    x.id = p["id"].str();
    if (x.id.empty()) continue;
    x.kind = p["kind"].str("mosaic");
    x.simulated = p["simulated"].boolean();
    x.chan = IntOr(p["chan"], -1);
    x.fkhz = IntOr(p["f_khz"], -1);
    x.unit = p["unit"].str();
    if (p["pixel_m"].type() == Json::Number) x.pixelM = p["pixel_m"].num();
    x.level = IntOr(p["level"], -1);
    x.rev = p["rev"].str();
    x.log = p["log"].str();
    x.t0 = Int64(p["t0"], -1);
    x.t1 = Int64(p["t1"], -1);
    x.hasBbox = ReadBox(p["bbox"], x.bbox);
    const Json& g = p["grid"];
    if (g.isObject() && g["d_lon"].num(0) > 0 && g["d_lat"].num(0) > 0 && IsInt(g["width"]) && IsInt(g["height"]) &&
        g["width"].num() > 0 && g["height"].num() > 0) {
      x.hasGrid = true;
      x.lonWest = g["lon_west"].num();
      x.latNorth = g["lat_north"].num();
      x.dLon = g["d_lon"].num();
      x.dLat = g["d_lat"].num();
      x.width = static_cast<int>(g["width"].num());
      x.height = static_cast<int>(g["height"].num());
    }
    const Json& st = p["stretch"];
    if (st.isArray() && st.size() == 2 && st.items()[0].type() == Json::Number &&
        st.items()[1].type() == Json::Number) {
      x.hasStretch = true;
      x.lo = st.items()[0].num();
      x.hi = st.items()[1].num();
    }
    x.tiles = Int64(p["tiles"], 0);
    x.seq = Int64(p["seq"], 0);
    x.isFinal = p["final"].boolean();
    for (const Json& c : p["classes"].items()) {
      SeabedClassInfo k;
      k.n = IntOr(c["n"], 0);
      if (k.n < 1 || k.n > 254) continue;
      k.name = c["name"].str();
      if (c["level_db"].type() == Json::Number) k.levelDb = c["level_db"].num();
      k.areaM2 = c["area_m2"].num(0);
      x.classes.push_back(k);
    }
    x.undetermined = p["undetermined"].num(0);
    x.device = p["device"].str();
    x.session = p["session"].str();
    m.products.push_back(x);
  }
  const Json& jr = j["journal"];
  if (jr.isObject()) {
    m.hasJournal = true;
    m.journalName = jr["name"].str();
    m.journalRecords = static_cast<uint64_t>(Int64(jr["records"], 0));
  }
  // sans session : seulement un service au repos qui n'a encore rien enregistré (interface de commande § 4 ; T16 :
  // le curseur de l'échogramme sert aussi sans enregistrement)
  if (m.session.empty() && m.state != "idle") {
    err = "status sans session";
    return false;
  }
  return true;
}

bool Decode(const Json& j, Soundings& m, std::string& err) {
  m = Soundings();
  m.session = j["session"].str();
  m.stream = IntOr(j["stream"], -1);
  m.seq = Int64(j["seq"], -1);
  m.zref = j["zref"].str();
  m.datum = j["datum"].str();
  m.simulated = j["simulated"].boolean();
  m.replay = j["replay"].boolean();
  m.req = Int64(j["req"], -1);
  m.t0 = Int64(j["t0"], -1);
  if (m.zref != "surface" && m.zref != "datum") {
    err = "lot de sondes sans zref : ignoré (§ 3)";
    return false;
  }
  if (m.session.empty() || m.stream < 0 || m.stream > model::kStreamMax || m.seq < 0 || m.t0 < 0) {
    err = "lot de sondes : session, stream, seq ou t0 invalide";
    return false;
  }
  const Json& jdt = j["dt"];
  if (!jdt.isArray()) {
    err = "lot de sondes sans dt";
    return false;
  }
  m.dt.reserve(jdt.size());
  for (const Json& x : jdt.items()) {
    if (!IsInt(x) || x.num() < 0) {
      err = "colonne « dt » : valeur invalide";
      return false;
    }
    const int64_t d = static_cast<int64_t>(x.num());
    if (!m.dt.empty() && d < m.dt.back()) {
      err = "colonne « dt » décroissante (ordre G5)";
      return false;
    }
    m.dt.push_back(d);
  }
  if (!ReadReals(j["lat"], "lat", m.lat, false, err) || !ReadReals(j["lon"], "lon", m.lon, false, err) ||
      !ReadReals(j["z"], "z", m.z, false, err) || !ReadInts(j["q"], "q", m.q, false, err))
    return false;
  const size_t n = m.z.size();
  if (m.dt.size() != n || m.lat.size() != n || m.lon.size() != n || m.q.size() != n) {
    err = "lot de sondes : colonnes de longueurs différentes";
    return false;
  }
  struct OptI {
    const char* name;
    std::vector<int>* v;
  } oi[] = {{"fix", &m.fix}, {"chan", &m.chan}, {"f_khz", &m.fkhz}};
  for (const auto& o : oi) {
    if (!j.has(o.name)) continue;
    if (!ReadInts(j[o.name], o.name, *o.v, true, err)) return false;
    if (o.v->size() != n) {
      err = std::string("lot de sondes : colonne « ") + o.name + " » de longueur différente";
      return false;
    }
  }
  struct OptR {
    const char* name;
    std::vector<double>* v;
  } orr[] = {{"tvu", &m.tvu}, {"thu", &m.thu}, {"bi", &m.bi}, {"e1", &m.e1}, {"e2", &m.e2}};
  for (const auto& o : orr) {
    if (!j.has(o.name)) continue;
    if (!ReadReals(j[o.name], o.name, *o.v, true, err)) return false;
    if (o.v->size() != n) {
      err = std::string("lot de sondes : colonne « ") + o.name + " » de longueur différente";
      return false;
    }
  }
  for (int q : m.q)
    if (q > 3) {
      err = "colonne « q » : état inconnu";
      return false;
    }
  return true;
}

bool Decode(const Json& j, Journal& m, std::string&) {
  m = Journal();
  m.session = j["session"].str();
  m.name = j["name"].str();
  m.records = static_cast<uint64_t>(Int64(j["records"], 0));
  return true;
}

bool Decode(const Json& j, SessionEnd& m, std::string&) {
  m = SessionEnd();
  m.session = j["session"].str();
  m.recipe = j["recipe"].str();
  m.records = static_cast<uint64_t>(Int64(j["records"], 0));
  return true;
}

bool Decode(const Json& j, Tiles& m, std::string& err) {
  m = Tiles();
  m.session = j["session"].str();
  m.product = j["product"].str();
  m.seq = Int64(j["seq"], -1);
  m.kind = j["kind"].str("mosaic");
  m.level = IntOr(j["level"], -1);
  m.isFinal = j["final"].boolean();
  m.simulated = j["simulated"].boolean();
  m.replay = j["replay"].boolean();
  m.req = Int64(j["req"], -1);
  if (m.session.empty() || m.product.empty() || m.seq < 0 || m.level < 0 || m.level > 30) {
    err = "tiles : session, product, seq ou level invalide";
    return false;
  }
  if (j.has("bbox")) {
    if (!ReadBox(j["bbox"], m.bbox)) {
      err = "tiles : bbox invalide";
      return false;
    }
    m.hasBbox = true;
  }
  const Json& jt = j["tiles"];
  if (!jt.isArray()) {
    err = "tiles : liste des tuiles absente";
    return false;
  }
  const double n = std::ldexp(1.0, m.level);
  for (const Json& t : jt.items()) {
    TileRef r;
    if (!IsInt(t["x"]) || !IsInt(t["y"]) || !IsInt(t["bin"]) || t["x"].num() < 0 || t["y"].num() < 0 ||
        t["x"].num() >= n || t["y"].num() >= n) {
      err = "tiles : tuile invalide";
      return false;
    }
    r.x = static_cast<int64_t>(t["x"].num());
    r.y = static_cast<int64_t>(t["y"].num());
    r.bin = static_cast<int>(t["bin"].num());
    if (r.bin != static_cast<int>(m.tiles.size()) + 1) {  // un binaire par tuile, dans l'ordre (§ 4.3)
      err = "tiles : numéros des binaires joints hors d'ordre";
      return false;
    }
    m.tiles.push_back(r);
  }
  return true;
}

bool Decode(const Json& j, Contacts& m, std::string& err) {
  m = Contacts();
  m.session = j["session"].str();
  m.product = j["product"].str();
  m.seq = Int64(j["seq"], -1);
  m.replay = j["replay"].boolean();
  m.req = Int64(j["req"], -1);
  const std::string op = j["op"].str();
  const auto bad = [&](const char* what) {
    err = std::string("contacts : ") + what;
    return false;
  };
  if (m.session.empty() || m.product.empty() || m.seq < 0) return bad("session, product ou seq invalide");
  if (op != "upsert" && op != "delete") return bad("op inconnue");
  m.remove = op == "delete";
  const Json& jc = j["contacts"];
  if (!jc.isArray() || jc.size() > kMaxContactsPerMessage) return bad("liste des contacts absente ou trop longue");
  std::set<std::string> ids;
  int bins = 0;
  for (const Json& x : jc.items()) {
    Contact c;
    util::Uuid u;
    c.id = x["id"].str();
    if (!util::Uuid::Parse(c.id, u) || !ids.insert(c.id).second) return bad("identifiant invalide ou répété");
    if (m.remove) {
      m.contacts.push_back(c);
      continue;
    }
    if (!IsInt(x["t"]) || x["t"].num() < 0 || x["t"].num() > 9e15) return bad("heure invalide");
    c.t = Int64(x["t"], 0);
    if (!OptReal(x["lat"], c.lat) || !OptReal(x["lon"], c.lon) || !(std::fabs(c.lat) <= 90) ||
        !(std::fabs(c.lon) <= 180))
      return bad("position invalide");
    c.kind = x["kind"].str();
    if (c.kind != "wreck" && c.kind != "rock" && c.kind != "structure") c.kind = "other";  // type inconnu : « autre »
    c.label = x["label"].str();
    c.note = x["note"].str();
    if (c.label.size() > kMaxLabelBytes || c.note.size() > kMaxNoteBytes) return bad("nom ou note trop long");
    const Json& s = x["size_m"];
    if (!s.isNull()) {
      if (!s.isArray() || s.size() != 3) return bad("size_m invalide");
      double* v[3] = {&c.lengthM, &c.widthM, &c.heightM};
      for (size_t k = 0; k < 3; ++k)
        if (!OptReal(s.items()[k], *v[k]) || (std::isfinite(*v[k]) && (*v[k] < 0 || *v[k] > 1e5)))
          return bad("size_m invalide");
    }
    c.origin = x["origin"].str("operator");
    c.state = x["state"].str("proposed");
    if (c.state != "proposed" && c.state != "validated" && c.state != "rejected") return bad("état inconnu");
    if (!OptReal(x["confidence"], c.confidence) || c.confidence < 0 || c.confidence > 1)
      return bad("confidence invalide");
    c.recipe = x["recipe"].str();
    c.simulated = x["simulated"].boolean();
    const Json& t = x["thumb"];
    if (t.isObject()) {
      if (!IsInt(t["bin"]) || t["bin"].num() != bins + 1) return bad("numéros des binaires joints hors d'ordre");
      if (!ReadBox(t["bbox"], c.thumbBox)) return bad("emprise de la vignette invalide");
      c.thumbBin = ++bins;
    }
    const Json& o = x["outline"];  // contour (v0.25) : facultatif
    if (!o.isNull()) {
      if (!o.isArray() || o.size() < kMinOutlinePoints || o.size() > kMaxOutlinePoints) return bad("contour invalide");
      for (const Json& p : o.items()) {
        std::array<double, 2> v{{0, 0}};
        if (!p.isArray() || p.size() != 2 || !OptReal(p.items()[0], v[0]) || !OptReal(p.items()[1], v[1]) ||
            !(std::fabs(v[0]) <= 90) || !(std::fabs(v[1]) <= 180))
          return bad("contour invalide");
        c.outline.push_back(v);
      }
    }
    m.contacts.push_back(std::move(c));
  }
  return true;
}

bool Decode(const Json& j, Fetch& m, std::string& err) {
  m = Fetch();
  m.session = j["session"].str();
  m.req = Int64(j["req"], -1);
  if (m.req < 0) {
    err = "fetch sans req";
    return false;
  }
  const Json& s = j["soundings"];
  if (s.isObject()) {
    m.hasSoundings = true;
    m.stream = IntOr(s["stream"], -1);
    m.fromSeq = Int64(s["from_seq"], -1);
    m.fromT = Int64(s["from_t"], -1);
    if (m.stream < 0 || m.stream > model::kStreamMax || (m.fromSeq < 0 && m.fromT < 0)) {
      err = "fetch : soundings invalide (stream, from_seq ou from_t)";
      return false;
    }
  }
  const Json& t = j["tiles"];
  if (t.isObject()) {
    m.hasTiles = true;
    m.tilesProduct = t["product"].str();
    if (m.tilesProduct.empty()) {
      err = "fetch : tiles sans product";
      return false;
    }
    if (t.has("bbox")) {
      if (!ReadBox(t["bbox"], m.tilesBbox)) {
        err = "fetch : tiles.bbox invalide";
        return false;
      }
      m.tilesHasBbox = true;
    }
  }
  const Json& c = j["contacts"];
  if (c.isObject()) {
    m.hasContacts = true;
    m.contactsProduct = c["product"].str();
    if (m.contactsProduct.empty()) {
      err = "fetch : contacts sans product";
      return false;
    }
  }
  return true;
}

bool Decode(const Json& j, FetchEnd& m, std::string&) {
  m.req = Int64(j["req"], -1);
  return true;
}

bool Decode(const Json& j, Error& m, std::string&) {
  m.code = j["code"].str();
  m.message = j["message"].str();
  m.req = Int64(j["req"], -1);
  m.reason = j["reason"].str();
  return true;
}

bool Decode(const Json& j, Cursor& m, std::string& err) {
  m = Cursor();
  m.req = Int64(j["req"], -1);
  if (j["clear"].boolean()) {
    m.clear = true;
    return true;
  }
  m.origin = j["origin"].str();
  m.session = j["session"].str();
  m.log = j["log"].str();
  m.file = j["file"].str();
  // ping −1 : pas de numéro de trame (ping d'un sonar en direct, v0.22)
  if (m.session.empty() || m.log.empty() || !IsInt(j["ping"]) || j["ping"].num() < -1 || !IsInt(j["t_log_us"])) {
    err = "cursor : session, journal, ping et heure attendus";
    return false;
  }
  m.ping = Int64(j["ping"], -1);
  m.tLogUs = Int64(j["t_log_us"], 0);
  m.tGnssUs = IsInt(j["t_gnss_us"]) ? Int64(j["t_gnss_us"], -1) : -1;
  m.channel = IntOr(j["channel"], -1);
  m.chan = IntOr(j["chan"], -1);
  m.alignment = j["alignment"].str();
  const Json& p = j["position"];
  m.positionSource = p["source"].str().empty() ? std::string("none") : p["source"].str();
  m.transducer = p["transducer"].boolean();
  double lat = kNaN, lon = kNaN;
  if (!OptReal(p["lat"], lat) || !OptReal(p["lon"], lon) || std::isfinite(lat) != std::isfinite(lon) ||
      (std::isfinite(lat) && (std::fabs(lat) > 90 || std::fabs(lon) > 180))) {
    err = "cursor : position invalide";
    return false;
  }
  m.lat = lat;
  m.lon = lon;
  if (!OptReal(j["depth_m"], m.depthM) || !OptReal(j["pick_m"], m.pickM) || !OptReal(j["f_khz"], m.fKHz) ||
      !OptReal(j["upper_m"], m.upperM) || !OptReal(j["lower_m"], m.lowerM) ||
      !OptReal(j["distance_m"], m.distanceM)) {
    err = "cursor : valeur invalide";
    return false;
  }
  m.samples = IntOr(j["samples"], -1);
  m.hasSimulated = j["simulated"].type() == Json::Bool;
  m.simulated = j["simulated"].boolean();
  return true;
}

bool Decode(const Json& j, CursorAt& m, std::string& err) {
  m = CursorAt();
  m.req = Int64(j["req"], 0);
  const Json &la = j["lat"], &lo = j["lon"], &r = j["radius_m"];
  if (la.type() != Json::Number || lo.type() != Json::Number || r.type() != Json::Number ||
      !std::isfinite(la.num()) || !std::isfinite(lo.num()) || !std::isfinite(r.num()) || std::fabs(la.num()) > 90 ||
      std::fabs(lo.num()) > 180 || r.num() < kCursorRadiusMin || r.num() > kCursorRadiusMax) {
    err = "cursor_at : position ou rayon invalide";
    return false;
  }
  m.lat = la.num();
  m.lon = lo.num();
  m.radiusM = r.num();
  m.session = j["session"].str();
  return true;
}

bool Decode(const Json& j, ContactAt& m, std::string& err) {
  m = ContactAt();
  m.req = Int64(j["req"], 0);
  const Json &la = j["lat"], &lo = j["lon"];
  if (la.type() != Json::Number || lo.type() != Json::Number || !std::isfinite(la.num()) || !std::isfinite(lo.num()) ||
      std::fabs(la.num()) > 90 || std::fabs(lo.num()) > 180) {
    err = "contact_at : position invalide";
    return false;
  }
  m.lat = la.num();
  m.lon = lo.num();
  m.session = j["session"].str();
  return true;
}

bool Decode(const Json& j, ContactAtOk& m, std::string& err) {
  m = ContactAtOk();
  m.req = Int64(j["req"], -1);
  m.id = j["id"].str();
  m.pages = IntOr(j["pages"], -1);
  m.passes = IntOr(j["passes"], 0);
  bool ok = !m.id.empty() && m.id.size() <= 64 && m.pages >= 0;
  for (const char c : m.id) ok = ok && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-');
  if (!ok) err = "contact_at_ok : champs invalides";
  return ok;
}

// ============================================================ binaires joints

std::string EncodeBinary(uint32_t bin, const std::string& payload) {
  std::string b;
  b.reserve(kBinHeader + payload.size());
  const uint32_t size = static_cast<uint32_t>(payload.size());
  for (uint32_t v : {bin, size})
    for (int k = 0; k < 4; ++k) b.push_back(static_cast<char>((v >> (8 * k)) & 0xFF));
  b += payload;
  return b;
}

bool DecodeBinary(const std::string& msg, uint32_t& bin, std::string& payload, std::string& err) {
  if (msg.size() < kBinHeader) {
    err = "message binaire incomplet";
    return false;
  }
  const auto u32 = [&](size_t p) {
    return uint32_t(uint8_t(msg[p])) | uint32_t(uint8_t(msg[p + 1])) << 8 | uint32_t(uint8_t(msg[p + 2])) << 16 |
           uint32_t(uint8_t(msg[p + 3])) << 24;
  };
  bin = u32(0);
  const uint32_t size = u32(4);
  if (static_cast<uint64_t>(size) != msg.size() - kBinHeader) {
    err = "message binaire : taille annoncée différente de la taille reçue";
    return false;
  }
  payload.assign(msg, kBinHeader, std::string::npos);
  return true;
}

bool CompressTile(const uint8_t* px, std::string& out, int level) {
  std::vector<uint8_t> z;
  if (!util::ZlibCompress(px, kTileBytes, level, z)) return false;
  out.assign(reinterpret_cast<const char*>(z.data()), z.size());
  return true;
}

bool InflateTile(const std::string& payload, std::vector<uint8_t>& px) {
  px.assign(kTileBytes, 0);
  return util::ZlibUncompress(reinterpret_cast<const uint8_t*>(payload.data()), payload.size(), px.data(),
                              kTileBytes);
}

bool CheckThumb(const std::string& png, std::string& err) {
  if (png.size() > kMaxThumbBytes) {
    err = "vignette trop grosse";
    return false;
  }
  int w = 0, h = 0;
  std::vector<uint8_t> px, rgb;
  return util::DecodePngIndexed(png, kMaxThumbSide, w, h, px, rgb, err);
}

bool TileInBox(int z, int64_t x, int64_t y, const double box[4]) {
  double w = 0, e = 0, s = 0, n = 0;
  geo::TileBounds(z, static_cast<int>(x), static_cast<int>(y), w, e, s, n);
  return e >= box[0] && w <= box[2] && n >= box[1] && s <= box[3];
}

// ============================================================ modèle de sonde

void ToSoundings(const Soundings& m, std::vector<model::Sounding>& out) {
  const size_t n = m.size();
  out.resize(n);
  for (size_t i = 0; i < n; ++i) {
    model::Sounding& s = out[i];
    s = model::Sounding();
    s.t_us = m.t0 + m.dt[i];
    s.lat = m.lat[i];
    s.lon = m.lon[i];
    s.z = static_cast<float>(m.z[i]);
    s.state = static_cast<model::SoundingState>(m.q[i] & 3);
    s.simulated = m.simulated;
    s.replay = m.replay;
    s.stream = static_cast<uint16_t>(m.stream);
    if (!m.fix.empty() && m.fix[i] >= 0 && m.fix[i] <= model::kFixMax) s.fix = static_cast<uint8_t>(m.fix[i]);
    s.deadReckoning = s.fix == 6;
    if (!m.tvu.empty()) s.tvu = static_cast<float>(m.tvu[i]);
    if (!m.thu.empty()) s.thu = static_cast<float>(m.thu[i]);
    if (!m.bi.empty()) s.bi = static_cast<float>(m.bi[i]);
    if (!m.e1.empty()) s.e1 = static_cast<float>(m.e1[i]);
    if (!m.e2.empty()) s.e2 = static_cast<float>(m.e2[i]);
    if (!m.chan.empty() && m.chan[i] >= 0 && m.chan[i] < 255) s.chan = static_cast<uint8_t>(m.chan[i]);
    if (!m.fkhz.empty() && m.fkhz[i] > 0 && m.fkhz[i] <= 65535) s.f_khz = static_cast<uint16_t>(m.fkhz[i]);
  }
}

void FromSoundings(const model::Sounding* s, size_t n, uint32_t fieldMask, Soundings& m) {
  m.dt.clear(); m.lat.clear(); m.lon.clear(); m.z.clear(); m.q.clear();
  m.fix.clear(); m.tvu.clear(); m.thu.clear(); m.bi.clear(); m.e1.clear(); m.e2.clear(); m.chan.clear(); m.fkhz.clear();
  if (n == 0) return;
  m.t0 = s[0].t_us;
  m.stream = s[0].stream;
  bool sim = false;
  for (size_t i = 0; i < n; ++i) {
    const model::Sounding& x = s[i];
    sim = sim || x.simulated;
    m.dt.push_back(x.t_us - m.t0);
    m.lat.push_back(x.lat);
    m.lon.push_back(x.lon);
    m.z.push_back(static_cast<double>(x.z));
    m.q.push_back(static_cast<int>(x.state));
    if (fieldMask & model::mask::kFix) m.fix.push_back(x.fix == model::kFixUnknown ? -1 : x.fix);
    if (fieldMask & model::mask::kTvu) m.tvu.push_back(static_cast<double>(x.tvu));
    if (fieldMask & model::mask::kThu) m.thu.push_back(static_cast<double>(x.thu));
    if (fieldMask & model::mask::kBi) m.bi.push_back(static_cast<double>(x.bi));
    if (fieldMask & model::mask::kE1) m.e1.push_back(static_cast<double>(x.e1));
    if (fieldMask & model::mask::kE2) m.e2.push_back(static_cast<double>(x.e2));
    if (fieldMask & model::mask::kChan) m.chan.push_back(x.chan == model::kChanUnknown ? -1 : x.chan);
    if (fieldMask & model::mask::kFkhz) m.fkhz.push_back(x.f_khz == model::kFkhzUnknown ? -1 : x.f_khz);
  }
  m.simulated = m.simulated || sim;
}

}  // namespace bathycore::c2
