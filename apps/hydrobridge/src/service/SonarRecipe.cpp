// OpenBathy - HydroBridge : lecture des recettes « sonar » (hydrobridge sonar), commune à la commande et au service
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

#include "service/SonarRecipe.h"

namespace hb::service {

namespace sonar = bathycore::sonar;

namespace {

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

}  // namespace

bool ParseSonarAlignment(const bathycore::util::Json& j, sonar::TimeAlignResult& r, sonar::TimeAlignOptions& o) {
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
  const auto& sl = op["sensor_lever_arm_m"];  // T19g (A-VALIDER Q63 b)
  if (sl.isArray() && sl.size() == 3) {
    o.sensorLever = true;
    for (size_t i = 0; i < 3; ++i) o.sensorLeverM[i] = sl[i].num();
  }
  return ok;
}

bool SonarRecipeLever(const bathycore::util::Json& j, double lever[3], std::string& source) {
  for (const char* k : {"soundings", "mosaic"}) {
    const auto& p = j[k];
    if (!p.isObject()) continue;
    const std::string s = p["lever_arm_source"].str();
    const auto& a = p["lever_arm_m"];
    if (s.empty() || s == "none" || s == "log" || !a.isArray() || a.size() != 3) continue;
    for (size_t i = 0; i < 3; ++i) lever[i] = a[i].num();
    source = s;
    return true;
  }
  return false;
}

}  // namespace hb::service
