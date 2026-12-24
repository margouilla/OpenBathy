// OpenBathy - HydroBridge : post-traitement des journaux sonar d'écran (hydrobridge sonar)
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

#include "cli/Sonar.h"

#include "app/Lang.h"
#include "cli/RawSession.h"
#include "service/Journal.h"
#include "service/Service.h"
#include "service/Seabed.h"
#include "service/SonarRecipe.h"

#include "bathycore/geo/GeoTiffWriter.h"
#include "bathycore/model/Hbj.h"
#include "bathycore/sonar/BottomAttributes.h"
#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/SideScan.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Number.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Time.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <limits>
#include <memory>
#include <set>
#include <system_error>

namespace hb::cli {

namespace fs = std::filesystem;
namespace sonar = bathycore::sonar;
using service::IsoUtcUs;
using service::TextUtcNs;
using bathycore::util::Format;
using bathycore::util::JsonWriter;
using bathycore::util::Tr;

namespace {

constexpr int kOk = 0, kFail = 1;
// 0.2 (T14d) : objet « mosaic » quand la mosaïque est calculée ; 0.3 (T14f) : objet « soundings » (sondes du journal,
// attributs de fond, normalisation) ; 0.4 (T14g) : chemin du journal (« log.path »), écran du registre (« display »),
// sources « option » et « display » du bras de levier et de l'immersion ; une recette reprise garde l'objet qui n'est
// pas recalculé ; le reste inchangé
constexpr const char* kSonarRecipeVersion = "0.4";
constexpr double kDegM = 111194.92664;  // mètres par degré (comme libs/sonar)

// Transducteur de l'écran (T14d, T14f, T14g) : bras de levier et immersion, chacun pris dans l'ordre option
// (--levier, --immersion), écran du registre (--ecran, sinon celui lié au sondeur du recalage, sinon le seul), sondeur
// du registre qui a servi au recalage (profondeurs de l'écran : même transducteur) ; source vide : inconnu
struct Transducer {
  std::array<double, 3> lever{{0, 0, 0}};
  std::string leverSource, leverKey;  // « option » | « display » (leverKey : nom) | « registry » (clé du sondeur)
  double immersionM = std::numeric_limits<double>::quiet_NaN();
  std::string immersionSource, immersionKey;
  const app::DisplaySetting* display = nullptr;
  std::string displayFrom;  // « raw_registry » (registre du brut) | « config » (fichier de configuration)
};

// Mosaïque calculée (recette, sortie)
struct MosaicReport {
  std::string file;            // nom du GeoTIFF
  std::string sha256;
  std::string navigation;      // « hydrobridge » | « log »
  std::string leverSource;     // « option » | « registry » | « estimated » | « none » | « log »
  std::string leverKey;        // clé du sondeur du registre (leverSource « registry »)
  std::array<double, 3> lever{{0, 0, 0}};
  double pixelAsked = 0;       // --pixel (0 : automatique)
  bathycore::sonar::SideScanInfo info;
  int width = 0, height = 0;
  double lonWest = 0, latNorth = 0, dLon = 0, dLat = 0;
};

// Sondes du journal (T14f) : recette, sortie
struct SoundingReport {
  struct Stream {
    int id = 0;
    std::string sensor;
    int fkhz = -1;
    uint64_t soundings = 0, attributes = 0, navMissing = 0;
    sonar::BottomChannel ch;
  };
  std::string file, sha256, navigation, leverSource, leverKey, immersionSource, immersionKey;
  std::array<double, 3> lever{{0, 0, 0}};
  double immersionM = std::numeric_limits<double>::quiet_NaN();
  uint64_t records = 0, headingMissing = 0;
  std::vector<Stream> streams;
  sonar::BottomOptions opts;
};

std::string Fixed(double v, const char* fmt) {
  char b[48];
  std::snprintf(b, sizeof b, fmt, v);
  return b;
}

std::string MethodText(const sonar::TimeAlignResult& r) {
  switch (r.method) {
    case sonar::AlignMethod::kDepth: return Format(Tr("profondeurs du sondeur {0}"), {r.source});
    case sonar::AlignMethod::kTrack: return Tr("route (positions du journal)");
    case sonar::AlignMethod::kLogTime: return Tr("heure du journal");
    case sonar::AlignMethod::kForced: return Tr("décalage imposé (--decalage)");
    default: return Tr("aucun, navigation du journal");
  }
}

std::string TrialName(const sonar::AlignTrial& t) {
  return t.method == sonar::AlignMethod::kDepth ? Format(Tr("profondeurs {0}"), {t.source}) : Tr("route");
}

bool HasValues(const sonar::AlignTrial& t) { return t.u95S >= 0; }

void JsonTrial(JsonWriter& w, const sonar::AlignTrial& t) {
  w.beginObject().key("method").value(sonar::AlignMethodKey(t.method));
  if (!t.source.empty()) w.key("source").value(t.source);
  w.key("accepted").value(t.accepted).key("issue").value(sonar::AlignIssueKey(t.issue));
  if (HasValues(t)) {
    w.key("offset_mid_s").value(t.offsetS).key("drift_ppm").value(t.driftPpm).key("u95_s").value(t.u95S);
    w.key("scatter_s").value(t.scatterS).key("windows").value(t.windows).key("pings").value(t.pings);
  }
  w.endObject();
}

// Valeur JSON relue, réécrite telle quelle (objet d'une recette reprise : clés dans l'ordre alphabétique)
void WriteJson(JsonWriter& w, const bathycore::util::Json& j) {
  using J = bathycore::util::Json;
  switch (j.type()) {
    case J::Bool: w.value(j.boolean()); break;
    case J::Number: {
      const double v = j.num();
      if (std::fabs(v) < 9e15 && v == std::floor(v)) w.value(static_cast<int64_t>(v));
      else w.value(v);
      break;
    }
    case J::String: w.value(j.str()); break;
    case J::Array:
      w.beginArray();
      for (const auto& x : j.items()) WriteJson(w, x);
      w.endArray();
      break;
    case J::Object:
      w.beginObject();
      for (const auto& kv : j.members()) {
        w.key(kv.first);
        WriteJson(w, kv.second);
      }
      w.endObject();
      break;
    default: w.null();
  }
}

void JsonSlope(JsonWriter& w, const char* k, const sonar::DepthSlope& d) {
  w.key(k).beginObject().key("applied").value(d.known);
  if (d.sigmaDb >= 0) w.key("slope_db_per_decade").value(d.slopeDb).key("sigma_db_per_decade").value(d.sigmaDb);
  else w.key("slope_db_per_decade").null().key("sigma_db_per_decade").null();
  w.key("blocks").value(d.blocks).key("pings").value(d.pings).endObject();
}

void JsonSoundings(JsonWriter& w, const SoundingReport& r) {
  const auto& o = r.opts;
  w.key("soundings").beginObject().key("file").value(r.file).key("sha256").value(r.sha256);
  w.key("format").value("hbj-1").key("records").value(r.records).key("navigation").value(r.navigation);
  w.key("lever_arm_m").beginArray();
  for (double v : r.lever) w.value(v);
  w.endArray().key("lever_arm_source").value(r.leverSource);
  if (!r.leverKey.empty()) w.key(r.leverSource == "display" ? "lever_arm_display" : "lever_arm_sounder").value(r.leverKey);
  if (std::isfinite(r.immersionM)) w.key("immersion_m").value(r.immersionM);
  else w.key("immersion_m").null();
  w.key("immersion_source").value(r.immersionSource);
  if (!r.immersionKey.empty()) w.key("immersion_key").value(r.immersionKey);
  w.key("heading_missing").value(r.headingMissing);
  // détection du fond et fenêtres des attributs (libs/sonar BottomAttributes)
  w.key("bottom").beginObject().key("method").value("step_half_height");
  w.key("check").value("device_depth").key("pick_tol_m").value(o.pickTolM).key("pick_tol_frac").value(o.pickTolFrac);
  w.key("bi_window_m").value(o.biWindowM).key("e1_window_m").value(o.e1WindowM);
  w.key("e2_window_m").value(o.e2WindowM).key("e2_lead_m").value(o.e2LeadM).key("e2_base_m").value(o.e2BaseM);
  w.key("e2_lead_min_samples").value(o.e2LeadMinSamples).key("e2_base_min_samples").value(o.e2BaseMinSamples);
  w.key("e2_window_min_samples").value(o.e2WindowMinSamples);
  w.endObject();
  // normalisation (A-VALIDER Q46 d 1) : étape nommée ; valeurs brutes recalculables depuis le journal
  w.key("normalization").beginObject().key("step").value("depth_slope").key("enabled").value(o.normalize);
  w.key("block_pings").value(o.blockPings).key("min_sigma").value(o.slopeZ).key("gain").value("not_in_log");
  w.endObject();
  w.key("streams").beginArray();
  for (const auto& st : r.streams) {
    const auto& c = st.ch;
    w.beginObject().key("id").value(st.id).key("sensor").value(st.sensor).key("channel").value(c.channel);
    w.key("chan").value(static_cast<int>(c.chan));
    if (st.fkhz > 0) w.key("f_khz").value(st.fkhz);
    else w.key("f_khz").null();
    w.key("pings").value(c.pings).key("soundings").value(st.soundings).key("attributes").value(st.attributes);
    w.key("no_depth").value(c.noDepth).key("no_samples").value(c.noSamples).key("no_pick").value(c.noPick);
    w.key("disagree").value(c.disagree).key("e2_in_range").value(c.e2InRange).key("nav_missing").value(st.navMissing);
    if (std::isfinite(c.refDepthM)) w.key("reference_depth_m").value(c.refDepthM);
    else w.key("reference_depth_m").null();
    JsonSlope(w, "bi", c.bi);
    JsonSlope(w, "e1", c.e1);
    JsonSlope(w, "e2", c.e2);
    w.endObject();
  }
  w.endArray().endObject();
}

// Recette « sonar » (JSON, clés anglaises) : versions, session, journal (taille, empreinte), recalage, réglages.
// Textes des avertissements en français (langue de référence des fichiers).
std::string SonarRecipeJson(const CliContext& c, const RawSessionInfo& s, const service::ReplayNavigationResult& rn,
                            const std::string& logPath, const sonar::SonarLog& log, const sonar::LogPings& lp,
                            const sonar::TimeAlignResult& r, const sonar::TimeAlignOptions& o, bool simulated,
                            const MosaicReport* mos, const SoundingReport* snd, const bathycore::util::Json* old,
                            const Transducer& td) {
  app::ScopedLanguage fr(app::Language::Fr);
  JsonWriter w;
  w.beginObject().key("format").value("hydrobridge-sonar/1").key("recipe").value("sonar");
  w.key("version").value(kSonarRecipeVersion).key("hydrobridge").value(c.hbVersion);
  w.key("session").value(s.sessionId).key("simulated").value(simulated);
  w.key("raw").beginObject().key("files").beginArray();
  for (const auto& f : s.files) w.value(bathycore::util::U8Path(f).filename().u8string());
  w.endArray().key("direct_recipe").value(service::DirectRecipeId(s.recipe)).endObject();
  w.key("navigation").beginObject().key("step_s").value(double(kSonarNavStepNs) * 1e-9);
  w.key("points").value(static_cast<uint64_t>(rn.nav.size())).key("reference").value("gnss_point").endObject();
  w.key("log").beginObject().key("file").value(bathycore::util::U8Path(logPath).filename().u8string());
  {  // chemin complet (0.4, T14g) : l'échogramme du service relit le journal là où il était
    std::error_code ec;
    const fs::path abs = fs::absolute(bathycore::util::U8Path(logPath), ec);
    w.key("path").value(ec ? logPath : abs.lexically_normal().u8string());
  }
  // taille et empreinte de tous les fichiers du journal (Humminbird : .DAT, .SON, .IDX ; T19f)
  w.key("size").value(static_cast<int64_t>(sonar::SonarLogSize(logPath)));
  w.key("sha256").value(sonar::SonarLogSha256(logPath));
  w.key("format").value(log.Kind()).key("format_version").value(log.Version());
  w.key("channel").value(static_cast<int>(lp.channel)).key("pings").value(static_cast<uint64_t>(lp.pings.size()));
  w.key("date_known").value(lp.dateKnown);
  if (lp.dateKnown && !lp.pings.empty()) {
    w.key("start_utc").value(IsoUtcUs(lp.pings.front().tUs)).key("end_utc").value(IsoUtcUs(lp.pings.back().tUs));
  }
  w.endObject();
  w.key("alignment").beginObject().key("method").value(sonar::AlignMethodKey(r.method));
  if (!r.source.empty()) w.key("source").value(r.source);
  w.key("hb_navigation").value(r.hbNavigation);
  // heure GNSS = heure du journal + offset_s + drift_ppm × 1e-6 × (heure du journal − origine)
  w.key("origin_log_us").value(static_cast<int64_t>(r.refUs));
  if (lp.dateKnown) w.key("origin_log_utc").value(IsoUtcUs(r.refUs));
  w.key("offset_s").value(r.offsetS).key("drift_ppm").value(r.driftPpm).key("drift_known").value(r.driftKnown);
  if (r.u95S >= 0) w.key("u95_s").value(r.u95S);
  else w.key("u95_s").null();
  w.key("scatter_s").value(r.scatterS).key("windows").value(r.windows).key("pings").value(r.pings);
  w.key("warnings").beginArray();
  for (const auto& n : r.notes) {
    w.beginObject().key("code").value(sonar::AlignNoteKey(n.code));
    if (n.issue != sonar::AlignIssue::kNone) w.key("issue").value(sonar::AlignIssueKey(n.issue));
    w.key("value").value(n.value).key("text").value(sonar::AlignNoteText(n)).endObject();
  }
  w.endArray().key("trials").beginArray();
  for (const auto& t : r.trials) JsonTrial(w, t);
  w.endArray().endObject();
  w.key("options").beginObject();
  if (o.forced) w.key("forced_offset_s").value(o.forcedOffsetS);
  else w.key("forced_offset_s").null();
  w.key("search_s").value(o.searchS).key("window_s").value(o.windowS).key("max_u95_s").value(o.maxU95S);
  w.key("max_scatter_s").value(o.maxScatterS).key("log_time_check_m").value(o.logTimeCheckM);
  w.key("min_window_pings").value(o.minWindowPings).key("max_gap_s").value(o.maxGapS);
  // T19g (A-VALIDER Q63 b) : positions du capteur comparées à la piste portée au transducteur par ce bras de levier
  w.key("sensor_positions").value(lp.sensorPings > 0);
  if (o.sensorLever) {
    w.key("sensor_lever_arm_m").beginArray();
    for (double v : o.sensorLeverM) w.value(v);
    w.endArray();
  } else {
    w.key("sensor_lever_arm_m").null();
  }
  w.endObject();
  w.key("display");  // écran du registre (T14g)
  if (td.display) {
    w.beginObject().key("name").value(td.display->name).key("from").value(td.displayFrom);
    if (!td.display->sounder.empty()) w.key("sounder").value(td.display->sounder);
    w.endObject();
  } else {
    w.null();
  }
  if (mos) {  // T14d : mosaïque du sonar latéral
    const auto& i = mos->info;
    w.key("mosaic").beginObject().key("file").value(mos->file).key("sha256").value(mos->sha256);
    w.key("format").value("geotiff-8bit-wgs84").key("navigation").value(mos->navigation);
    w.key("lever_arm_m").beginArray();
    for (double v : mos->lever) w.value(v);
    w.endArray().key("lever_arm_source").value(mos->leverSource);
    if (!mos->leverKey.empty())
      w.key(mos->leverSource == "display" ? "lever_arm_display" : "lever_arm_sounder").value(mos->leverKey);
    w.key("offset_estimated").value(i.offsetAuto);
    w.key("offset_fwd_m").value(i.offsetFwd).key("offset_stbd_m").value(i.offsetStbd);
    w.key("offset_score").value(i.offsetScore);
    if (mos->pixelAsked > 0) w.key("pixel_asked_m").value(mos->pixelAsked);
    else w.key("pixel_asked_m").null();
    w.key("pixel_m").value(i.pixel).key("pixel_widened").value(i.pixelWidened);
    w.key("range_m").value(i.rangeM).key("length_km").value(i.lengthKm);
    w.key("pings").value(static_cast<int64_t>(i.pings)).key("placed").value(static_cast<int64_t>(i.used));
    w.key("bottom_picked").value(static_cast<int64_t>(i.picked));
    w.key("nav_missing").value(static_cast<int64_t>(i.navMissing));
    w.key("heading_from_track").value(static_cast<int64_t>(i.headingFromTrack));
    w.key("attitude_missing").value(static_cast<int64_t>(i.attitudeMissing));
    w.key("stretch_lo").value(i.lo).key("stretch_hi").value(i.hi);
    w.key("width").value(mos->width).key("height").value(mos->height);
    w.key("lon_west").value(mos->lonWest).key("lat_north").value(mos->latNorth);
    w.key("d_lon").value(mos->dLon).key("d_lat").value(mos->dLat).endObject();
  } else if (old && (*old)["mosaic"].isObject()) {  // recette reprise : mosaïque d'un passage précédent gardée
    w.key("mosaic");
    WriteJson(w, (*old)["mosaic"]);
  }
  if (snd) JsonSoundings(w, *snd);  // T14f
  else if (old && (*old)["soundings"].isObject()) {
    w.key("soundings");
    WriteJson(w, (*old)["soundings"]);
  }
  w.endObject();
  return w.str() + "\n";
}

// Recalage et réglages d'une recette « sonar » déjà écrite (T14d : la mosaïque reprend son recalage) ; refusée si
// elle vient d'une autre session ou d'un autre journal (empreinte)
bool LoadSonarRecipe(const std::string& path, const std::string& sessionId, const std::string& logSha,
                     sonar::TimeAlignResult& r, sonar::TimeAlignOptions& o, bathycore::util::Json& j, std::string& err) {
  std::string text, perr;
  if (!bathycore::util::ReadWholeFile(path, text) || !bathycore::util::Json::Parse(text, j, perr) ||
      j["format"].str() != service::kSonarRecipeFormat) {
    err = Format(Tr("recette illisible : {0}"), {path});
    return false;
  }
  if (j["session"].str() != sessionId || j["log"]["sha256"].str() != logSha) {
    err = Format(Tr("la recette {0} est celle d'une autre session ou d'un autre journal (--remplacer pour la refaire)"),
                 {path});
    return false;
  }
  const bool ok = service::ParseSonarAlignment(j, r, o);
  if (!ok) err = Format(Tr("recette illisible : {0}"), {path});
  return ok;
}

std::string Meters(double v) { return Fixed(v, "%+.2f"); }

// Piste de navigation de HydroBridge pour libs/sonar : points non rejetés, à l'heure GNSS (comme le recalage)
std::vector<sonar::TrackPoint> TrackOf(const service::ReplayNavigationResult& rn) {
  std::vector<sonar::TrackPoint> pts;
  pts.reserve(rn.nav.size());
  for (const auto& p : rn.nav) {
    if (p.state >= 2 || p.systemTime) continue;
    sonar::TrackPoint t;
    t.tUs = p.utcNs / 1000;
    t.lat = p.lat;
    t.lon = p.lon;
    if (p.hasHeading) t.headingDeg = p.headingDeg;
    if (p.hasAttitude) {
      t.rollDeg = p.rollDeg;
      t.pitchDeg = p.pitchDeg;
    }
    pts.push_back(t);
  }
  return pts;
}

// Écrans connus : registre du brut (état de la session), sinon fichier de configuration (réglés après le levé)
std::vector<app::DisplaySetting> DisplaysOf(const SonarCommand& cmd, const RawSessionInfo& s, std::string& from) {
  from.clear();
  if (!s.config.displays.empty()) {
    from = "raw_registry";
    return s.config.displays;
  }
  std::string text;
  app::AppConfig c;
  std::vector<std::string> errors;
  if (!cmd.configPath.empty() && bathycore::util::ReadWholeFile(cmd.configPath, text) &&
      app::ParseConfig(text, c, errors) && !c.displays.empty()) {
    from = "config";
    return c.displays;
  }
  return {};
}

bool ChooseTransducer(const SonarCommand& cmd, const RawSessionInfo& s, const std::vector<app::DisplaySetting>& displays,
                      const std::string& from, const sonar::TimeAlignResult& r, Transducer& t, std::string& err) {
  t = Transducer();
  const bool depth = r.method == sonar::AlignMethod::kDepth;
  if (!cmd.display.empty()) {
    for (const auto& d : displays)
      if (d.name == cmd.display) t.display = &d;
    if (!t.display) {
      err = Format(Tr("écran inconnu du registre : {0}"), {cmd.display});
      return false;
    }
  } else {
    for (const auto& d : displays)
      if (depth && !d.sounder.empty() && d.sounder == r.source) t.display = &d;
    if (!t.display && displays.size() == 1) t.display = &displays.front();
  }
  if (t.display) t.displayFrom = from;
  auto off = depth ? s.recipe.offset.find(r.source) : s.recipe.offset.end();
  if (cmd.leverGiven) {
    t.lever = cmd.lever;
    t.leverSource = "option";
  } else if (t.display && t.display->hasOffset) {
    t.lever = t.display->offsetM;
    t.leverSource = "display";
    t.leverKey = t.display->name;
  } else if (off != s.recipe.offset.end()) {
    t.lever = off->second;
    t.leverSource = "registry";
    t.leverKey = r.source;
  }
  auto im = depth ? s.recipe.transducerDepth.find(r.source) : s.recipe.transducerDepth.end();
  if (cmd.immersionGiven) {
    t.immersionM = cmd.immersionM;
    t.immersionSource = "option";
  } else if (t.display && t.display->hasDepth) {
    t.immersionM = t.display->transducerDepthM;
    t.immersionSource = "display";
    t.immersionKey = t.display->name;
  } else if (im != s.recipe.transducerDepth.end()) {
    t.immersionM = im->second;
    t.immersionSource = "registry";
    t.immersionKey = r.source;
  }
  return true;
}

// Texte de la source d'un réglage du transducteur
std::string SourceText(const std::string& source, const std::string& key, const char* option) {
  if (source == "option") return Format(Tr("option {0}"), {option});
  if (source == "display") return Format(Tr("écran {0} du registre"), {key});
  if (source == "registry") return Format(Tr("sondeur {0} du registre"), {key});
  return Tr("inconnu");
}

// Pilonnement (µs, m, + vers le haut) à l'instant t, interpolé entre deux points espacés d'au plus 1 s ; 0 sinon
double HeaveAt(const std::vector<std::pair<int64_t, double>>& heave, int64_t t) {
  auto it = std::lower_bound(heave.begin(), heave.end(), std::make_pair(t, -1e300));
  if (it == heave.end() || it == heave.begin()) return (it != heave.end() && it->first == t) ? it->second : 0.0;
  const auto& b = *it;
  const auto& a = *(it - 1);
  if (b.first - a.first > 1000000) return 0.0;
  const double w = double(t - a.first) / double(b.first - a.first);
  return a.second + w * (b.second - a.second);
}

std::vector<std::pair<int64_t, double>> HeaveOf(const std::vector<process::RecipeNavPoint>& nav) {
  std::vector<std::pair<int64_t, double>> heave;
  for (const auto& p : nav)
    if (p.state < 2 && !p.systemTime && p.hasHeave) heave.push_back({p.utcNs / 1000, p.heaveM});
  return heave;
}

// Mosaïque du sonar latéral d'un journal (T14d) : navigation de HydroBridge à l'heure recalée (repli : navigation du
// journal), bras de levier de l'option, sinon du sondeur du registre qui a servi au recalage (même transducteur),
// sinon nul avec un avertissement (A-VALIDER Q48 d : l'estimation sur les lignes de sens opposés s'est montrée
// fausse sur le set aux cibles) ; GeoTIFF écrit dans `tif`. false et `err` si impossible.
bool BuildMosaic(const SonarCommand& cmd, const Transducer& td, const service::ReplayNavigationResult& rn,
                 const std::string& logPath, const sonar::TimeAlignResult& r, const std::string& tif,
                 MosaicReport& rep, std::vector<std::string>& warnings, std::string& err) {
  sonar::SideScanOptions so;
  so.pixel = cmd.pixelM;
  so.keepTrack = false;
  rep = MosaicReport();
  rep.pixelAsked = cmd.pixelM;
  std::unique_ptr<sonar::PingNavigation> nav;
  if (r.hbNavigation) {
    nav = std::make_unique<sonar::TrackNavigation>(TrackOf(rn), r);
    rep.navigation = "hydrobridge";
    rep.lever = td.lever;
    rep.leverSource = td.leverSource;
    rep.leverKey = td.leverKey;
    for (int k = 0; k < 3; ++k) so.lever[k] = rep.lever[static_cast<size_t>(k)];
    so.autoOffset = false;
  } else {
    // repli (A-VALIDER Q46 g) : navigation du journal, décalage antenne / sonde estimé comme dans BathyView
    nav = std::make_unique<sonar::LogNavigation>();
    rep.navigation = "log";
    rep.leverSource = "log";
    so.autoOffset = true;
    warnings.push_back(Tr("recalage impossible : mosaïque placée avec la navigation du journal"));
  }
  so.nav = nav.get();
  bathycore::sonar::SideScanMosaic m;
  if (!sonar::BuildSideScanMosaic(logPath, so, m, rep.info, err)) return false;
  if (rep.leverSource.empty()) {
    rep.leverSource = "none";
    warnings.push_back(Tr("bras de levier du transducteur inconnu (--levier) : mosaïque placée au point de position "
                          "GNSS"));
  }
  if (rep.info.navMissing > 0)
    warnings.push_back(Format(Tr("{0} pings sans navigation de HydroBridge (hors de la piste ou dans un trou) : "
                                 "écartés"), {std::to_string(rep.info.navMissing)}));
  if (rep.info.headingFromTrack > 0)
    warnings.push_back(Format(Tr("{0} pings sans cap compas : cap tiré de la route"),
                              {std::to_string(rep.info.headingFromTrack)}));
  bathycore::geo::GeoRaster8 raster;
  if (!sonar::MosaicToRaster(m, rep.info, raster)) {
    err = Tr("mosaïque vide");
    return false;
  }
  std::string bytes;
  if (!bathycore::geo::EncodeGeoTiff8(raster, bytes, err)) return false;
  std::string werr;
  if (!bathycore::util::WriteFileReplace(tif, bytes, werr)) {
    err = Format(Tr("écriture impossible de {0} : {1}"), {tif, werr});
    return false;
  }
  rep.file = bathycore::util::U8Path(tif).filename().u8string();
  rep.sha256 = bathycore::util::Sha256::OfString(bytes);
  rep.width = raster.width;
  rep.height = raster.height;
  rep.lonWest = raster.lonWest;
  rep.latNorth = raster.latNorth;
  rep.dLon = raster.dLon;
  rep.dLat = raster.dLat;
  return true;
}

// Identifiants de flux des journaux `.sondes.hbj` d'un dossier (sauf `except`, nom seul) ; ceux de `except` dans `own`
void SonarStreamsInDir(const std::string& dir, const std::string& except, std::set<int>& used, std::set<int>& own) {
  std::error_code ec;
  for (fs::directory_iterator it(bathycore::util::U8Path(dir), ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = it->path().filename().u8string();
    const std::string suf = ".sondes.hbj";
    if (name.size() <= suf.size() || name.compare(name.size() - suf.size(), suf.size(), suf) != 0) continue;
    bathycore::model::HbjReader rd;
    std::string e, perr;
    bathycore::util::Json j;
    if (!rd.open(it->path().u8string(), e) || !bathycore::util::Json::Parse(rd.header().json, j, perr)) continue;
    for (const auto& st : j["streams"].items()) (name == except ? own : used).insert(static_cast<int>(st["id"].integer()));
  }
}

// Premier identifiant des flux d'un journal : tiré de son empreinte (stable d'un passage à l'autre), sans reprendre
// ceux des autres journaux du dossier ni ceux de la version remplacée (BathyView reçoit la nouvelle version comme de
// nouveaux flux) ; 8 identifiants par journal (voie C2 ajoutée)
int SonarStreamBase(const std::string& logSha, const std::set<int>& used, const std::set<int>& own) {
  const int slots = (bathycore::model::kStreamMax + 1 - kSonarStreamFirst) / 8;
  int k = static_cast<int>(std::strtoul(logSha.substr(0, 4).c_str(), nullptr, 16) % static_cast<unsigned>(slots));
  for (int n = 0; n < slots; ++n, k = (k + 1) % slots) {
    const int b = kSonarStreamFirst + 8 * k;
    bool free = true;
    for (int c = 0; c < 8; ++c) free = free && !used.count(b + c) && !own.count(b + c);
    if (free) return b;
  }
  return -1;
}

// Sondes du journal (T14f) : voies primaire et DownScan, profondeur de l'écran, attributs de fond (libs/sonar),
// navigation de HydroBridge à l'heure recalée (repli : position du journal) ; `.hbj` écrit dans `hbjPath`
bool BuildSoundings(const Transducer& td, const std::string& hbVersion, const RawSessionInfo& s, const service::ReplayNavigationResult& rn,
                    const std::string& logPath, sonar::SonarLog& log, const std::string& logSha,
                    const sonar::TimeAlignResult& r, const std::string& hbjPath, SoundingReport& rep,
                    std::vector<std::string>& warnings, std::string& err) {
  rep = SoundingReport();
  sonar::BottomResult br;
  if (!sonar::ReadBottomAttributes(log, rep.opts, br)) {
    err = Tr("le journal n'a ni voie primaire ni voie DownScan");
    return false;
  }
  std::unique_ptr<sonar::TrackNavigation> nav;
  if (r.hbNavigation) {
    nav = std::make_unique<sonar::TrackNavigation>(TrackOf(rn), r);
    rep.navigation = "hydrobridge";
    rep.lever = td.lever;
    rep.leverSource = td.leverSource;
    rep.leverKey = td.leverKey;
    if (rep.leverSource.empty()) {
      rep.leverSource = "none";
      warnings.push_back(Tr("bras de levier du transducteur inconnu (--levier) : sondes placées au point de position "
                            "GNSS"));
    }
  } else {
    rep.navigation = "log";
    rep.leverSource = "log";
    warnings.push_back(Tr("recalage impossible : sondes placées avec la position du journal"));
  }
  // immersion du transducteur : option, écran du registre, sinon sondeur du registre qui a servi au recalage
  if (td.immersionSource.empty()) {
    rep.immersionSource = "none";
    warnings.push_back(Tr("immersion du transducteur de l'écran inconnue (--immersion) : profondeurs sous le "
                          "transducteur, sondes douteuses"));
  } else {
    rep.immersionM = td.immersionM;
    rep.immersionSource = td.immersionSource;
    rep.immersionKey = td.immersionKey;
  }
  const std::vector<std::pair<int64_t, double>> heave = HeaveOf(rn.nav);
  // flux : un par voie
  std::set<int> used, own;
  SonarStreamsInDir(bathycore::util::U8Path(hbjPath).parent_path().u8string(),
                    bathycore::util::U8Path(hbjPath).filename().u8string(), used, own);
  const int base = SonarStreamBase(logSha, used, own);
  if (base < 0) {
    err = Tr("plus d'identifiant de flux libre dans ce dossier");
    return false;
  }
  const std::string logName = bathycore::util::U8Path(logPath).filename().u8string();
  std::map<uint16_t, size_t> streamOf;  // voie du journal → indice dans rep.streams
  for (const auto& c : br.channels) {
    SoundingReport::Stream st;
    st.id = base + c.chan;
    st.fkhz = std::isfinite(c.fKHz) ? static_cast<int>(std::lround(c.fKHz)) : -1;
    st.sensor = logName + "/" + std::to_string(c.chan);  // donnée du journal : même texte dans toutes les langues
    st.ch = c;
    streamOf[c.channel] = rep.streams.size();
    rep.streams.push_back(st);
  }
  std::vector<bathycore::model::Sounding> out;
  out.reserve(br.pings.size());
  const std::vector<sonar::SonarFrame>& frames = log.Frames();
  for (const auto& p : br.pings) {
    if (p.status == sonar::BottomStatus::kNoDepth) continue;  // pas de profondeur de l'écran : pas de sonde
    SoundingReport::Stream& st = rep.streams[streamOf[p.channel]];
    bathycore::model::Sounding x;
    double attRoll = NAN, attPitch = NAN;
    if (nav) {
      sonar::NavState ns;
      if (!nav->At(p.logUs, ns)) {
        ++st.navMissing;
        continue;
      }
      double dn = 0, de = 0;
      if (std::isfinite(ns.headingRad)) {
        const double lv[3] = {rep.lever[0], rep.lever[1], rep.lever[2]};
        sonar::LeverArmNE(lv, ns.headingRad, ns.rollRad, ns.pitchRad, dn, de);
      } else if (rep.lever[0] != 0 || rep.lever[1] != 0) {
        ++rep.headingMissing;  // sans cap : décalage horizontal non appliqué (comme la recette « direct »)
      }
      attRoll = ns.rollRad;
      attPitch = ns.pitchRad;
      x.t_us = r.GnssUs(p.logUs);
      x.lat = ns.lat + dn / kDegM;
      x.lon = ns.lon + de / (kDegM * std::cos(ns.lat * (3.14159265358979323846 / 180.0)));
    } else {
      const sonar::SonarFrame& f = frames[p.frame];
      if (!f.HasPosition()) {
        ++st.navMissing;
        continue;
      }
      x.t_us = p.logUs;
      x.lat = f.Lat();
      x.lon = f.Lon();
    }
    // z (comme la recette « direct ») : profondeur de l'écran + immersion + ce que l'assiette ajoute au bras de
    // levier − pilonnement
    double z = p.deviceM;
    if (std::isfinite(rep.immersionM)) {
      z += rep.immersionM;
      if (nav) {
        const double lv[3] = {rep.lever[0], rep.lever[1], rep.lever[2]};
        z += sonar::LeverArmDown(lv, attRoll, attPitch) - lv[2] - HeaveAt(heave, x.t_us);
      }
    } else {
      x.state = bathycore::model::SoundingState::Doubtful;
    }
    x.z = static_cast<float>(z);
    x.simulated = rn.simulated;
    x.stream = static_cast<uint16_t>(st.id);
    x.chan = p.chan;
    if (st.fkhz > 0) x.f_khz = static_cast<uint16_t>(st.fkhz);
    x.bi = p.bi;
    x.e1 = p.e1;
    x.e2 = p.e2;
    ++st.soundings;
    if (std::isfinite(p.bi)) ++st.attributes;
    out.push_back(x);
  }
  if (out.empty()) {
    err = Tr("aucune sonde placée");
    return false;
  }
  // ordre G5 : t croissant dans chaque flux (export de post-traitement trié)
  std::stable_sort(out.begin(), out.end(), [](const bathycore::model::Sounding& a, const bathycore::model::Sounding& b) {
    return a.t_us != b.t_us ? a.t_us < b.t_us : a.stream < b.stream;
  });
  bathycore::model::HbjHeader h;
  h.fieldMask = bathycore::model::mask::kBi | bathycore::model::mask::kE1 | bathycore::model::mask::kE2 |
                bathycore::model::mask::kFkhz | bathycore::model::mask::kChan;
  h.simulated = rn.simulated;
  h.zrefDatum = false;
  bathycore::util::Uuid u;
  bathycore::util::Uuid::Parse(s.sessionId, u);
  h.session = u.bytes;
  {
    JsonWriter j;
    j.beginObject().key("hb_version").value(hbVersion).key("proto").value(bathycore::c2::kProto);
    j.key("datum").null().key("recipe").value(std::string("sonar/") + kSonarRecipeVersion).key("hydrosim_session");
    if (s.hydrosimSession.empty()) j.null();
    else j.value(s.hydrosimSession);
    // heure de la première sonde (et non de l'écriture) : fichier identique d'un passage à l'autre
    j.key("created_us").value(static_cast<int64_t>(out.front().t_us));
    j.key("direct_recipe").value(service::DirectRecipeId(s.recipe)).key("log").value(logName);
    j.key("log_sha256").value(logSha).key("streams").beginArray();
    for (const auto& st : rep.streams) {
      j.beginObject().key("id").value(st.id).key("sensor").value(st.sensor).key("chan").value(static_cast<int>(st.ch.chan));
      if (st.fkhz > 0) j.key("f_khz").value(st.fkhz);
      else j.key("f_khz").null();
      j.key("zref").value("surface").endObject();
    }
    j.endArray().endObject();
    h.json = j.str();
  }
  // écrit à côté puis renommé : un fichier existant n'est remplacé que par un journal complet
  const std::string tmp = hbjPath + ".tmp";
  {
    bathycore::model::HbjWriter w;
    std::string werr;
    if (!w.create(tmp, h, werr) || !w.append(out, werr) || !w.close(werr)) {
      std::error_code ec;
      fs::remove(bathycore::util::U8Path(tmp), ec);
      err = Format(Tr("écriture impossible de {0} : {1}"), {hbjPath, werr});
      return false;
    }
  }
  std::error_code ec;
  fs::rename(bathycore::util::U8Path(tmp), bathycore::util::U8Path(hbjPath), ec);
  if (ec) {
    fs::remove(bathycore::util::U8Path(tmp), ec);
    err = Format(Tr("écriture impossible de {0} : {1}"), {hbjPath, ec.message()});
    return false;
  }
  rep.file = bathycore::util::U8Path(hbjPath).filename().u8string();
  rep.sha256 = bathycore::util::Sha256::OfFile(hbjPath);
  rep.records = out.size();
  return true;
}

}  // namespace

bool ParseLever(const std::string& text, std::array<double, 3>& out) {
  // « a;b;c » : virgule ou point décimal ; sinon « a,b,c » : point décimal
  const char sep = text.find(';') != std::string::npos ? ';' : ',';
  std::vector<std::string> parts;
  size_t p = 0;
  while (true) {
    const size_t q = text.find(sep, p);
    parts.push_back(text.substr(p, q == std::string::npos ? std::string::npos : q - p));
    if (q == std::string::npos) break;
    p = q + 1;
  }
  if (parts.size() != 3) return false;
  for (size_t k = 0; k < 3; ++k) {
    std::string v = parts[k];
    v.erase(std::remove_if(v.begin(), v.end(), [](char ch) { return ch == ' '; }), v.end());
    if (sep == ';') std::replace(v.begin(), v.end(), ',', '.');
    double d = 0;
    if (v.empty() || !bathycore::util::ParseNumber(v, '.', d) || !(std::fabs(d) <= 100)) return false;
    out[k] = d;
  }
  return true;
}

void HelpSonar(const CliContext& c) {
  c.out(Tr("usage : hydrobridge sonar <dossier de session | brut .hbr.mcap> <journal .sl2 | .sl3 | .DAT | .RSD | .xtf | .jsf>…"));
  c.out(Tr("        [--decalage <s>]"));
  c.out(Tr("        [--mosaique [--pixel <m>]] [--sondes [--immersion <m>]] [--levier <avant;tribord;bas>] [--ecran <nom>]"));
  c.out(Tr("        [--config <fichier>] [--sortie <dossier>] [--remplacer]"));
  c.out(Tr("  recale l'heure de chaque journal d'écran sur la navigation enregistrée par HydroBridge (profondeurs"));
  c.out(Tr("  envoyées par l'écran sur le NMEA, sinon route, sinon heure du journal) et l'écrit dans une recette"));
  c.out(Tr("  « sonar » ; recalage impossible : navigation du journal, avec un avertissement ; le journal et le brut"));
  c.out(Tr("  ne sont jamais modifiés"));
  c.out(Tr("  journaux : Lowrance / Simrad / B&G (.sl2, .sl3), Humminbird (fichier .DAT, avec le dossier des .SON du"));
  c.out(Tr("  même nom à côté), Garmin (.RSD) ; sonar latéral XTF (.xtf) et EdgeTech JSF (.jsf)"));
  c.out(Tr("  --decalage <s>       impose le décalage : heure GNSS = heure du journal + s"));
  c.out(Tr("  --mosaique           mosaïque du sonar latéral placée avec la navigation de HydroBridge (cap compas,"));
  c.out(Tr("                       roulis, bras de levier), écrite en GeoTIFF à côté de la recette ; reprend le"));
  c.out(Tr("                       recalage d'une recette existante"));
  c.out(Tr("  --sondes             sondes des voies primaire et DownScan placées avec la navigation de HydroBridge,"));
  c.out(Tr("                       avec les attributs de fond (intensité, 1er et 2e écho), écrites dans un journal"));
  c.out(Tr("                       .sondes.hbj à côté de la recette et servies à BathyView ; reprend le recalage"));
  c.out(Tr("  --classes <n>        classe le fond d'après la force de l'écho, en 2 à 6 classes : journaux de même"));
  c.out(Tr("                       appareil, fréquence et portée classés ensemble ; résultat servi à BathyView, noms"));
  c.out(Tr("                       donnés dans la page web ; un nouveau calcul remplace le précédent"));
  c.out(Tr("  --levier <a;t;b>     transducteur de l'écran par rapport au point de position GNSS (m : avant,"));
  c.out(Tr("                       tribord, bas) ; par défaut : celui de l'écran du registre, sinon du sondeur du"));
  c.out(Tr("                       registre qui a servi au recalage, sinon nul (avertissement)"));
  c.out(Tr("  --immersion <m>      immersion du transducteur de l'écran (sondes) ; par défaut : celle de l'écran du"));
  c.out(Tr("                       registre, sinon du sondeur qui a servi au recalage, sinon inconnue (avertissement)"));
  c.out(Tr("  --ecran <nom>        écran du registre (page web, Réglages) ; par défaut : celui lié au sondeur du"));
  c.out(Tr("                       recalage, sinon le seul écran du registre"));
  c.out(Tr("  --config <fichier>   configuration où chercher les écrans absents du registre de la session"));
  c.out(Tr("  --pixel <m>          pas de la mosaïque (par défaut : portée / 400, de 0,1 à 1 m)"));
  c.out(Tr("  --sortie <dossier>   dossier des recettes (par défaut : <session>/sonar)"));
  c.out(Tr("  --remplacer          remplace la recette (et la mosaïque ou les sondes) du même journal déjà dans ce"));
  c.out(Tr("                       dossier"));
}

void SonarReferences(const std::vector<process::RecipeNavPoint>& nav,
                     const std::vector<bathycore::model::Sounding>& soundings,
                     const std::vector<process::RecipeStream>& streams,
                     const std::vector<process::RecipeSource>& sources, std::vector<sonar::RefNavPoint>& refNav,
                     std::vector<sonar::RefDepthSeries>& refDepths) {
  refNav.clear();
  refDepths.clear();
  for (const auto& p : nav) {
    if (p.state >= 2 || p.systemTime) continue;  // rejetées ou sans heure GNSS : pas de référence
    refNav.push_back({p.utcNs / 1000, p.lat, p.lon});
  }
  // pilonnement connu (µs, m, + vers le haut), interpolé entre deux points de la piste espacés d'au plus 1 s
  const std::vector<std::pair<int64_t, double>> heave = HeaveOf(nav);
  const auto heaveAt = [&](int64_t t) { return HeaveAt(heave, t); };
  std::map<int, size_t> byStream;
  std::map<std::string, int> names;
  for (const auto& st : streams) {
    std::string name = st.talker;
    if (st.source >= 0 && st.source < static_cast<int>(sources.size()))
      name = sources[static_cast<size_t>(st.source)].name + "/" + st.talker;
    if (names[name]++ > 0) name += " (" + st.path + ")";  // deux chemins d'un même sondeur
    byStream[st.id] = refDepths.size();
    refDepths.push_back({name, {}});
  }
  for (const auto& s : soundings) {
    if (static_cast<int>(s.state) >= 2) continue;
    auto it = byStream.find(s.stream);
    if (it == byStream.end()) continue;
    // la recette retire le pilonnement (z −= pilonnement) : rajouté, profondeur vue par le transducteur comme celle
    // du journal ; l'immersion (constante) est retirée par le recalage
    refDepths[it->second].points.push_back({s.t_us, double(s.z) + heaveAt(s.t_us)});
  }
  refDepths.erase(std::remove_if(refDepths.begin(), refDepths.end(),
                                 [](const sonar::RefDepthSeries& d) { return d.points.size() < 2; }),
                  refDepths.end());
}

bool SonarSessionTrack(const std::string& session, std::vector<sonar::TrackPoint>& track, const std::atomic<bool>* stop,
                       std::string& err) {
  track.clear();
  std::vector<std::string> files;
  RawSessionInfo s;
  if (!FindSessionFiles(session, files, err) || !OpenRawSession(files, s, err)) return false;
  service::ReplayNavigationResult rn;
  if (!service::ReplayNavigation(MakeReplayFeed(s, stop), s.recipe, s.simulated, kSonarNavStepNs, rn, err)) return false;
  track = TrackOf(rn);
  return true;
}

// Classes de fond (T19i) des journaux qui viennent d'être recalés ; false si aucune couche
static bool ClassifyLogs(const SonarCommand& cmd, const CliContext& c, const std::string& outDir,
                         const service::ReplayNavigationResult& rn, std::vector<service::SeabedLogInput> logs) {
  service::SeabedRequest rq;
  rq.outDir = outDir;
  rq.hbVersion = c.hbVersion;
  rq.classes = cmd.classes;
  rq.logs = std::move(logs);
  rq.track = [&rn](std::vector<sonar::TrackPoint>& t, std::string&) {
    t = TrackOf(rn);
    return true;
  };
  c.out(Tr("classes de fond…"));
  service::SeabedFile f;
  std::string err;
  if (!service::RunSeabed(rq, f, err, nullptr, c.stop)) {
    c.err(Format(Tr("classes de fond impossibles : {0}"), {err}));
    return false;
  }
  for (const auto& s : f.skipped) c.out(Format(Tr("  AVERTISSEMENT : {0}"), {s.log + " : " + s.text}));
  if (f.layers.size() > 1) c.out(Format(Tr("  AVERTISSEMENT : {0}"), {Tr("Classes non comparables : appareil ou portée différents")}));
  for (const auto& l : f.layers) {
    std::string files;
    for (const auto& x : l.files) files += (files.empty() ? "" : ", ") + x;
    c.out(Format(Tr("  {0} ({1}) : {2} mailles de 5 m, {3} % de mailles indéterminées"),
                 {service::SeabedLayerLabel(l), files, std::to_string(l.cells),
                  Fixed(100.0 * double(l.unknown) / double(std::max<uint64_t>(1, l.cells)), "%.0f")}));
    for (size_t k = 0; k < l.classes.size(); ++k)
      c.out(Format(Tr("    {0} : écho {1} dB, {2} m²"),
                   {service::SeabedClassName(l, static_cast<int>(k) + 1), Fixed(l.classes[k].levelDb, "%+.1f"),
                    Fixed(l.classes[k].areaM2, "%.0f")}));
    for (const auto& w : l.warnings)
      c.out(Format(Tr("  AVERTISSEMENT : {0}"),
                   {w.code == "jump" ? Format(Tr("Niveau changé d'un coup à {0} : réglage de l'écran ?"),
                                              {bathycore::util::IsoUtc(w.tUs, 0).substr(11, 5) + " UTC"})
                   : w.code == "uniform" ? Tr("Classes très proches : le fond est peut-être uniforme")
                   : w.code == "depths" ? Tr("Profondeur très variable : classes moins sûres")
                                        : Tr("Classes moins sûres en eau profonde")}));
  }
  c.out(service::SeabedCaution());
  return true;
}

int RunSonar(const SonarCommand& cmd, const CliContext& c) {
  std::vector<std::string> files;
  std::string err;
  RawSessionInfo s;
  if (!FindSessionFiles(cmd.session, files, err) || !OpenRawSession(files, s, err)) {
    c.err(err);
    return kFail;
  }
  if (s.firstNs < 0) {
    c.err(Format(Tr("aucune phrase dans le brut de la session {0}"), {s.sessionId}));
    return kFail;
  }
  // dossier des recettes
  std::string outDir = cmd.outDir;
  if (outDir.empty()) {
    std::string d = bathycore::util::U8Path(s.files.front()).parent_path().u8string();
    outDir = (bathycore::util::U8Path(d.empty() ? std::string(".") : d) / "sonar").u8string();
  }
  std::error_code ec;
  fs::create_directories(bathycore::util::U8Path(outDir), ec);
  if (!fs::is_directory(bathycore::util::U8Path(outDir), ec)) {
    c.err(Format(Tr("dossier impossible à créer : {0}"), {outDir}));
    return kFail;
  }
  c.out(Format(Tr("relecture du brut de la session {0} ({1} fichiers bruts)…"),
               {s.sessionId, std::to_string(s.files.size())}));
  service::ReplayNavigationResult rn;
  if (!service::ReplayNavigation(MakeReplayFeed(s, c.stop), s.recipe, s.simulated, kSonarNavStepNs, rn, err)) {
    c.err(Format(Tr("relecture impossible : {0}"), {err}));
    return kFail;
  }
  std::vector<sonar::RefNavPoint> nav;
  std::vector<sonar::RefDepthSeries> depths;
  SonarReferences(rn.nav, rn.soundings, rn.streams, s.sources, nav, depths);
  if (nav.empty()) {
    c.out(Tr("  navigation de HydroBridge : aucune"));
  } else {
    c.out(Format(Tr("  navigation de HydroBridge : {0} points, {1} → {2}"),
                 {std::to_string(nav.size()), TextUtcNs(nav.front().tUs * 1000), TextUtcNs(nav.back().tUs * 1000)}));
  }
  std::string list;
  for (const auto& d : depths)
    list += (list.empty() ? "" : ", ") + Format(Tr("{0} ({1} sondes)"), {d.name, std::to_string(d.points.size())});
  c.out(Format(Tr("  sondeurs du brut : {0}"), {list.empty() ? Tr("aucun") : list}));

  sonar::TimeAlignOptions o;
  o.forced = cmd.forced;
  o.forcedOffsetS = cmd.offsetS;
  std::string displaysFrom;
  const std::vector<app::DisplaySetting> displays = DisplaysOf(cmd, s, displaysFrom);
  int code = kOk;
  std::vector<service::SeabedLogInput> toClassify;  // --classes
  for (const std::string& path : cmd.logs) {
    sonar::SonarLog log;
    std::string lerr;
    sonar::LogPings lp;
    if (!log.Open(path, lerr) || !log.BuildIndex(lerr) || !sonar::ReadLogPings(log, lp)) {
      if (lerr.empty()) lerr = Tr("Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD, XTF, EdgeTech JSF)");
      c.err(Format(Tr("journal {0} : {1}"), {path, lerr}));
      code = kFail;
      continue;
    }
    const std::string name = bathycore::util::U8Path(path).filename().u8string();
    if (lp.dateKnown) {
      c.out(Format(Tr("journal {0} : {1}, voie {2}, {3} pings, {4} → {5} (heure du journal)"),
                   {name, log.Kind(), std::to_string(lp.channel), std::to_string(lp.pings.size()),
                    TextUtcNs(lp.pings.front().tUs * 1000), TextUtcNs(lp.pings.back().tUs * 1000)}));
    } else {
      c.out(Format(Tr("journal {0} : {1}, voie {2}, {3} pings, date inconnue"),
                   {name, log.Kind(), std::to_string(lp.channel), std::to_string(lp.pings.size())}));
    }
    // journal incomplet (T19f, A-VALIDER Q58 b) : remarques de la lecture (bord latéral absent, index différent…) et
    // raison de l'arrêt d'une lecture qui n'est pas allée au bout du fichier
    for (const std::string& n : log.Notes()) c.out(Format(Tr("  remarque : {0}"), {n}));
    if (log.End() != sonar::LogEnd::kEnd && !log.EndDetail().empty())
      c.out(Format(Tr("  remarque : lecture arrêtée, {0}"), {log.EndDetail()}));
    // recette « sonar » : <journal sans extension>[_SIMULATION].sonar.json (simulé : comme l'export CSV, Q28) ;
    // mosaïque (T14d) : <journal sans extension>[_SIMULATION].mosaique.tif ; sondes (T14f) :
    // <journal sans extension>[_SIMULATION].sondes.hbj, dans le même dossier
    std::string stem = bathycore::util::U8Path(path).stem().u8string();
    const bool simulated = rn.simulated;
    if (simulated) stem += "_SIMULATION";
    const std::string out = (bathycore::util::U8Path(outDir) / (stem + ".sonar.json")).u8string();
    const std::string tif = (bathycore::util::U8Path(outDir) / (stem + ".mosaique.tif")).u8string();
    const std::string hbj = (bathycore::util::U8Path(outDir) / (stem + ".sondes.hbj")).u8string();
    const bool recipeExists = bathycore::util::FileSize(out) >= 0;
    const bool product = cmd.mosaic || cmd.soundings || cmd.classes > 0;  // produit ajouté à une recette existante
    if (cmd.mosaic && bathycore::util::FileSize(tif) >= 0 && !cmd.replace) {
      c.err(Format(Tr("une mosaïque de ce journal existe déjà : {0} (--remplacer pour la remplacer)"), {tif}));
      code = kFail;
      continue;
    }
    if (cmd.soundings && bathycore::util::FileSize(hbj) >= 0 && !cmd.replace) {
      c.err(Format(Tr("des sondes de ce journal existent déjà : {0} (--remplacer pour les remplacer)"), {hbj}));
      code = kFail;
      continue;
    }
    if (recipeExists && !cmd.replace && (!product || cmd.forced)) {
      c.err(Format(Tr("une recette de ce journal existe déjà : {0} (--remplacer pour la remplacer)"), {out}));
      code = kFail;
      continue;
    }
    // recalage : repris de la recette existante (--mosaique, --sondes), sinon calculé ; la recette reprise garde
    // le produit qui n'est pas recalculé
    sonar::TimeAlignResult r;
    sonar::TimeAlignOptions ro = o;
    const bool reuse = product && recipeExists && !cmd.replace;
    const std::string logSha = sonar::SonarLogSha256(path);
    bathycore::util::Json old;
    if (reuse) {
      std::string rerr;
      if (!LoadSonarRecipe(out, s.sessionId, logSha, r, ro, old, rerr)) {
        c.err(rerr);
        code = kFail;
        continue;
      }
      c.out(Format(Tr("  recalage repris de la recette {0}"), {out}));
    } else if (lp.sensorPings > 0 && !ro.forced) {
      // T19g (A-VALIDER Q63 b) : positions du capteur (XTF, JSF sans position du navire) comparées à la piste portée
      // au transducteur par le bras de levier (--levier, sinon écran du registre) ; inconnu : avertissement
      Transducer lt;
      std::string terr;
      sonar::TimeAlignResult none;
      none.method = sonar::AlignMethod::kTrack;
      if (!ChooseTransducer(cmd, s, displays, displaysFrom, none, lt, terr)) {
        c.err(terr);
        code = kFail;
        continue;
      }
      if (!lt.leverSource.empty()) {
        const double lv[3] = {lt.lever[0], lt.lever[1], lt.lever[2]};
        r = sonar::AlignLogTime(lp, sonar::LeverTrack(TrackOf(rn), lv), depths, ro);
        ro.sensorLever = true;
        for (int k = 0; k < 3; ++k) ro.sensorLeverM[k] = lv[k];
      } else {
        r = sonar::AlignLogTime(lp, nav, depths, ro);
        if (r.method == sonar::AlignMethod::kTrack || r.method == sonar::AlignMethod::kLogTime)
          r.notes.push_back({sonar::AlignNoteCode::kSensorNoLever, 0, sonar::AlignIssue::kNone});
      }
    } else {
      r = sonar::AlignLogTime(lp, nav, depths, ro);
    }
    c.out(Format(Tr("  recalage : {0}"), {MethodText(r)}));
    if (r.hbNavigation) {
      if (r.driftKnown)
        c.out(Format(Tr("  heure GNSS = heure du journal {0} s, dérive {1} ppm"),
                     {Fixed(r.offsetS, "%+.3f"), Fixed(r.driftPpm, "%+.1f")}));
      else
        c.out(Format(Tr("  heure GNSS = heure du journal {0} s, dérive non mesurée"), {Fixed(r.offsetS, "%+.3f")}));
    }
    if (r.u95S >= 0)
      c.out(Format(Tr("  qualité : ± {0} s (95 %), {1} fenêtres de {2} s, {3} pings, écart des fenêtres {4} s"),
                   {Fixed(r.u95S, "%.3f"), std::to_string(r.windows), Fixed(ro.windowS, "%.0f"),
                    std::to_string(r.pings), Fixed(r.scatterS, "%.3f")}));
    else
      c.out(Tr("  qualité : non mesurée"));
    for (const auto& t : r.trials) {
      if (t.accepted)
        c.out(Format(Tr("  essai {0} : retenu, {1} s ± {2} s"),
                     {TrialName(t), Fixed(t.offsetS, "%+.3f"), Fixed(t.u95S, "%.3f")}));
      else if (HasValues(t))
        c.out(Format(Tr("  essai {0} : écarté, {1} ; {2} s ± {3} s, écart des fenêtres {4} s"),
                     {TrialName(t), sonar::AlignIssueText(t.issue), Fixed(t.offsetS, "%+.3f"),
                      Fixed(t.u95S, "%.3f"), Fixed(t.scatterS, "%.3f")}));
      else
        c.out(Format(Tr("  essai {0} : écarté, {1}"), {TrialName(t), sonar::AlignIssueText(t.issue)}));
    }
    for (const auto& n : r.notes) c.out(Format(Tr("  AVERTISSEMENT : {0}"), {sonar::AlignNoteText(n)}));
    // transducteur de l'écran (T14g : écran du registre)
    Transducer td;
    {
      std::string terr;
      if (!ChooseTransducer(cmd, s, displays, displaysFrom, r, td, terr)) {
        c.err(terr);
        code = kFail;
        continue;
      }
      if (td.display)
        c.out(Format(Tr("  écran du registre : {0} ({1})"),
                     {td.display->name, displaysFrom == "config" ? Tr("fichier de configuration")
                                                                 : Tr("registre de la session")}));
    }
    // mosaïque (T14d)
    MosaicReport mos;
    if (cmd.mosaic) {
      std::vector<std::string> warnings;
      std::string merr;
      c.out(Tr("  mosaïque du sonar latéral…"));
      if (!BuildMosaic(cmd, td, rn, path, r, tif, mos, warnings, merr)) {
        c.err(Format(Tr("journal {0} : mosaïque impossible : {1}"), {name, merr}));
        code = kFail;
        continue;
      }
      const auto& mi = mos.info;
      if (mos.navigation == "hydrobridge")
        c.out(Format(Tr("  mosaïque : navigation de HydroBridge, bras de levier avant {0} m, tribord {1} m, bas {2} m ({3})"),
                     {Meters(mos.lever[0]), Meters(mos.lever[1]), Meters(mos.lever[2]),
                      SourceText(mos.leverSource, mos.leverKey, "--levier")}));
      else
        c.out(Tr("  mosaïque : navigation du journal"));
      c.out(Format(Tr("  mosaïque : {0} pings placés sur {1}, pixel {2} m, {3} × {4} pixels, route {5} km"),
                   {std::to_string(mi.used), std::to_string(mi.pings), Fixed(mi.pixel, "%.2f"),
                    std::to_string(mos.width), std::to_string(mos.height), Fixed(mi.lengthKm, "%.2f")}));
      for (const auto& w : warnings) c.out(Format(Tr("  AVERTISSEMENT : {0}"), {w}));
      c.out(Format(Tr("  mosaïque : {0}"), {tif}));
    }
    // sondes et attributs de fond (T14f)
    SoundingReport snd;
    if (cmd.soundings) {
      std::vector<std::string> warnings;
      std::string serr;
      c.out(Tr("  sondes et attributs de fond…"));
      if (!BuildSoundings(td, c.hbVersion, s, rn, path, log, logSha, r, hbj, snd, warnings, serr)) {
        c.err(Format(Tr("journal {0} : sondes impossibles : {1}"), {name, serr}));
        code = kFail;
        continue;
      }
      if (snd.navigation == "hydrobridge")
        c.out(Format(Tr("  sondes : navigation de HydroBridge, bras de levier avant {0} m, tribord {1} m, bas {2} m ({3})"),
                     {Meters(snd.lever[0]), Meters(snd.lever[1]), Meters(snd.lever[2]),
                      SourceText(snd.leverSource, snd.leverKey, "--levier")}));
      else
        c.out(Tr("  sondes : position du journal"));
      if (std::isfinite(snd.immersionM))
        c.out(Format(Tr("  sondes : immersion du transducteur {0} m ({1}), sous la surface"),
                     {Fixed(snd.immersionM, "%.2f"), SourceText(snd.immersionSource, snd.immersionKey, "--immersion")}));
      for (const auto& st : snd.streams) {
        const auto& ch = st.ch;
        c.out(Format(Tr("  sondes voie {0} ({1} kHz) : {2} sondes, {3} avec attributs de fond ; fond lu sur l'image : "
                        "{4} en désaccord avec l'écran, {5} sans saut net"),
                     {std::to_string(ch.chan), st.fkhz > 0 ? std::to_string(st.fkhz) : std::string("?"),
                      std::to_string(st.soundings), std::to_string(st.attributes), std::to_string(ch.disagree),
                      std::to_string(ch.noPick)}));
        const auto slope = [](const sonar::DepthSlope& d) -> std::string {
          if (d.sigmaDb < 0) return Tr("non mesurable");
          const std::string v = Format(Tr("{0} ± {1} dB par décade"), {Fixed(d.slopeDb, "%+.2f"), Fixed(d.sigmaDb, "%.2f")});
          return d.known ? Format(Tr("corrigée ({0})"), {v}) : Format(Tr("non significative ({0}), rien de corrigé"), {v});
        };
        if (ch.chan == sonar::kChanDownScan)
          c.out(Format(Tr("  normalisation selon la profondeur, voie {0} (référence {1} m) : bi {2}"),
                       {std::to_string(ch.chan), Fixed(ch.refDepthM, "%.2f"), slope(ch.bi)}));
        else
          c.out(Format(Tr("  normalisation selon la profondeur, voie {0} (référence {1} m) : bi {2} ; e1 {3} ; e2 {4} "
                          "({5} pings avec le double écho dans l'échelle)"),
                       {std::to_string(ch.chan), Fixed(ch.refDepthM, "%.2f"), slope(ch.bi), slope(ch.e1),
                        slope(ch.e2), std::to_string(ch.e2InRange)}));
      }
      for (const auto& w : warnings) c.out(Format(Tr("  AVERTISSEMENT : {0}"), {w}));
      c.out(Format(Tr("  sondes : {0}"), {hbj}));
    }
    std::string werr;
    if (!bathycore::util::WriteFileReplace(
            out, SonarRecipeJson(c, s, rn, path, log, lp, r, ro, simulated, cmd.mosaic ? &mos : nullptr,
                                 cmd.soundings ? &snd : nullptr, reuse ? &old : nullptr, td), werr)) {
      c.err(Format(Tr("écriture impossible de {0} : {1}"), {out, werr}));
      code = kFail;
      continue;
    }
    c.out(Format(Tr("  recette : {0}"), {out}));
    if (cmd.classes > 0) {
      service::SeabedLogInput in{stem, name, path, bathycore::util::Json()};
      std::string text, perr;
      if (bathycore::util::ReadWholeFile(out, text) && bathycore::util::Json::Parse(text, in.recipe, perr))
        toClassify.push_back(std::move(in));
    }
  }
  if (!toClassify.empty() && !ClassifyLogs(cmd, c, outDir, rn, std::move(toClassify))) code = kFail;
  if (rn.simulated) c.out(Tr("SIMULATION : données simulées (HydroSim)"));
  return code;
}

// ---------------------------------------------------------------- mosaïque en direct sur relecture (T19b)
bool PrepareLiveSonar(const RawSessionInfo& s, const service::ReplayNavigationResult& rn, const std::string& logPath,
                      const std::string& configPath, LiveSonarPrep& out, std::string& err) {
  out = LiveSonarPrep();
  sonar::SonarLog log;
  sonar::LogPings lp;
  if (!log.Open(logPath, err) || !log.BuildIndex(err) || !sonar::ReadLogPings(log, lp)) {
    if (err.empty()) err = Tr("Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD, XTF, EdgeTech JSF)");
    return false;
  }
  const std::string name = bathycore::util::U8Path(logPath).filename().u8string();
  const std::string logSha = sonar::SonarLogSha256(logPath);
  if (logSha.empty()) {
    err = Format(Tr("introuvable : {0}"), {logPath});
    return false;
  }
  // recette « sonar » du journal dans le dossier de la session (celle de `sonar`) : recalage, bras de levier, pas
  std::string stem = bathycore::util::U8Path(logPath).stem().u8string();
  if (rn.simulated) stem += "_SIMULATION";
  const std::string dir = s.files.empty() ? std::string()
                                          : (bathycore::util::U8Path(s.files.front()).parent_path() / "sonar").u8string();
  const std::string recipe = dir.empty() ? std::string() : (bathycore::util::U8Path(dir) / (stem + ".sonar.json")).u8string();
  sonar::TimeAlignResult r;
  sonar::TimeAlignOptions ro;
  bathycore::util::Json j;
  std::string rerr;
  if (!recipe.empty() && bathycore::util::FileSize(recipe) >= 0 && LoadSonarRecipe(recipe, s.sessionId, logSha, r, ro, j, rerr)) {
    out.recipe = recipe;
  } else {
    std::vector<sonar::RefNavPoint> nav;
    std::vector<sonar::RefDepthSeries> depths;
    SonarReferences(rn.nav, rn.soundings, rn.streams, s.sources, nav, depths);
    r = sonar::AlignLogTime(lp, nav, depths, ro);
    j = bathycore::util::Json();
  }
  out.alignment = r;
  service::SonarLiveSetup& o = out.setup;
  o.logPath = logPath;
  o.logName = name;
  o.productId = service::StableUuid("hydrobridge/mosaic/" + s.sessionId + "/" + logSha);  // celui de `sonar --mosaique`
  o.simulated = rn.simulated;
  o.hbNavigation = r.hbNavigation;
  o.align = r;
  if (r.hbNavigation) o.track = TrackOf(rn);
  else out.warnings.push_back(Tr("recalage impossible : mosaïque placée avec la navigation du journal"));
  // bras de levier : celui de la recette, sinon écran ou sondeur du registre (comme `sonar`)
  double lever[3] = {0, 0, 0};
  std::string source;
  if (!out.recipe.empty() && service::SonarRecipeLever(j, lever, source)) {
    out.leverSource = "recipe";
  } else {
    SonarCommand cmd;
    cmd.configPath = configPath;
    std::string from;
    const std::vector<app::DisplaySetting> displays = DisplaysOf(cmd, s, from);
    Transducer td;
    if (!ChooseTransducer(cmd, s, displays, from, r, td, err)) return false;
    for (int k = 0; k < 3; ++k) lever[k] = td.lever[static_cast<size_t>(k)];
    out.leverSource = td.leverSource.empty() ? "none" : td.leverSource;
    out.leverKey = td.leverKey;
    if (td.leverSource.empty() && r.hbNavigation)
      out.warnings.push_back(Tr("bras de levier du transducteur inconnu (--levier) : mosaïque placée au point de "
                                "position GNSS"));
  }
  if (r.hbNavigation)
    for (int k = 0; k < 3; ++k) o.live.lever[k] = lever[k];
  for (int k = 0; k < 3; ++k) out.lever[static_cast<size_t>(k)] = o.live.lever[k];
  // pas : celui de la mosaïque de post-traitement s'il y en a une (mêmes pixels), sinon automatique
  if (j["mosaic"]["pixel_m"].type() == bathycore::util::Json::Number) o.live.pixel = j["mosaic"]["pixel_m"].num();
  return true;
}

std::vector<std::string> LiveSonarLines(const LiveSonarPrep& p) {
  std::vector<std::string> l;
  const sonar::TimeAlignResult& r = p.alignment;
  if (!p.recipe.empty()) l.push_back(Format(Tr("  recalage repris de la recette {0}"), {p.recipe}));
  l.push_back(Format(Tr("  recalage : {0}"), {MethodText(r)}));
  if (r.hbNavigation) {
    if (r.driftKnown)
      l.push_back(Format(Tr("  heure GNSS = heure du journal {0} s, dérive {1} ppm"),
                         {Fixed(r.offsetS, "%+.3f"), Fixed(r.driftPpm, "%+.1f")}));
    else
      l.push_back(Format(Tr("  heure GNSS = heure du journal {0} s, dérive non mesurée"), {Fixed(r.offsetS, "%+.3f")}));
    const std::string src = p.leverSource == "recipe" ? Tr("recette du journal") : SourceText(p.leverSource, p.leverKey, "--levier");
    l.push_back(Format(Tr("  mosaïque : navigation de HydroBridge, bras de levier avant {0} m, tribord {1} m, bas {2} m ({3})"),
                       {Meters(p.lever[0]), Meters(p.lever[1]), Meters(p.lever[2]), src}));
  } else {
    l.push_back(Tr("  mosaïque : navigation du journal"));
  }
  for (const auto& w : p.warnings) l.push_back(Format(Tr("  AVERTISSEMENT : {0}"), {w}));
  return l;
}

}  // namespace hb::cli
