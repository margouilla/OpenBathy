// OpenBathy - HydroBridge : fichier de configuration du service (hydrobridge.json)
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

#include "app/Config.h"

#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <set>

namespace hb::app {

using bathycore::util::Format;
using bathycore::util::Json;
using bathycore::util::JsonWriter;
using bathycore::util::Tr;

namespace {

std::string Num(double v) {
  JsonWriter w;
  w.value(v);
  return w.str();
}

// Lecture d'un objet : membres connus, types, erreurs avec le chemin de la clé (« connections[0].port »)
class Reader {
 public:
  Reader(const Json& j, std::string path, std::vector<std::string>& errors)
      : j_(j), path_(std::move(path)), errors_(errors) {}

  bool object() {
    if (j_.isObject()) return true;
    error(Tr("{0} : objet attendu"));
    return false;
  }
  // Clés inconnues : une erreur chacune
  void only(std::initializer_list<const char*> keys) {
    const std::set<std::string> k(keys.begin(), keys.end());
    for (const auto& kv : j_.members())
      if (!k.count(kv.first)) errors_.push_back(Format(Tr("clé inconnue : {0}"), {sub(kv.first)}));
  }
  void str(const char* k, std::string& v) {
    if (!j_.has(k)) return;
    if (j_[k].type() != Json::String) {
      errors_.push_back(Format(Tr("{0} : texte attendu"), {sub(k)}));
      return;
    }
    v = j_[k].str();
  }
  void boolean(const char* k, bool& v) {
    if (!j_.has(k)) return;
    if (j_[k].type() != Json::Bool) {
      errors_.push_back(Format(Tr("{0} : true ou false attendu"), {sub(k)}));
      return;
    }
    v = j_[k].boolean();
  }
  void number(const char* k, double& v, double lo, double hi) {
    if (!j_.has(k)) return;
    const Json& x = j_[k];
    if (x.type() != Json::Number || !std::isfinite(x.num())) {
      errors_.push_back(Format(Tr("{0} : nombre attendu"), {sub(k)}));
      return;
    }
    if (x.num() < lo || x.num() > hi) {
      errors_.push_back(Format(Tr("{0} : {1} hors limites ({2} à {3})"), {sub(k), Num(x.num()), Num(lo), Num(hi)}));
      return;
    }
    v = x.num();
  }
  void integer(const char* k, int& v, int lo, int hi) {
    double d = v;
    const size_t before = errors_.size();
    number(k, d, lo, hi);
    if (errors_.size() != before || !j_.has(k)) return;
    if (d != std::floor(d)) {
      errors_.push_back(Format(Tr("{0} : nombre entier attendu"), {sub(k)}));
      return;
    }
    v = static_cast<int>(d);
  }
  const Json& at(const char* k) const { return j_[k]; }
  bool has(const char* k) const { return j_.has(k); }
  std::string sub(const std::string& k) const { return path_.empty() ? k : path_ + "." + k; }
  void error(const char* tpl) { errors_.push_back(Format(tpl, {path_.empty() ? std::string("configuration") : path_})); }

 private:
  const Json& j_;
  std::string path_;
  std::vector<std::string>& errors_;
};

bool NameOk(const std::string& n) {
  if (n.empty() || n.size() > 64) return false;
  for (char c : n)
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
          c == '.'))
      return false;
  return true;
}

const char* KindText(io::ConnectionKind k) {
  switch (k) {
    case io::ConnectionKind::Serial: return "serial";
    case io::ConnectionKind::Tcp: return "tcp";
    case io::ConnectionKind::SignalK: return "signalk";
    case io::ConnectionKind::SocketCan: return "socketcan";
    case io::ConnectionKind::Udp: break;
  }
  return "udp";
}

const char* SelectText(io::ForwardSelect s) {
  switch (s) {
    case io::ForwardSelect::None: return "none";
    case io::ForwardSelect::Types: return "types";
    case io::ForwardSelect::All: break;
  }
  return "all";
}

}  // namespace

AppConfig DefaultConfig(const std::string& dataDir, const std::string& language) {
  AppConfig c;
  c.language = language;
  c.dataDir = dataDir;
  io::ConnectionConfig n;
  n.name = "nmea";
  n.kind = io::ConnectionKind::Udp;
  n.port = 10110;
  c.connections.push_back(n);
  return c;
}

namespace {

// Lecture sans les vérifications d'ensemble (CheckConfig)
// Section « csb » (T19h) : une clé absente garde sa valeur
void ReadCsbFields(const Json& j, CsbSettings& s, std::vector<std::string>& errors) {
  Reader x(j, "csb", errors);
  if (!x.object()) return;
  x.only({"organization", "email", "prefix", "vessel_type", "vessel_length_m", "sounder_make", "sounder_model",
          "vessel_name", "vessel_id"});
  x.str("organization", s.organization);
  x.str("email", s.email);
  x.str("prefix", s.prefix);
  x.str("vessel_type", s.vesselType);
  x.integer("vessel_length_m", s.vesselLengthM, 0, 500);
  x.str("sounder_make", s.sounderMake);
  x.str("sounder_model", s.sounderModel);
  x.str("vessel_name", s.vesselName);
  x.str("vessel_id", s.vesselId);
  NormalizeCsb(s);
}

bool ReadConfig(const Json& j, const AppConfig& base, AppConfig& out, std::vector<std::string>& errors) {
  const size_t before = errors.size();
  AppConfig c = base;
  Reader r(j, "", errors);
  if (!r.object()) return false;
  r.only({"format", "language", "data_dir", "record_at_start", "simulation", "network", "connections", "sounders",
          "displays", "attitude", "gnss", "tvu", "forward", "raw", "live", "csb"});
  if (r.has("format")) {  // obligatoire dans le fichier (ParseConfig), facultatif dans set_config
    std::string format;
    r.str("format", format);
    if (format != kConfigFormat)
      errors.push_back(Format(Tr("format : « {0} » attendu (trouvé : « {1} »)"), {kConfigFormat, format}));
  }
  r.str("language", c.language);
  r.str("data_dir", c.dataDir);
  r.boolean("record_at_start", c.recordAtStart);
  r.boolean("simulation", c.simulation);
  if (r.has("network")) {
    Reader n(r.at("network"), "network", errors);
    if (n.object()) {
      n.only({"address", "port"});
      n.str("address", c.netAddress);
      n.integer("port", c.netPort, 0, 65535);
    }
  }
  if (r.has("connections")) {
    const Json& a = r.at("connections");
    if (!a.isArray()) {
      errors.push_back(Format(Tr("{0} : liste attendue"), {"connections"}));
    } else {
      c.connections.clear();
      c.pashrVariant.clear();
      c.connectionLatencyS.clear();
      c.ignoredSources.clear();
      for (size_t i = 0; i < a.size(); ++i) {
        Reader x(a[i], "connections[" + std::to_string(i) + "]", errors);
        if (!x.object()) continue;
        x.only({"name", "kind", "format", "device", "baud", "address", "port", "silence_s", "retry_s", "pashr",
                "latency_s", "ignore", "interface", "token", "token_set"});
        io::ConnectionConfig cc;
        x.str("name", cc.name);
        if (x.has("format")) {  // A-VALIDER Q36 b ; défaut nmea0183
          std::string f;
          x.str("format", f);
          if (!io::ParseFormatName(f, cc.format))
            errors.push_back(Format(
                Tr("{0} : « nmea0183 », « yd_raw », « actisense_n2k_ascii », « actisense_ngt1 », « ping1d » ou « omniscan450 » attendu"),
                {x.sub("format")}));
        }
        std::string kind = "udp";
        x.str("kind", kind);
        if (kind == "signalk") {  // A-VALIDER Q42 a : format imposé, port 3000 par défaut
          cc.kind = io::ConnectionKind::SignalK;
          cc.port = 3000;
          if (x.has("format"))
            errors.push_back(Format(Tr("{0} : pas de format pour une connexion Signal K"), {x.sub("format")}));
          cc.format = io::ConnectionFormat::SignalK;
        }
        if (kind == "socketcan") {  // A-VALIDER Q43 c : format imposé, interface « can0 » par défaut
          cc.kind = io::ConnectionKind::SocketCan;
          cc.device = "can0";
          if (x.has("format"))
            errors.push_back(Format(Tr("{0} : pas de format pour une connexion SocketCAN"), {x.sub("format")}));
          cc.format = io::ConnectionFormat::SocketCan;
        }
        if (x.has("interface") && kind != "socketcan")
          errors.push_back(Format(Tr("{0} : réservé aux connexions SocketCAN"), {x.sub("interface")}));
        if (x.has("pashr") && !io::IsNmea0183(cc.format))
          errors.push_back(Format(Tr("{0} : variante de $PASHR réservée aux connexions NMEA 0183"), {x.sub("pashr")}));
        if (x.has("pashr")) {
          std::string v;
          x.str("pashr", v);
          if (process::PashrVariant(v)) c.pashrVariant[cc.name] = v;
          else errors.push_back(Format(Tr("{0} : « novatel », « sbg » ou « sbg_wassp » attendu"), {x.sub("pashr")}));
        }
        if (kind == "serial") cc.kind = io::ConnectionKind::Serial;
        else if (kind == "tcp") cc.kind = io::ConnectionKind::Tcp;
        else if (kind == "udp") cc.kind = io::ConnectionKind::Udp;
        else if (kind != "signalk" && kind != "socketcan")
          errors.push_back(
              Format(Tr("{0} : « serial », « udp », « tcp », « signalk » ou « socketcan » attendu"), {x.sub("kind")}));
        if (x.has("ignore")) {  // sources ignorées par la recette (A-VALIDER Q42 c bis 3)
          const Json& ig = x.at("ignore");
          bool ok = ig.isArray();
          std::vector<std::string> names;
          for (size_t k = 0; ok && k < ig.size(); ++k) {
            ok = ig[k].type() == Json::String && !ig[k].str().empty();
            if (ok) names.push_back(ig[k].str());
          }
          if (!ok) errors.push_back(Format(Tr("{0} : liste de noms de sources attendue"), {x.sub("ignore")}));
          else if (!names.empty()) c.ignoredSources[cc.name] = names;
        }
        if ((x.has("token") || x.has("token_set")) && kind != "signalk")
          errors.push_back(Format(Tr("{0} : réservé aux connexions Signal K"), {x.sub("token")}));
        if (kind == "socketcan") x.str("interface", cc.device);
        else x.str("device", cc.device);
        x.integer("baud", cc.baud, 1, 10000000);
        x.str("address", cc.address);
        x.integer("port", cc.port, 0, 65535);
        double silence = 5, retry = 2;
        x.number("silence_s", silence, 0.5, 3600);
        x.number("retry_s", retry, 0.5, 3600);
        cc.silenceNs = static_cast<int64_t>(std::llround(silence * 1e9));
        cc.retryNs = static_cast<int64_t>(std::llround(retry * 1e9));
        double latency = 0;
        x.number("latency_s", latency, 0, 5);  // A-VALIDER Q37 c
        if (latency > 0) c.connectionLatencyS[cc.name] = latency;
        // Jeton d'accès Signal K (A-VALIDER Q45 c) : écrit dans le fichier ; absent (réglages venus de la page, qui
        // ne le voit jamais) : celui de la même connexion (même nom, hôte et port) est gardé ; "" : effacé
        if (kind == "signalk") {
          if (x.has("token")) {
            x.str("token", cc.token);
          } else {
            for (const auto& b : base.connections)
              if (b.name == cc.name && b.kind == io::ConnectionKind::SignalK && b.address == cc.address &&
                  b.port == cc.port)
                cc.token = b.token;
          }
        }
        c.connections.push_back(cc);
      }
    }
  }
  if (r.has("sounders")) {
    const Json& a = r.at("sounders");
    if (!a.isArray()) {
      errors.push_back(Format(Tr("{0} : liste attendue"), {"sounders"}));
    } else {
      c.sounders.clear();
      for (size_t i = 0; i < a.size(); ++i) {
        Reader x(a[i], "sounders[" + std::to_string(i) + "]", errors);
        if (!x.object()) continue;
        x.only({"key", "transducer_depth_m", "offset_m", "latency_s", "tvu"});
        SounderSetting s;
        x.str("key", s.key);
        if (x.has("offset_m")) {
          const Json& o = x.at("offset_m");
          bool ok = o.isArray() && o.size() == 3;
          for (size_t k = 0; ok && k < 3; ++k) ok = o[k].type() == Json::Number && std::isfinite(o[k].num());
          if (!ok) {
            errors.push_back(Format(Tr("{0} : trois nombres attendus (avant, tribord, bas)"), {x.sub("offset_m")}));
          } else {
            for (size_t k = 0; k < 3; ++k) {
              const double v = o[k].num();
              if (v < -50 || v > 50)
                errors.push_back(Format(Tr("{0} : {1} hors limites ({2} à {3})"),
                                        {x.sub("offset_m"), Num(v), Num(-50), Num(50)}));
              else s.offsetM[k] = v;
            }
          }
        }
        x.number("latency_s", s.latencyS, 0, 5);  // A-VALIDER Q37 b
        if (x.has("tvu")) {  // A-VALIDER Q41 : fichier seulement
          Reader t(x.at("tvu"), x.sub("tvu"), errors);
          if (t.object()) {
            t.only({"a_m", "b", "draft_m"});
            s.hasTvu = true;
            s.tvu = {-1, -1, -1};  // valeur absente : celle de la section « tvu » (complétée plus bas)
            t.number("a_m", s.tvu.aM, 0, 5);
            t.number("b", s.tvu.b, 0, 0.1);
            t.number("draft_m", s.tvu.draftM, 0, 2);
          }
        }
        s.transducerDepthM = -1;
        x.number("transducer_depth_m", s.transducerDepthM, 0, 50);
        if (s.transducerDepthM < 0) {
          if (!x.has("transducer_depth_m"))
            errors.push_back(Format(Tr("{0} : valeur manquante"), {x.sub("transducer_depth_m")}));
          continue;
        }
        c.sounders.push_back(s);
      }
    }
  }
  if (r.has("displays")) {  // écrans (T14g, A-VALIDER Q48 b 2, Q51 i)
    const Json& a = r.at("displays");
    if (!a.isArray()) {
      errors.push_back(Format(Tr("{0} : liste attendue"), {"displays"}));
    } else {
      c.displays.clear();
      for (size_t i = 0; i < a.size(); ++i) {
        Reader x(a[i], "displays[" + std::to_string(i) + "]", errors);
        if (!x.object()) continue;
        x.only({"name", "sounder", "offset_m", "transducer_depth_m"});
        DisplaySetting d;
        x.str("name", d.name);
        x.str("sounder", d.sounder);
        if (x.has("offset_m") && !x.at("offset_m").isNull()) {
          const Json& o = x.at("offset_m");
          bool ok = o.isArray() && o.size() == 3;
          for (size_t k = 0; ok && k < 3; ++k) ok = o[k].type() == Json::Number && std::isfinite(o[k].num());
          if (!ok) {
            errors.push_back(Format(Tr("{0} : trois nombres attendus (avant, tribord, bas)"), {x.sub("offset_m")}));
          } else {
            d.hasOffset = true;
            for (size_t k = 0; k < 3; ++k) {
              const double v = o[k].num();
              if (v < -50 || v > 50)
                errors.push_back(Format(Tr("{0} : {1} hors limites ({2} à {3})"),
                                        {x.sub("offset_m"), Num(v), Num(-50), Num(50)}));
              else d.offsetM[k] = v;
            }
          }
        }
        if (x.has("transducer_depth_m") && !x.at("transducer_depth_m").isNull()) {
          d.transducerDepthM = -1;
          x.number("transducer_depth_m", d.transducerDepthM, 0, 50);
          d.hasDepth = d.transducerDepthM >= 0;
        }
        c.displays.push_back(d);
      }
    }
  }
  if (r.has("attitude")) {
    Reader x(r.at("attitude"), "attitude", errors);
    if (x.object()) {
      x.only({"heading", "attitude", "heave"});
      const auto mode = [&](const char* k, bool& v) {
        if (!x.has(k)) return;
        std::string m;
        x.str(k, m);
        if (m == "auto") v = true;
        else if (m == "none") v = false;
        else errors.push_back(Format(Tr("{0} : « auto » ou « none » attendu"), {x.sub(k)}));
      };
      mode("heading", c.useHeading);
      mode("attitude", c.useAttitude);
      mode("heave", c.useHeave);
    }
  }
  if (r.has("gnss")) {  // estime (A-VALIDER Q39 b : fichier seulement, pas sur la page)
    Reader x(r.at("gnss"), "gnss", errors);
    if (x.object()) {
      x.only({"dr_max_s", "k"});
      x.number("dr_max_s", c.drMaxS, 0, 60);
      x.number("k", c.drK, 0, 1);
    }
  }
  if (r.has("tvu")) {  // incertitude verticale (A-VALIDER Q41 : fichier seulement, pas sur la page)
    Reader x(r.at("tvu"), "tvu", errors);
    if (x.object()) {
      x.only({"a_m", "b", "draft_m", "heave_m", "heave_missing_m"});
      x.number("a_m", c.tvu.aM, 0, 5);
      x.number("b", c.tvu.b, 0, 0.1);
      x.number("draft_m", c.tvu.draftM, 0, 2);
      x.number("heave_m", c.tvuHeaveM, 0, 2);
      x.number("heave_missing_m", c.tvuHeaveMissingM, 0, 5);
    }
  }
  for (auto& s : c.sounders) {  // « tvu » d'un sondeur : valeurs absentes prises dans la section « tvu »
    if (!s.hasTvu) continue;
    if (s.tvu.aM < 0) s.tvu.aM = c.tvu.aM;
    if (s.tvu.b < 0) s.tvu.b = c.tvu.b;
    if (s.tvu.draftM < 0) s.tvu.draftM = c.tvu.draftM;
  }
  if (r.has("csb")) ReadCsbFields(r.at("csb"), c.csb, errors);  // T19h (A-VALIDER Q71 h)
  if (r.has("forward")) {
    Reader f(r.at("forward"), "forward", errors);
    if (f.object()) {
      f.only({"enabled", "address", "port", "bad_checksum", "hbsim", "filters"});
      f.boolean("enabled", c.forward.enabled);
      f.str("address", c.forward.address);
      f.integer("port", c.forward.port, 1, 65535);
      f.boolean("bad_checksum", c.forward.badChecksum);
      f.boolean("hbsim", c.forward.hbsim);
      if (f.has("filters")) {
        const Json& a = f.at("filters");
        if (!a.isArray()) {
          errors.push_back(Format(Tr("{0} : liste attendue"), {"forward.filters"}));
        } else {
          c.forward.filters.clear();
          for (size_t i = 0; i < a.size(); ++i) {
            Reader x(a[i], "forward.filters[" + std::to_string(i) + "]", errors);
            if (!x.object()) continue;
            x.only({"connection", "select", "types"});
            io::ForwardFilter ff;
            x.str("connection", ff.connection);
            std::string sel = "all";
            x.str("select", sel);
            if (sel == "all") ff.select = io::ForwardSelect::All;
            else if (sel == "none") ff.select = io::ForwardSelect::None;
            else if (sel == "types") ff.select = io::ForwardSelect::Types;
            else errors.push_back(Format(Tr("{0} : « all », « none » ou « types » attendu"), {x.sub("select")}));
            if (x.has("types")) {
              const Json& t = x.at("types");
              if (!t.isArray()) errors.push_back(Format(Tr("{0} : liste attendue"), {x.sub("types")}));
              for (const Json& e : t.items()) {
                if (e.type() != Json::String) {
                  errors.push_back(Format(Tr("{0} : texte attendu"), {x.sub("types")}));
                  break;
                }
                ff.types.push_back(e.str());
              }
            }
            c.forward.filters.push_back(ff);
          }
        }
      }
    }
  }
  if (r.has("raw")) {
    Reader x(r.at("raw"), "raw", errors);
    if (x.object()) {
      x.only({"file_minutes", "file_mb", "chunk_s", "clock_s"});
      x.number("file_minutes", c.fileMinutes, 1, 1440);
      x.number("file_mb", c.fileMb, 1, 100000);
      x.number("chunk_s", c.chunkS, 0.1, 10);
      x.number("clock_s", c.clockS, 1, 600);
    }
  }
  if (r.has("live")) {
    Reader x(r.at("live"), "live", errors);
    if (x.object()) {
      x.only({"batch_s"});
      x.number("batch_s", c.batchS, 0.2, 5);
    }
  }
  if (errors.size() != before) return false;
  out = c;
  return true;
}

}  // namespace

bool ConfigFromJson(const Json& j, const AppConfig& base, AppConfig& out, std::vector<std::string>& errors) {
  AppConfig c;
  if (!ReadConfig(j, base, c, errors)) return false;
  if (!CheckConfig(c, errors)) return false;
  out = c;
  return true;
}

bool RegistryConfig(const std::string& text, AppConfig& out, bool& isConfig, std::vector<std::string>& errors) {
  out = AppConfig();
  isConfig = false;
  Json j;
  std::string e;
  if (!Json::Parse(text, j, e)) {
    errors.push_back(Format(Tr("JSON illisible : {0}"), {e}));
    return false;
  }
  if (!j.isObject() || j["format"].str() != kConfigFormat) return true;  // registre d'une autre forme
  isConfig = true;
  return ReadConfig(j, AppConfig(), out, errors);
}

process::RecipeOptions RecipeFromConfig(const AppConfig& c) {
  process::RecipeOptions o;
  o.sessionSimulated = c.simulation;
  for (const auto& s : c.sounders) {
    o.transducerDepth[s.key] = s.transducerDepthM;
    if (s.offsetM[0] != 0 || s.offsetM[1] != 0 || s.offsetM[2] != 0) o.offset[s.key] = s.offsetM;
    if (s.latencyS > 0) o.sounderLatencyNs[s.key] = static_cast<int64_t>(std::llround(s.latencyS * 1e9));
    if (s.hasTvu) o.tvu[s.key] = s.tvu;
  }
  for (const auto& kv : c.ignoredSources) o.ignoredSources[kv.first].insert(kv.second.begin(), kv.second.end());
  o.tvuDefault = c.tvu;
  o.tvuHeaveM = c.tvuHeaveM;
  o.tvuHeaveMissingM = c.tvuHeaveMissingM;
  for (const auto& kv : c.connectionLatencyS)
    if (kv.second > 0) o.connectionLatencyNs[kv.first] = static_cast<int64_t>(std::llround(kv.second * 1e9));
  o.drMaxNs = static_cast<int64_t>(std::llround(c.drMaxS * 1e9));
  o.drK = c.drK;
  o.useHeading = c.useHeading;
  o.useAttitude = c.useAttitude;
  o.useHeave = c.useHeave;
  o.pashrVariant = c.pashrVariant;
  return o;
}

bool ParseConfig(const std::string& text, AppConfig& out, std::vector<std::string>& errors) {
  Json j;
  std::string e;
  if (!Json::Parse(text, j, e)) {
    errors.push_back(Format(Tr("JSON illisible : {0}"), {e}));
    return false;
  }
  if (!j.has("format")) {
    errors.push_back(Format(Tr("format : « {0} » attendu (trouvé : « {1} »)"), {kConfigFormat, ""}));
    return false;
  }
  return ConfigFromJson(j, AppConfig(), out, errors);
}

bool CheckConfig(const AppConfig& c, std::vector<std::string>& errors) {
  const size_t before = errors.size();
  if (c.language != "fr" && c.language != "en" && c.language != "ru")
    errors.push_back(Format(Tr("language : « fr », « en » ou « ru » attendu (trouvé : « {0} »)"), {c.language}));
  CheckCsb(c.csb, errors);
  if (c.dataDir.empty()) errors.push_back(Tr("data_dir : dossier des données manquant"));
  if (c.netPort < 0 || c.netPort > 65535)
    errors.push_back(Format(Tr("network.port : {0} hors limites (1 à 65535)"), {std::to_string(c.netPort)}));
  std::set<std::string> names;
  for (const auto& cc : c.connections) {
    if (!NameOk(cc.name)) {
      errors.push_back(Format(Tr("nom de connexion invalide « {0} » (lettres, chiffres, « _ », « - », « . »)"),
                              {cc.name}));
      continue;
    }
    if (!names.insert(cc.name).second)
      errors.push_back(Format(Tr("nom de connexion en double « {0} »"), {cc.name}));
    std::string e;
    if (!io::CheckConnectionConfig(cc, e)) errors.push_back(e);
  }
  // deux connexions sur le même port d'écoute UDP : la seconde ne pourrait pas s'ouvrir (accès exclusif)
  for (size_t i = 0; i < c.connections.size(); ++i)
    for (size_t k = 0; k < i; ++k) {
      const auto& a = c.connections[i];
      const auto& b = c.connections[k];
      if (a.kind == io::ConnectionKind::Udp && b.kind == io::ConnectionKind::Udp && a.port != 0 && a.port == b.port)
        errors.push_back(Format(Tr("connexions « {0} » et « {1} » : même port UDP {2}"),
                                {b.name, a.name, std::to_string(a.port)}));
      if (a.kind == io::ConnectionKind::Serial && b.kind == io::ConnectionKind::Serial && a.device == b.device)
        errors.push_back(Format(Tr("connexions « {0} » et « {1} » : même port série {2}"), {b.name, a.name, a.device}));
    }
  std::set<std::string> keys;
  for (const auto& s : c.sounders) {
    const std::string conn = s.key.substr(0, s.key.find('/'));
    if (!names.count(conn))
      errors.push_back(Format(Tr("sondeur « {0} » : connexion inconnue « {1} »"), {s.key, conn}));
    // NMEA 2000 (A-VALIDER Q36 c) : « <connexion>/<adresse source> », adresse écrite comme la recette la lit
    bool n2k = false;
    for (const auto& cc : c.connections)
      if (cc.name == conn) n2k = io::IsN2k(cc.format);
    if (n2k && s.key.size() > conn.size()) {
      const std::string a = s.key.substr(conn.size() + 1);
      const bool digits = !a.empty() && a.size() <= 3 && std::all_of(a.begin(), a.end(), [](char ch) {
        return ch >= '0' && ch <= '9';
      });
      if (!digits || std::to_string(std::stoi(a)) != a || std::stoi(a) > 251)
        errors.push_back(Format(Tr("sondeur « {0} » : adresse NMEA 2000 de 0 à 251 attendue après « {1}/ »"),
                                {s.key, conn}));
    }
    if (!keys.insert(s.key).second) errors.push_back(Format(Tr("sondeur en double « {0} »"), {s.key}));
  }
  std::set<std::string> displayNames;
  for (const auto& d : c.displays) {  // écrans (T14g)
    bool printable = !d.name.empty() && d.name.size() <= 40;
    for (char ch : d.name) printable = printable && static_cast<unsigned char>(ch) >= 0x20 && ch != 0x7f;
    if (!printable) {
      errors.push_back(Format(Tr("nom d'écran invalide « {0} » (1 à 40 caractères)"), {d.name}));
      continue;
    }
    if (!displayNames.insert(d.name).second) errors.push_back(Format(Tr("écran en double « {0} »"), {d.name}));
    if (!d.sounder.empty()) {
      const std::string conn = d.sounder.substr(0, d.sounder.find('/'));
      if (!names.count(conn))
        errors.push_back(Format(Tr("écran « {0} » : connexion inconnue « {1} »"), {d.name, conn}));
    }
  }
  if (errors.size() == before) {
    std::string e;
    if (!io::CheckForwardConfig(c.forward, c.connections, e)) errors.push_back(e);
  }
  return errors.size() == before;
}

bool ReadCsb(const Json& j, CsbSettings& s, std::vector<std::string>& errors) {
  const size_t before = errors.size();
  CsbSettings x = s;
  ReadCsbFields(j, x, errors);
  if (errors.size() == before) CheckCsb(x, errors);
  if (errors.size() != before) return false;
  s = x;
  return true;
}

void WriteCsb(JsonWriter& w, const CsbSettings& s) {
  w.beginObject().key("organization").value(s.organization).key("email").value(s.email).key("prefix").value(s.prefix);
  w.key("vessel_type").value(s.vesselType).key("vessel_length_m").value(s.vesselLengthM);
  w.key("sounder_make").value(s.sounderMake).key("sounder_model").value(s.sounderModel);
  w.key("vessel_name").value(s.vesselName).key("vessel_id").value(s.vesselId).endObject();
}

std::string ConfigToJson(const AppConfig& c, bool pretty, bool withDataDir, bool withLanguage, bool withToken,
                         bool withCsb) {
  JsonWriter w;
  w.beginObject().key("format").value(kConfigFormat);
  if (withLanguage) w.key("language").value(c.language);
  if (withDataDir) w.key("data_dir").value(c.dataDir);
  w.key("record_at_start").value(c.recordAtStart).key("simulation").value(c.simulation);
  w.key("network").beginObject().key("address").value(c.netAddress).key("port").value(c.netPort).endObject();
  w.key("connections").beginArray();
  for (const auto& cc : c.connections) {
    w.beginObject().key("name").value(cc.name).key("kind").value(KindText(cc.kind));
    if ((io::IsN2k(cc.format) && cc.kind != io::ConnectionKind::SocketCan) || io::IsPing(cc.format))
      w.key("format").value(io::FormatName(cc.format));
    if (cc.kind == io::ConnectionKind::Serial) w.key("device").value(cc.device).key("baud").value(cc.baud);
    else if (cc.kind == io::ConnectionKind::SocketCan) w.key("interface").value(cc.device);
    else w.key("address").value(cc.address).key("port").value(cc.port);
    w.key("silence_s").value(double(cc.silenceNs) * 1e-9).key("retry_s").value(double(cc.retryNs) * 1e-9);
    auto pv = c.pashrVariant.find(cc.name);
    if (pv != c.pashrVariant.end()) w.key("pashr").value(pv->second);
    auto lt = c.connectionLatencyS.find(cc.name);
    if (lt != c.connectionLatencyS.end() && lt->second > 0) w.key("latency_s").value(lt->second);
    auto ig = c.ignoredSources.find(cc.name);
    if (ig != c.ignoredSources.end() && !ig->second.empty()) {
      w.key("ignore").beginArray();
      for (const auto& n : ig->second) w.value(n);
      w.endArray();
    }
    if (!cc.token.empty()) {  // A-VALIDER Q45 c : le jeton seulement dans le fichier, ailleurs « jeton présent »
      if (withToken) w.key("token").value(cc.token);
      else w.key("token_set").value(true);
    }
    w.endObject();
  }
  w.endArray();
  w.key("sounders").beginArray();
  for (const auto& s : c.sounders) {
    w.beginObject().key("key").value(s.key).key("transducer_depth_m").value(s.transducerDepthM);
    w.key("offset_m").beginArray().value(s.offsetM[0]).value(s.offsetM[1]).value(s.offsetM[2]).endArray();
    if (s.latencyS > 0) w.key("latency_s").value(s.latencyS);
    if (s.hasTvu)
      w.key("tvu").beginObject().key("a_m").value(s.tvu.aM).key("b").value(s.tvu.b).key("draft_m")
          .value(s.tvu.draftM).endObject();
    w.endObject();
  }
  w.endArray();
  if (!c.displays.empty()) {  // écrans (T14g) : seulement s'il y en a (fichiers et registres d'avant inchangés)
    w.key("displays").beginArray();
    for (const auto& d : c.displays) {
      w.beginObject().key("name").value(d.name);
      if (!d.sounder.empty()) w.key("sounder").value(d.sounder);
      if (d.hasOffset)
        w.key("offset_m").beginArray().value(d.offsetM[0]).value(d.offsetM[1]).value(d.offsetM[2]).endArray();
      if (d.hasDepth) w.key("transducer_depth_m").value(d.transducerDepthM);
      w.endObject();
    }
    w.endArray();
  }
  w.key("attitude").beginObject().key("heading").value(c.useHeading ? "auto" : "none");
  w.key("attitude").value(c.useAttitude ? "auto" : "none").key("heave").value(c.useHeave ? "auto" : "none");
  w.endObject();
  w.key("gnss").beginObject().key("dr_max_s").value(c.drMaxS).key("k").value(c.drK).endObject();
  w.key("tvu").beginObject().key("a_m").value(c.tvu.aM).key("b").value(c.tvu.b).key("draft_m").value(c.tvu.draftM);
  w.key("heave_m").value(c.tvuHeaveM).key("heave_missing_m").value(c.tvuHeaveMissingM).endObject();
  const io::ForwardConfig& f = c.forward;
  w.key("forward").beginObject().key("enabled").value(f.enabled).key("address").value(f.address);
  w.key("port").value(f.port).key("bad_checksum").value(f.badChecksum).key("hbsim").value(f.hbsim);
  w.key("filters").beginArray();
  for (const auto& ff : f.filters) {
    w.beginObject().key("connection").value(ff.connection).key("select").value(SelectText(ff.select));
    if (ff.select == io::ForwardSelect::Types) {
      w.key("types").beginArray();
      for (const auto& t : ff.types) w.value(t);
      w.endArray();
    }
    w.endObject();
  }
  w.endArray().endObject();
  w.key("raw").beginObject().key("file_minutes").value(c.fileMinutes).key("file_mb").value(c.fileMb);
  w.key("chunk_s").value(c.chunkS).key("clock_s").value(c.clockS).endObject();
  w.key("live").beginObject().key("batch_s").value(c.batchS).endObject();
  if (withCsb) {
    w.key("csb");
    WriteCsb(w, c.csb);
  }
  w.endObject();
  return pretty ? PrettyJson(w.str()) : w.str();
}

std::string PrettyJson(const std::string& s) {
  std::string out;
  int depth = 0;
  bool inStr = false, esc = false;
  auto nl = [&] {
    out += '\n';
    out.append(static_cast<size_t>(depth) * 2, ' ');
  };
  for (size_t i = 0; i < s.size(); ++i) {
    const char ch = s[i];
    if (inStr) {
      out += ch;
      if (esc) esc = false;
      else if (ch == '\\') esc = true;
      else if (ch == '"') inStr = false;
      continue;
    }
    switch (ch) {
      case '"':
        inStr = true;
        out += ch;
        break;
      case '{':
      case '[': {
        out += ch;
        const char close = ch == '{' ? '}' : ']';
        if (i + 1 < s.size() && s[i + 1] == close) {  // vide : sur la même ligne
          out += close;
          ++i;
        } else {
          ++depth;
          nl();
        }
        break;
      }
      case '}':
      case ']':
        --depth;
        nl();
        out += ch;
        break;
      case ',':
        out += ch;
        nl();
        break;
      case ':':
        out += ": ";
        break;
      default:
        out += ch;
    }
  }
  out += '\n';
  return out;
}

}  // namespace hb::app
