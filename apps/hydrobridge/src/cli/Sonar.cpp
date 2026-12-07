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

#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <system_error>

namespace hb::cli {

namespace fs = std::filesystem;
namespace sonar = bathycore::sonar;
using bathycore::util::Format;
using bathycore::util::JsonWriter;
using bathycore::util::Tr;

namespace {

constexpr int kOk = 0, kFail = 1;
constexpr const char* kSonarRecipeVersion = "0.1";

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
                            const sonar::TimeAlignResult& r, const sonar::TimeAlignOptions& o, bool simulated) {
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
  w.endObject();
  return w.str() + "\n";
}

}  // namespace

void HelpSonar(const CliContext& c) {
  c.out(Tr("usage : hydrobridge sonar <dossier de session | brut .hbr.mcap> <journal .sl2 | .sl3>… [--decalage <s>]"));
  c.out(Tr("        [--sortie <dossier>] [--remplacer]"));
  c.out(Tr("  recale l'heure de chaque journal d'écran sur la navigation enregistrée par HydroBridge (profondeurs"));
  c.out(Tr("  envoyées par l'écran sur le NMEA, sinon route, sinon heure du journal) et l'écrit dans une recette"));
  c.out(Tr("  « sonar » ; recalage impossible : navigation du journal, avec un avertissement ; le journal et le brut"));
  c.out(Tr("  ne sont jamais modifiés"));
  c.out(Tr("  --decalage <s>       impose le décalage : heure GNSS = heure du journal + s"));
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
    const sonar::TimeAlignResult r = sonar::AlignLogTime(lp, nav, depths, o);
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
                   {Fixed(r.u95S, "%.3f"), std::to_string(r.windows), Fixed(o.windowS, "%.0f"),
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
    // recette « sonar » : <journal sans extension>[_SIMULATION].sonar.json (simulé : comme l'export CSV, Q28)
    std::string stem = bathycore::util::U8Path(path).stem().u8string();
    const bool simulated = rn.simulated;
    if (simulated) stem += "_SIMULATION";
    const std::string out = (bathycore::util::U8Path(outDir) / (stem + ".sonar.json")).u8string();
    if (bathycore::util::FileSize(out) >= 0 && !cmd.replace) {
      c.err(Format(Tr("une recette de ce journal existe déjà : {0} (--remplacer pour la remplacer)"), {out}));
      code = kFail;
      continue;
    }
    std::string werr;
    if (!bathycore::util::WriteFileReplace(out, SonarRecipeJson(c, s, rn, path, log, lp, r, o, simulated), werr)) {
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
