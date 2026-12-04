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

#include "bathycore/util/JsonWriter.h"

#include <cmath>
#include <cstdlib>

namespace bathycore::c2 {

using util::Json;
using util::JsonWriter;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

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
    w.endObject().endObject();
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
  w.key("products").beginArray().endArray();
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
  const Json& jr = j["journal"];
  if (jr.isObject()) {
    m.hasJournal = true;
    m.journalName = jr["name"].str();
    m.journalRecords = static_cast<uint64_t>(Int64(jr["records"], 0));
  }
  if (m.session.empty()) {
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
  return true;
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
