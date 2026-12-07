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
#include "cli/Journal.h"
#include "cli/RawSession.h"
#include "service/Service.h"

#include "bathycore/geo/GeoTiffWriter.h"
#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/SideScan.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Number.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <system_error>

namespace hb::cli {

namespace fs = std::filesystem;
namespace sonar = bathycore::sonar;
using bathycore::util::Format;
using bathycore::util::JsonWriter;
using bathycore::util::Tr;

namespace {

constexpr int kOk = 0, kFail = 1;
// 0.2 (T14d) : objet « mosaic » quand la mosaïque est calculée ; le reste inchangé
constexpr const char* kSonarRecipeVersion = "0.2";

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

// Recette « sonar » (JSON, clés anglaises) : versions, session, journal (taille, empreinte), recalage, réglages.
// Textes des avertissements en français (langue de référence des fichiers).
std::string SonarRecipeJson(const CliContext& c, const RawSessionInfo& s, const service::ReplayNavigationResult& rn,
                            const std::string& logPath, const sonar::SonarLog& log, const sonar::LogPings& lp,
                            const sonar::TimeAlignResult& r, const sonar::TimeAlignOptions& o, bool simulated,
                            const MosaicReport* mos) {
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
  w.key("size").value(static_cast<int64_t>(log.FileSize()));
  w.key("sha256").value(bathycore::util::Sha256::OfFile(logPath));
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
  w.key("min_window_pings").value(o.minWindowPings).key("max_gap_s").value(o.maxGapS).endObject();
  if (mos) {  // T14d : mosaïque du sonar latéral
    const auto& i = mos->info;
    w.key("mosaic").beginObject().key("file").value(mos->file).key("sha256").value(mos->sha256);
    w.key("format").value("geotiff-8bit-wgs84").key("navigation").value(mos->navigation);
    w.key("lever_arm_m").beginArray();
    for (double v : mos->lever) w.value(v);
    w.endArray().key("lever_arm_source").value(mos->leverSource);
    if (!mos->leverKey.empty()) w.key("lever_arm_sounder").value(mos->leverKey);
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
  }
  w.endObject();
  return w.str() + "\n";
}

// Clé stable → valeur (recette relue) ; false si la clé est inconnue
bool MethodOfKey(const std::string& k, sonar::AlignMethod& m) {
  for (auto v : {sonar::AlignMethod::kNone, sonar::AlignMethod::kDepth, sonar::AlignMethod::kTrack,
                 sonar::AlignMethod::kLogTime, sonar::AlignMethod::kForced, sonar::AlignMethod::kLogNav})
    if (k == sonar::AlignMethodKey(v)) {
      m = v;
      return true;
    }
  return false;
}
bool IssueOfKey(const std::string& k, sonar::AlignIssue& i) {
  for (auto v : {sonar::AlignIssue::kNone, sonar::AlignIssue::kNoData, sonar::AlignIssue::kNoOverlap,
                 sonar::AlignIssue::kNoSignal, sonar::AlignIssue::kInconsistent, sonar::AlignIssue::kUncertain})
    if (k == sonar::AlignIssueKey(v)) {
      i = v;
      return true;
    }
  return false;
}
bool NoteOfKey(const std::string& k, sonar::AlignNoteCode& c) {
  for (auto v : {sonar::AlignNoteCode::kFallback, sonar::AlignNoteCode::kLogTimeUnchecked,
                 sonar::AlignNoteCode::kForcedDiffers, sonar::AlignNoteCode::kDepthTrackDiffer,
                 sonar::AlignNoteCode::kDateUnknown})
    if (k == sonar::AlignNoteKey(v)) {
      c = v;
      return true;
    }
  return false;
}

// Recalage et réglages d'une recette « sonar » déjà écrite (T14d : la mosaïque reprend son recalage) ; refusée si
// elle vient d'une autre session ou d'un autre journal (empreinte)
bool LoadSonarRecipe(const std::string& path, const std::string& sessionId, const std::string& logSha,
                     sonar::TimeAlignResult& r, sonar::TimeAlignOptions& o, std::string& err) {
  std::string text, perr;
  bathycore::util::Json j;
  if (!bathycore::util::ReadWholeFile(path, text) || !bathycore::util::Json::Parse(text, j, perr) ||
      j["format"].str() != "hydrobridge-sonar/1") {
    err = Format(Tr("recette illisible : {0}"), {path});
    return false;
  }
  if (j["session"].str() != sessionId || j["log"]["sha256"].str() != logSha) {
    err = Format(Tr("la recette {0} est celle d'une autre session ou d'un autre journal (--remplacer pour la refaire)"),
                 {path});
    return false;
  }
  const auto& al = j["alignment"];
  r = sonar::TimeAlignResult();
  bool ok = MethodOfKey(al["method"].str(), r.method);
  r.source = al["source"].str();
  r.hbNavigation = al["hb_navigation"].boolean();
  r.refUs = static_cast<int64_t>(al["origin_log_us"].integer());
  r.offsetS = al["offset_s"].num();
  r.driftPpm = al["drift_ppm"].num();
  r.driftKnown = al["drift_known"].boolean();
  r.u95S = al["u95_s"].isNull() ? -1.0 : al["u95_s"].num(-1);
  r.scatterS = al["scatter_s"].num();
  r.windows = static_cast<int>(al["windows"].integer());
  r.pings = static_cast<int>(al["pings"].integer());
  for (const auto& w : al["warnings"].items()) {
    sonar::AlignNote n;
    ok = NoteOfKey(w["code"].str(), n.code) && ok;
    if (w.has("issue")) ok = IssueOfKey(w["issue"].str(), n.issue) && ok;
    n.value = w["value"].num();
    r.notes.push_back(n);
  }
  for (const auto& t : al["trials"].items()) {
    sonar::AlignTrial a;
    ok = MethodOfKey(t["method"].str(), a.method) && IssueOfKey(t["issue"].str(), a.issue) && ok;
    a.source = t["source"].str();
    a.accepted = t["accepted"].boolean();
    if (t.has("u95_s")) {
      a.offsetS = t["offset_mid_s"].num();
      a.driftPpm = t["drift_ppm"].num();
      a.u95S = t["u95_s"].num();
      a.scatterS = t["scatter_s"].num();
      a.windows = static_cast<int>(t["windows"].integer());
      a.pings = static_cast<int>(t["pings"].integer());
    }
    r.trials.push_back(a);
  }
  const auto& op = j["options"];
  o = sonar::TimeAlignOptions();
  o.forced = !op["forced_offset_s"].isNull();
  if (o.forced) o.forcedOffsetS = op["forced_offset_s"].num();
  o.searchS = op["search_s"].num(o.searchS);
  o.windowS = op["window_s"].num(o.windowS);
  o.maxU95S = op["max_u95_s"].num(o.maxU95S);
  o.maxScatterS = op["max_scatter_s"].num(o.maxScatterS);
  o.logTimeCheckM = op["log_time_check_m"].num(o.logTimeCheckM);
  o.minWindowPings = static_cast<int>(op["min_window_pings"].integer(o.minWindowPings));
  o.maxGapS = op["max_gap_s"].num(o.maxGapS);
  if (!ok) err = Format(Tr("recette illisible : {0}"), {path});
  return ok;
}

std::string Meters(double v) { return Fixed(v, "%+.2f"); }

// Mosaïque du sonar latéral d'un journal (T14d) : navigation de HydroBridge à l'heure recalée (repli : navigation du
// journal), bras de levier de l'option, sinon du sondeur du registre qui a servi au recalage (même transducteur),
// sinon nul avec un avertissement (A-VALIDER Q48 d : l'estimation sur les lignes de sens opposés s'est montrée
// fausse sur le set aux cibles) ; GeoTIFF écrit dans `tif`. false et `err` si impossible.
bool BuildMosaic(const SonarCommand& cmd, const RawSessionInfo& s, const service::ReplayNavigationResult& rn,
                 const std::string& logPath, const sonar::TimeAlignResult& r, const std::string& tif,
                 MosaicReport& rep, std::vector<std::string>& warnings, std::string& err) {
  sonar::SideScanOptions so;
  so.pixel = cmd.pixelM;
  so.keepTrack = false;
  rep = MosaicReport();
  rep.pixelAsked = cmd.pixelM;
  std::unique_ptr<sonar::PingNavigation> nav;
  if (r.hbNavigation) {
    std::vector<sonar::TrackPoint> pts;
    pts.reserve(rn.nav.size());
    for (const auto& p : rn.nav) {
      if (p.state >= 2 || p.systemTime) continue;  // rejetés ou sans heure GNSS (comme le recalage)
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
    nav = std::make_unique<sonar::TrackNavigation>(std::move(pts), r);
    rep.navigation = "hydrobridge";
    // bras de levier : option, sinon sondeur du registre qui a servi au recalage (profondeurs de l'écran)
    if (cmd.leverGiven) {
      rep.lever = cmd.lever;
      rep.leverSource = "option";
    } else {
      auto it = r.method == sonar::AlignMethod::kDepth ? s.recipe.offset.find(r.source) : s.recipe.offset.end();
      if (it != s.recipe.offset.end()) {
        rep.lever = it->second;
        rep.leverSource = "registry";
        rep.leverKey = r.source;
      }
    }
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
  c.out(Tr("usage : hydrobridge sonar <dossier de session | brut .hbr.mcap> <journal .sl2 | .sl3>… [--decalage <s>]"));
  c.out(Tr("        [--mosaique [--levier <avant;tribord;bas>] [--pixel <m>]] [--sortie <dossier>] [--remplacer]"));
  c.out(Tr("  recale l'heure de chaque journal d'écran sur la navigation enregistrée par HydroBridge (profondeurs"));
  c.out(Tr("  envoyées par l'écran sur le NMEA, sinon route, sinon heure du journal) et l'écrit dans une recette"));
  c.out(Tr("  « sonar » ; recalage impossible : navigation du journal, avec un avertissement ; le journal et le brut"));
  c.out(Tr("  ne sont jamais modifiés"));
  c.out(Tr("  --decalage <s>       impose le décalage : heure GNSS = heure du journal + s"));
  c.out(Tr("  --mosaique           mosaïque du sonar latéral placée avec la navigation de HydroBridge (cap compas,"));
  c.out(Tr("                       roulis, bras de levier), écrite en GeoTIFF à côté de la recette ; reprend le"));
  c.out(Tr("                       recalage d'une recette existante"));
  c.out(Tr("  --levier <a;t;b>     transducteur de l'écran par rapport au point de position GNSS (m : avant,"));
  c.out(Tr("                       tribord, bas) ; par défaut : celui du sondeur du registre qui a servi au"));
  c.out(Tr("                       recalage, sinon nul (avertissement)"));
  c.out(Tr("  --pixel <m>          pas de la mosaïque (par défaut : portée / 400, de 0,1 à 1 m)"));
  c.out(Tr("  --sortie <dossier>   dossier des recettes (par défaut : <session>/sonar)"));
  c.out(Tr("  --remplacer          remplace la recette du même journal déjà dans ce dossier"));
}

void SonarReferences(const std::vector<process::RecipeNavPoint>& nav,
                     const std::vector<bathycore::model::Sounding>& soundings,
                     const std::vector<process::RecipeStream>& streams,
                     const std::vector<process::RecipeSource>& sources, std::vector<sonar::RefNavPoint>& refNav,
                     std::vector<sonar::RefDepthSeries>& refDepths) {
  refNav.clear();
  refDepths.clear();
  std::vector<std::pair<int64_t, double>> heave;  // pilonnement connu (µs, m, + vers le haut)
  for (const auto& p : nav) {
    if (p.state >= 2 || p.systemTime) continue;  // rejetées ou sans heure GNSS : pas de référence
    refNav.push_back({p.utcNs / 1000, p.lat, p.lon});
    if (p.hasHeave) heave.push_back({p.utcNs / 1000, p.heaveM});
  }
  // pilonnement à l'instant t (interpolé entre deux points de la piste espacés d'au plus 1 s), 0 sinon
  const auto heaveAt = [&](int64_t t) {
    auto it = std::lower_bound(heave.begin(), heave.end(), std::make_pair(t, -1e300));
    if (it == heave.end() || it == heave.begin()) return (it != heave.end() && it->first == t) ? it->second : 0.0;
    const auto& b = *it;
    const auto& a = *(it - 1);
    if (b.first - a.first > 1000000) return 0.0;
    const double w = double(t - a.first) / double(b.first - a.first);
    return a.second + w * (b.second - a.second);
  };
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
  int code = kOk;
  for (const std::string& path : cmd.logs) {
    sonar::SonarLog log;
    std::string lerr;
    sonar::LogPings lp;
    if (!log.Open(path, lerr) || !log.BuildIndex(lerr) || !sonar::ReadLogPings(log, lp)) {
      if (lerr.empty()) lerr = Tr("Journal sonar non reconnu (formats SL2 et SL3)");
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
    // recette « sonar » : <journal sans extension>[_SIMULATION].sonar.json (simulé : comme l'export CSV, Q28) ;
    // mosaïque (T14d) : <journal sans extension>[_SIMULATION].mosaique.tif, dans le même dossier
    std::string stem = bathycore::util::U8Path(path).stem().u8string();
    const bool simulated = rn.simulated;
    if (simulated) stem += "_SIMULATION";
    const std::string out = (bathycore::util::U8Path(outDir) / (stem + ".sonar.json")).u8string();
    const std::string tif = (bathycore::util::U8Path(outDir) / (stem + ".mosaique.tif")).u8string();
    const bool recipeExists = bathycore::util::FileSize(out) >= 0;
    if (cmd.mosaic && bathycore::util::FileSize(tif) >= 0 && !cmd.replace) {
      c.err(Format(Tr("une mosaïque de ce journal existe déjà : {0} (--remplacer pour la remplacer)"), {tif}));
      code = kFail;
      continue;
    }
    if (recipeExists && !cmd.replace && (!cmd.mosaic || cmd.forced)) {
      c.err(Format(Tr("une recette de ce journal existe déjà : {0} (--remplacer pour la remplacer)"), {out}));
      code = kFail;
      continue;
    }
    // recalage : repris de la recette existante (--mosaique), sinon calculé
    sonar::TimeAlignResult r;
    sonar::TimeAlignOptions ro = o;
    const bool reuse = cmd.mosaic && recipeExists && !cmd.replace;
    if (reuse) {
      std::string rerr;
      if (!LoadSonarRecipe(out, s.sessionId, bathycore::util::Sha256::OfFile(path), r, ro, rerr)) {
        c.err(rerr);
        code = kFail;
        continue;
      }
      c.out(Format(Tr("  recalage repris de la recette {0}"), {out}));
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
    // mosaïque (T14d)
    MosaicReport mos;
    if (cmd.mosaic) {
      std::vector<std::string> warnings;
      std::string merr;
      c.out(Tr("  mosaïque du sonar latéral…"));
      if (!BuildMosaic(cmd, s, rn, path, r, tif, mos, warnings, merr)) {
        c.err(Format(Tr("journal {0} : mosaïque impossible : {1}"), {name, merr}));
        code = kFail;
        continue;
      }
      const auto& mi = mos.info;
      if (mos.navigation == "hydrobridge")
        c.out(Format(Tr("  mosaïque : navigation de HydroBridge, bras de levier avant {0} m, tribord {1} m, bas {2} m ({3})"),
                     {Meters(mos.lever[0]), Meters(mos.lever[1]), Meters(mos.lever[2]),
                      mos.leverSource == "option"     ? Tr("option --levier")
                      : mos.leverSource == "registry" ? Format(Tr("sondeur {0} du registre"), {mos.leverKey})
                                                      : Tr("inconnu")}));
      else
        c.out(Tr("  mosaïque : navigation du journal"));
      c.out(Format(Tr("  mosaïque : {0} pings placés sur {1}, pixel {2} m, {3} × {4} pixels, route {5} km"),
                   {std::to_string(mi.used), std::to_string(mi.pings), Fixed(mi.pixel, "%.2f"),
                    std::to_string(mos.width), std::to_string(mos.height), Fixed(mi.lengthKm, "%.2f")}));
      for (const auto& w : warnings) c.out(Format(Tr("  AVERTISSEMENT : {0}"), {w}));
      c.out(Format(Tr("  mosaïque : {0}"), {tif}));
    }
    std::string werr;
    if (!bathycore::util::WriteFileReplace(
            out, SonarRecipeJson(c, s, rn, path, log, lp, r, ro, simulated, cmd.mosaic ? &mos : nullptr), werr)) {
      c.err(Format(Tr("écriture impossible de {0} : {1}"), {out, werr}));
      code = kFail;
      continue;
    }
    c.out(Format(Tr("  recette : {0}"), {out}));
  }
  if (rn.simulated) c.out(Tr("SIMULATION : données simulées (HydroSim)"));
  return code;
}

}  // namespace hb::cli
