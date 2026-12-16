// OpenBathy - libs/sonar : recalage de l'heure d'un journal sonar sur la navigation GNSS (T14c)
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

#include "bathycore/sonar/TimeAlign.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/Text.h"

namespace bathycore::sonar {

using util::Format;
using util::Tr;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
constexpr double kGradHalfS = 1.0;      // pente lissée : différence sur ± 1 s
constexpr double kTrim = 0.8;           // moyenne tronquée de la recherche grossière : 80 % des écarts
constexpr double kWindowSearchS = 3.0;  // fenêtre : décalage cherché à ± 3 s du décalage global (dérive comprise)
constexpr double kMaxWindowSigmaS = 0.5;  // fenêtre sans assez de variation au-delà
constexpr double kOutlierZ = 5.0;
constexpr double kDriftZ = 3.0;      // dérive retenue au-delà de 3 écarts-types

// Série de référence à une ou deux composantes, temps en secondes depuis l'origine commune
struct Series {
  std::vector<double> t, x, y;  // y vide : profondeur seulement
  bool two() const { return !y.empty(); }
};

// Valeur interpolée à l'instant `tq` ; false hors de la série ou entre deux points trop espacés
bool Interp(const Series& s, double tq, double maxGap, double& vx, double& vy) {
  const auto& t = s.t;
  if (t.empty() || tq < t.front() || tq > t.back()) return false;
  size_t j = static_cast<size_t>(std::upper_bound(t.begin(), t.end(), tq) - t.begin());
  if (j >= t.size()) j = t.size() - 1;
  const size_t i = j == 0 ? 0 : j - 1;
  const double dt = t[j] - t[i];
  if (dt > maxGap) return false;
  const double w = dt > 0 ? (tq - t[i]) / dt : 0.0;
  vx = s.x[i] + w * (s.x[j] - s.x[i]);
  vy = s.two() ? s.y[i] + w * (s.y[j] - s.y[i]) : 0.0;
  return true;
}

// Pente lissée (différence centrée sur ± kGradHalfS, raccourcie aux bords)
bool Slope(const Series& s, double tq, double maxGap, double& gx, double& gy) {
  double ax = 0, ay = 0, bx = 0, by = 0;
  for (double h = kGradHalfS; h >= 0.2; h *= 0.5) {
    if (Interp(s, tq - h, maxGap, ax, ay) && Interp(s, tq + h, maxGap, bx, by)) {
      gx = (bx - ax) / (2 * h);
      gy = (by - ay) / (2 * h);
      return true;
    }
  }
  return false;
}

double Median(std::vector<double> v) {
  if (v.empty()) return 0;
  const size_t m = v.size() / 2;
  std::nth_element(v.begin(), v.begin() + static_cast<long>(m), v.end());
  return v[m];
}

// Problème d'une méthode : pings du journal (temps relatifs, valeur), série de référence
struct Problem {
  std::vector<double> t;       // heure du journal des pings utiles (s depuis l'origine du journal)
  std::vector<double> px, py;  // profondeur (px), ou position est / nord (px, py) en m
  Series ref;                  // temps de la référence : s depuis l'origine de la référence
  bool depth = true;           // profondeurs (écart constant retiré) ; sinon positions
  double maxGap = 2;
};

// Écarts au décalage `d` sur les pings `idx` (tous si vide) ; `a` : carrés des écarts (biais retiré pour les
// profondeurs) ; rend le nombre de pings couverts
size_t Residuals(const Problem& p, double d, const std::vector<size_t>& idx, std::vector<double>& a) {
  a.clear();
  std::vector<double> r;
  const size_t n = idx.empty() ? p.t.size() : idx.size();
  for (size_t k = 0; k < n; ++k) {
    const size_t i = idx.empty() ? k : idx[k];
    double vx = 0, vy = 0;
    if (!Interp(p.ref, p.t[i] + d, p.maxGap, vx, vy)) continue;
    if (p.depth) {
      r.push_back(p.px[i] - vx);
    } else {
      const double ex = p.px[i] - vx, ey = p.py[i] - vy;
      a.push_back(ex * ex + ey * ey);
    }
  }
  if (p.depth) {
    const double m = Median(r);
    for (double x : r) a.push_back((x - m) * (x - m));
  }
  return a.size();
}

// Moyenne tronquée des carrés (recherche grossière) ; infinie si moins de la moitié des pings sont couverts
double Cost(const Problem& p, double d, const std::vector<size_t>& idx, size_t minCovered) {
  std::vector<double> a;
  const size_t n = Residuals(p, d, idx, a);
  if (n == 0 || n < minCovered) return kInf;
  const size_t keep = std::max<size_t>(1, static_cast<size_t>(static_cast<double>(n) * kTrim));
  std::nth_element(a.begin(), a.begin() + static_cast<long>(keep - 1), a.end());
  double s = 0;
  for (size_t i = 0; i < keep; ++i) s += a[i];
  return s / static_cast<double>(keep);
}

// Meilleur décalage sur [lo, hi] au pas `step`
double GridSearch(const Problem& p, double lo, double hi, double step, const std::vector<size_t>& idx,
                  size_t minCovered, double& best) {
  best = kInf;
  double bd = 0.5 * (lo + hi);
  const long n = static_cast<long>(std::floor((hi - lo) / step + 1e-9));
  for (long k = 0; k <= n; ++k) {
    const double d = lo + static_cast<double>(k) * step;
    const double c = Cost(p, d, idx, minCovered);
    if (c < best) {
      best = c;
      bd = d;
    }
  }
  return bd;
}

struct WindowFit {
  bool ok = false;
  double center = 0;  // heure du journal (s depuis l'origine)
  double offset = 0, sigma = 0;
  int pings = 0;
};

// Décalage d'une fenêtre : grille autour de `d0`, puis Gauss-Newton sur les pings retenus
WindowFit FitWindow(const Problem& p, const std::vector<size_t>& idx, double d0, int minPings) {
  WindowFit w;
  double bestCost = kInf;
  const size_t minCov = static_cast<size_t>(minPings);
  double d = GridSearch(p, d0 - kWindowSearchS, d0 + kWindowSearchS, 0.1, idx, minCov, bestCost);
  if (!std::isfinite(bestCost)) return w;
  d = GridSearch(p, d - 0.1, d + 0.1, 0.01, idx, minCov, bestCost);
  // pings retenus : écart au plus 3 fois l'écart médian (au carré : 9 fois), au décalage de la grille
  std::vector<size_t> in;
  {
    std::vector<double> a;
    std::vector<size_t> cov;
    std::vector<double> r;
    for (size_t i : idx) {
      double vx = 0, vy = 0;
      if (!Interp(p.ref, p.t[i] + d, p.maxGap, vx, vy)) continue;
      cov.push_back(i);
      if (p.depth) {
        r.push_back(p.px[i] - vx);
      } else {
        const double ex = p.px[i] - vx, ey = p.py[i] - vy;
        a.push_back(ex * ex + ey * ey);
      }
    }
    if (p.depth) {
      const double m = Median(r);
      for (double x : r) a.push_back((x - m) * (x - m));
    }
    const double lim = std::max(9.0 * Median(a), 1e-12);
    for (size_t k = 0; k < cov.size(); ++k)
      if (a[k] <= lim) in.push_back(cov[k]);
  }
  if (static_cast<int>(in.size()) < minPings) return w;
  double num = 0, den = 0, ss = 0;
  size_t n = 0;
  for (int iter = 0; iter < 10; ++iter) {
    std::vector<double> r, gx, gy, rx, ry;
    for (size_t i : in) {
      double vx = 0, vy = 0, sx = 0, sy = 0;
      if (!Interp(p.ref, p.t[i] + d, p.maxGap, vx, vy) || !Slope(p.ref, p.t[i] + d, p.maxGap, sx, sy)) continue;
      if (p.depth) {
        r.push_back(p.px[i] - vx);
        gx.push_back(sx);
      } else {
        rx.push_back(p.px[i] - vx);
        ry.push_back(p.py[i] - vy);
        gx.push_back(sx);
        gy.push_back(sy);
      }
    }
    n = gx.size();
    if (static_cast<int>(n) < minPings) return w;
    num = den = ss = 0;
    if (p.depth) {
      // r(d + Δ) ≈ r − g Δ ; Σ (r − r̄ − (g − ḡ) Δ)² minimal
      double rm = 0, gm = 0;
      for (size_t k = 0; k < n; ++k) {
        rm += r[k];
        gm += gx[k];
      }
      rm /= static_cast<double>(n);
      gm /= static_cast<double>(n);
      for (size_t k = 0; k < n; ++k) {
        num += (r[k] - rm) * (gx[k] - gm);
        den += (gx[k] - gm) * (gx[k] - gm);
        ss += (r[k] - rm) * (r[k] - rm);
      }
    } else {
      // e(d + Δ) ≈ e − V Δ ; Σ |e − V Δ|² minimal
      for (size_t k = 0; k < n; ++k) {
        num += rx[k] * gx[k] + ry[k] * gy[k];
        den += gx[k] * gx[k] + gy[k] * gy[k];
        ss += rx[k] * rx[k] + ry[k] * ry[k];
      }
    }
    if (den <= 1e-12) return w;
    double step = num / den;
    step = std::max(-0.5, std::min(0.5, step));
    d += step;
    if (std::fabs(step) < 1e-6) break;
  }
  // écart-type du décalage : σ des écarts / √(Σ pente²) (σ par composante pour les positions)
  const double dof = p.depth ? static_cast<double>(n) - 2.0 : 2.0 * static_cast<double>(n) - 1.0;
  if (dof <= 0 || den <= 0) return w;
  const double sigma = std::sqrt(ss / dof / den);
  if (!(sigma <= kMaxWindowSigmaS)) return w;
  double c = 0;
  for (size_t i : in) c += p.t[i];
  w.ok = true;
  w.center = c / static_cast<double>(in.size());
  w.offset = d;
  w.sigma = std::max(sigma, 1e-4);  // plancher : 0,1 ms (heure relative du journal à la ms)
  w.pings = static_cast<int>(n);
  return w;
}

struct LineFit {
  double a = 0, b = 0;           // décalage = a + b × t (t : s depuis l'origine du journal)
  double va = 0, vb = 0, cab = 0;
  double scatter = 0;
  bool slope = false;
  int windows = 0, pings = 0;
};

// Droite pondérée sur les fenêtres (`withDrift`), sinon décalage constant (moyenne pondérée) ; fenêtres en
// désaccord écartées (au plus 20 %) ; variances gonflées par χ²/ddl quand les fenêtres s'écartent plus que prévu
LineFit FitLine(std::vector<WindowFit> ws, bool withDrift) {
  LineFit f;
  const size_t maxDrop = ws.size() / 5;
  for (size_t drop = 0;; ++drop) {
    f = LineFit();
    const size_t n = ws.size();
    f.windows = static_cast<int>(n);
    for (const auto& w : ws) f.pings += w.pings;
    double S = 0, Sx = 0, Sxx = 0, Sy = 0, Sxy = 0;
    for (const auto& w : ws) {
      const double wt = 1.0 / (w.sigma * w.sigma);
      S += wt;
      Sx += wt * w.center;
      Sxx += wt * w.center * w.center;
      Sy += wt * w.offset;
      Sxy += wt * w.center * w.offset;
    }
    const double D = S * Sxx - Sx * Sx;
    f.slope = withDrift && n >= 2 && D > 0;
    if (f.slope) {
      f.a = (Sxx * Sy - Sx * Sxy) / D;
      f.b = (S * Sxy - Sx * Sy) / D;
      f.va = Sxx / D;
      f.vb = S / D;
      f.cab = -Sx / D;
    } else {
      f.a = Sy / S;
      f.va = 1.0 / S;
    }
    if (n == 1) return f;
    double chi2 = 0, sq = 0, worst = 0;
    size_t wi = 0;
    for (size_t k = 0; k < n; ++k) {
      const double res = ws[k].offset - f.a - f.b * ws[k].center;
      const double z = std::fabs(res) / ws[k].sigma;
      chi2 += z * z;
      sq += res * res;
      if (z > worst) {
        worst = z;
        wi = k;
      }
    }
    f.scatter = std::sqrt(sq / static_cast<double>(n));
    const size_t params = f.slope ? 2 : 1;
    if (n > params) {
      const double r = chi2 / static_cast<double>(n - params);
      if (r > 1) {
        f.va *= r;
        f.vb *= r;
        f.cab *= r;
      }
    }
    if (n < 4 || worst <= kOutlierZ || drop >= maxDrop) return f;
    ws.erase(ws.begin() + static_cast<long>(wi));
  }
}

double U95(const LineFit& f, double t0, double t1) {
  double m = 0;
  for (double t : {t0, t1}) m = std::max(m, f.va + 2 * t * f.cab + t * t * f.vb);
  return 1.96 * std::sqrt(std::max(0.0, m));
}

// Repère local (m) autour d'une origine : est, nord
struct Local {
  double lat0 = 0, lon0 = 0, kx = 0, ky = 0;
  explicit Local(double lat, double lon) : lat0(lat), lon0(lon) {
    constexpr double a = 6378137.0, e2 = 6.69437999014e-3;
    const double s = std::sin(lat * kDegToRad);
    const double w = std::sqrt(1 - e2 * s * s);
    const double rn = a / w, rm = a * (1 - e2) / (w * w * w);
    kx = rn * std::cos(lat * kDegToRad) * kDegToRad;
    ky = rm * kDegToRad;
  }
  void To(double lat, double lon, double& e, double& n) const {
    double dl = lon - lon0;
    if (dl > 180) dl -= 360;
    if (dl < -180) dl += 360;
    e = dl * kx;
    n = (lat - lat0) * ky;
  }
};

// Essai d'une méthode : décalage relatif (s) entre l'heure du journal (relative à son origine) et celle de la
// référence (relative à la sienne)
struct Estimate {
  AlignIssue issue = AlignIssue::kNoData;
  LineFit fit;
  double u95 = -1;
  bool accepted = false;
};

Estimate Run(const Problem& p, double lo, double hi, double logT0, double logT1, const TimeAlignOptions& o) {
  Estimate e;
  if (p.t.size() < static_cast<size_t>(o.minWindowPings) || p.ref.t.size() < 2) return e;
  // recherche grossière sur au plus 1500 pings répartis, au moins la moitié couverts
  std::vector<size_t> sub;
  const size_t step = std::max<size_t>(1, p.t.size() / 1500);
  for (size_t i = 0; i < p.t.size(); i += step) sub.push_back(i);
  const size_t minCov = std::max<size_t>(static_cast<size_t>(o.minWindowPings), sub.size() / 2);
  double best = kInf;
  const double coarse = (hi - lo) > 1300 ? 1.0 : 0.5;
  double d = GridSearch(p, lo, hi, coarse, sub, minCov, best);
  if (!std::isfinite(best)) {
    e.issue = AlignIssue::kNoOverlap;
    return e;
  }
  d = GridSearch(p, d - coarse, d + coarse, 0.05, sub, minCov, best);
  // fenêtres du journal
  std::vector<WindowFit> ws;
  size_t i = 0;
  while (i < p.t.size()) {
    const double end = p.t[i] + o.windowS;
    std::vector<size_t> idx;
    while (i < p.t.size() && p.t[i] < end) idx.push_back(i++);
    const WindowFit w = FitWindow(p, idx, d, o.minWindowPings);
    if (w.ok) ws.push_back(w);
  }
  if (ws.empty()) {
    e.issue = AlignIssue::kNoSignal;
    return e;
  }
  // dérive gardée seulement si elle se distingue du bruit (sinon décalage constant : une dérive d'horloge d'écran
  // de quelques dizaines de ppm est sans effet sur un journal court, une dérive bruitée y ferait plus de mal)
  e.fit = FitLine(ws, true);
  if (e.fit.slope && !(std::fabs(e.fit.b) > kDriftZ * std::sqrt(e.fit.vb))) e.fit = FitLine(ws, false);
  e.u95 = U95(e.fit, logT0, logT1);
  e.issue = AlignIssue::kNone;
  if (e.fit.windows >= 3 && e.fit.scatter > o.maxScatterS) e.issue = AlignIssue::kInconsistent;
  else if (!(e.u95 <= o.maxU95S)) e.issue = AlignIssue::kUncertain;
  e.accepted = e.issue == AlignIssue::kNone;
  return e;
}

}  // namespace

const char* AlignMethodKey(AlignMethod m) {
  switch (m) {
    case AlignMethod::kDepth: return "depth";
    case AlignMethod::kTrack: return "track";
    case AlignMethod::kLogTime: return "log_time";
    case AlignMethod::kForced: return "forced";
    case AlignMethod::kLogNav: return "log_nav";
    default: return "none";
  }
}

const char* AlignIssueKey(AlignIssue i) {
  switch (i) {
    case AlignIssue::kNoData: return "no_data";
    case AlignIssue::kNoOverlap: return "no_overlap";
    case AlignIssue::kNoSignal: return "no_signal";
    case AlignIssue::kInconsistent: return "inconsistent";
    case AlignIssue::kUncertain: return "uncertain";
    default: return "none";
  }
}

std::string AlignIssueText(AlignIssue i) {
  switch (i) {
    case AlignIssue::kNoData: return Tr("pas de données");
    case AlignIssue::kNoOverlap: return Tr("aucune donnée de la session à l'heure du journal");
    case AlignIssue::kNoSignal: return Tr("pas assez de variation (navire immobile ou fond plat ?)");
    case AlignIssue::kInconsistent: return Tr("fenêtres en désaccord (autre transducteur ou autre GPS ?)");
    case AlignIssue::kUncertain: return Tr("incertitude trop grande");
    default: return std::string();
  }
}

const char* AlignNoteKey(AlignNoteCode c) {
  switch (c) {
    case AlignNoteCode::kFallback: return "fallback";
    case AlignNoteCode::kLogTimeUnchecked: return "log_time_unchecked";
    case AlignNoteCode::kForcedDiffers: return "forced_differs";
    case AlignNoteCode::kDepthTrackDiffer: return "depth_track_differ";
    case AlignNoteCode::kDateUnknown: return "date_unknown";
    case AlignNoteCode::kSensorNoLever: return "sensor_no_lever";
  }
  return "";
}

namespace {
std::string Num(double v, int decimals) {
  char b[48];
  std::snprintf(b, sizeof b, "%.*f", decimals, v);
  return b;
}
}  // namespace

std::string AlignNoteText(const AlignNote& n) {
  switch (n.code) {
    case AlignNoteCode::kFallback:
      return Format(Tr("recalage impossible ({0}) : navigation du journal utilisée"), {AlignIssueText(n.issue)});
    case AlignNoteCode::kLogTimeUnchecked:
      return Format(Tr("heure du journal gardée sans mesure fine : positions du journal à {0} m de la navigation"),
                    {Num(n.value, 1)});
    case AlignNoteCode::kForcedDiffers:
      return Format(Tr("décalage imposé à {0} s du décalage mesuré"), {Num(n.value, 3)});
    case AlignNoteCode::kDepthTrackDiffer:
      return Format(Tr("profondeurs et route en désaccord de {0} s (GPS de l'écran en retard ou loin de l'antenne ?)"),
                    {Num(n.value, 3)});
    case AlignNoteCode::kDateUnknown:
      return Tr("date du journal inconnue : heure cherchée sur toute la session");
    case AlignNoteCode::kSensorNoLever:
      return Tr("positions du capteur : recalage décalé du bras de levier ; donner --levier");
  }
  return std::string();
}

int64_t TimeAlignResult::GnssUs(int64_t logUs) const {
  return logUs + static_cast<int64_t>(std::llround(OffsetAt(logUs) * 1e6));
}

double TimeAlignResult::OffsetAt(int64_t logUs) const {
  return offsetS + driftPpm * 1e-6 * static_cast<double>(logUs - refUs) * 1e-6;
}

bool ReadLogPings(const SonarLog& log, LogPings& out) {
  out = LogPings();
  const std::vector<uint16_t> chans = log.Channels();
  if (chans.empty()) return false;
  uint16_t ch = chans.front();
  for (uint16_t want : {uint16_t(0), uint16_t(2), uint16_t(1)})
    if (std::find(chans.begin(), chans.end(), want) != chans.end()) {
      ch = want;
      break;
    }
  out.channel = ch;
  out.dateKnown = log.StartDate() != 0;
  const auto& frames = log.Frames();
  for (uint32_t k : log.ChannelFrames(ch)) {
    const SonarFrame& fr = frames[k];
    LogPing p;
    p.tUs = out.dateKnown ? static_cast<int64_t>(log.UtcUs(fr)) : static_cast<int64_t>(fr.timeMs) * 1000;
    p.depthM = fr.DepthM();
    // position du navire quand la trame l'a (XTF), sinon celle de la trame (capteur pour XTF et JSF)
    if (fr.HasShipPosition()) {
      p.hasPosition = true;
      p.lat = fr.ShipLat();
      p.lon = fr.ShipLon();
    } else if (fr.HasPosition()) {
      p.hasPosition = true;
      p.lat = fr.Lat();
      p.lon = fr.Lon();
      p.sensor = fr.sensorPos;
      if (p.sensor) ++out.sensorPings;
    }
    out.pings.push_back(p);
  }
  return !out.pings.empty();
}

TimeAlignResult AlignLogTime(const LogPings& log, const std::vector<RefNavPoint>& nav,
                             const std::vector<RefDepthSeries>& depths, const TimeAlignOptions& o) {
  TimeAlignResult res;
  if (log.pings.empty()) {
    res.notes.push_back({AlignNoteCode::kFallback, 0, AlignIssue::kNoData});
    return res;
  }
  const int64_t logO = log.pings.front().tUs;
  res.refUs = logO;
  // origine des références : celle du journal si sa date est connue, sinon le début de la navigation
  int64_t refO = logO;
  if (!log.dateKnown) {
    refO = std::numeric_limits<int64_t>::max();
    if (!nav.empty()) refO = nav.front().tUs;
    for (const auto& s : depths)
      if (!s.points.empty()) refO = std::min(refO, s.points.front().tUs);
    if (refO == std::numeric_limits<int64_t>::max()) refO = logO;
    res.notes.push_back({AlignNoteCode::kDateUnknown, 0, AlignIssue::kNone});
  }
  const double base = static_cast<double>(refO - logO) * 1e-6;  // décalage = base + décalage relatif
  const double logT0 = 0, logT1 = static_cast<double>(log.pings.back().tUs - logO) * 1e-6;
  // plage de recherche (décalage relatif)
  double lo = -o.searchS, hi = o.searchS;
  if (!log.dateKnown) {
    double r0 = kInf, r1 = -kInf;
    if (!nav.empty()) {
      r0 = static_cast<double>(nav.front().tUs - refO) * 1e-6;
      r1 = static_cast<double>(nav.back().tUs - refO) * 1e-6;
    }
    for (const auto& s : depths)
      if (!s.points.empty()) {
        r0 = std::min(r0, static_cast<double>(s.points.front().tUs - refO) * 1e-6);
        r1 = std::max(r1, static_cast<double>(s.points.back().tUs - refO) * 1e-6);
      }
    if (r0 <= r1) {
      lo = r0 - logT1;
      hi = r1 - logT0;
    }
  }

  // positions : repère local autour du premier point de la navigation
  const LogPing* firstPos = nullptr;
  for (const auto& p : log.pings)
    if (p.hasPosition) {
      firstPos = &p;
      break;
    }
  Problem track;
  track.depth = false;
  track.maxGap = o.maxGapS;
  if (!nav.empty() && firstPos) {
    const Local loc(nav.front().lat, nav.front().lon);
    for (const auto& q : nav) {
      double e = 0, n = 0;
      loc.To(q.lat, q.lon, e, n);
      track.ref.t.push_back(static_cast<double>(q.tUs - refO) * 1e-6);
      track.ref.x.push_back(e);
      track.ref.y.push_back(n);
    }
    for (const auto& p : log.pings) {
      if (!p.hasPosition) continue;
      double e = 0, n = 0;
      loc.To(p.lat, p.lon, e, n);
      track.t.push_back(static_cast<double>(p.tUs - logO) * 1e-6);
      track.px.push_back(e);
      track.py.push_back(n);
    }
  }

  const auto trialOf = [&](AlignMethod m, const std::string& src, const Estimate& e) {
    AlignTrial t;
    t.method = m;
    t.source = src;
    t.accepted = e.accepted;
    t.issue = e.issue;
    if (e.issue != AlignIssue::kNoData && e.issue != AlignIssue::kNoOverlap && e.issue != AlignIssue::kNoSignal) {
      const double mid = 0.5 * (logT0 + logT1);
      t.offsetS = base + e.fit.a + e.fit.b * mid;
      t.driftPpm = e.fit.b * 1e6;
      t.u95S = e.u95;
      t.scatterS = e.fit.scatter;
      t.windows = e.fit.windows;
      t.pings = e.fit.pings;
    }
    return t;
  };

  // route : essayée d'abord (sans ambiguïté), elle resserre la recherche des profondeurs
  Estimate et;
  if (!track.t.empty() && !track.ref.t.empty()) et = Run(track, lo, hi, logT0, logT1, o);
  double dlo = lo, dhi = hi;
  if (et.issue != AlignIssue::kNoData && et.issue != AlignIssue::kNoOverlap && et.issue != AlignIssue::kNoSignal) {
    const double mid = et.fit.a + et.fit.b * 0.5 * (logT0 + logT1);
    dlo = std::max(lo, mid - 30.0);
    dhi = std::min(hi, mid + 30.0);
  }
  // profondeurs : chaque sondeur du brut ; le plus sûr des retenus
  const Estimate* bestDepth = nullptr;
  std::vector<Estimate> des(depths.size());
  for (size_t k = 0; k < depths.size(); ++k) {
    Problem pd;
    pd.depth = true;
    pd.maxGap = o.maxGapS;
    for (const auto& q : depths[k].points) {
      pd.ref.t.push_back(static_cast<double>(q.tUs - refO) * 1e-6);
      pd.ref.x.push_back(q.depthM);
    }
    for (const auto& p : log.pings) {
      if (!std::isfinite(p.depthM)) continue;
      pd.t.push_back(static_cast<double>(p.tUs - logO) * 1e-6);
      pd.px.push_back(p.depthM);
    }
    if (!pd.t.empty() && !pd.ref.t.empty()) des[k] = Run(pd, dlo, dhi, logT0, logT1, o);
    res.trials.push_back(trialOf(AlignMethod::kDepth, depths[k].name, des[k]));
    if (des[k].accepted && (!bestDepth || des[k].u95 < bestDepth->u95)) bestDepth = &des[k];
  }
  if (!track.t.empty()) res.trials.push_back(trialOf(AlignMethod::kTrack, std::string(), et));

  const auto take = [&](AlignMethod m, const std::string& src, const Estimate& e) {
    res.method = m;
    res.source = src;
    res.hbNavigation = true;
    res.offsetS = base + e.fit.a;  // à l'origine du journal (t = 0)
    res.driftPpm = e.fit.b * 1e6;
    res.driftKnown = e.fit.slope;
    res.u95S = e.u95;
    res.scatterS = e.fit.scatter;
    res.windows = e.fit.windows;
    res.pings = e.fit.pings;
  };
  if (bestDepth) {
    const size_t k = static_cast<size_t>(bestDepth - des.data());
    take(AlignMethod::kDepth, depths[k].name, *bestDepth);
    if (et.accepted) {
      const double mid = 0.5 * (logT0 + logT1);
      const double diff = (et.fit.a + et.fit.b * mid) - (bestDepth->fit.a + bestDepth->fit.b * mid);
      const double tol = std::max(0.1, std::hypot(et.u95, bestDepth->u95));
      if (std::fabs(diff) > tol) res.notes.push_back({AlignNoteCode::kDepthTrackDiffer, diff, AlignIssue::kNone});
    }
  } else if (et.accepted) {
    take(AlignMethod::kTrack, std::string(), et);
  } else {
    // heure du journal : gardée si les positions du journal sont proches de la navigation à cette heure
    // raison donnée : celle de la route si elle a été essayée, sinon celle du premier sondeur
    AlignIssue why = AlignIssue::kNoData;
    if (!track.t.empty()) why = et.issue;
    else if (!res.trials.empty()) why = res.trials.front().issue;
    bool kept = false;
    if (log.dateKnown && !track.t.empty()) {
      std::vector<double> a;
      const size_t n = Residuals(track, 0.0, {}, a);
      if (n > 0 && n * 2 >= track.t.size()) {
        const double med = std::sqrt(Median(a));
        if (med <= o.logTimeCheckM) {
          kept = true;
          res.method = AlignMethod::kLogTime;
          res.hbNavigation = true;
          res.offsetS = 0;
          res.driftPpm = 0;
          res.pings = static_cast<int>(n);
          res.notes.push_back({AlignNoteCode::kLogTimeUnchecked, med, AlignIssue::kNone});
        }
      } else if (why == AlignIssue::kNoData) {
        why = AlignIssue::kNoOverlap;
      }
    }
    if (!kept) {
      res.method = AlignMethod::kLogNav;
      res.hbNavigation = false;
      res.notes.push_back({AlignNoteCode::kFallback, 0, why});
    }
  }
  if (o.forced) {
    const bool measured = res.method == AlignMethod::kDepth || res.method == AlignMethod::kTrack;
    if (measured) {
      const double diff = o.forcedOffsetS - res.OffsetAt(log.pings[log.pings.size() / 2].tUs);
      if (std::fabs(diff) > std::max(0.1, res.u95S))
        res.notes.push_back({AlignNoteCode::kForcedDiffers, diff, AlignIssue::kNone});
    }
    // le repli n'a plus de raison d'être : décalage donné
    res.notes.erase(std::remove_if(res.notes.begin(), res.notes.end(),
                                   [](const AlignNote& n) {
                                     return n.code == AlignNoteCode::kFallback ||
                                            n.code == AlignNoteCode::kLogTimeUnchecked;
                                   }),
                    res.notes.end());
    res.method = AlignMethod::kForced;
    res.source.clear();
    res.hbNavigation = true;
    res.offsetS = o.forcedOffsetS;
    res.driftPpm = 0;
    res.driftKnown = false;
    res.u95S = -1;
    res.scatterS = 0;
    res.windows = 0;
  }
  return res;
}

}  // namespace bathycore::sonar
