// OpenBathy - libs/sonar : attributs de fond des journaux d'écran (bi, e1, e2), tâche T14f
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

#include "bathycore/sonar/BottomAttributes.h"

#include <algorithm>
#include <cmath>

#include "bathycore/sonar/SonarLog.h"

namespace bathycore::sonar {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kMinEnergy = 1e-6;    // énergie plancher (log des indices)
constexpr int kMinBlock = 5;           // points utiles d'un bloc
constexpr int64_t kBlockGapUs = 10000000;  // bloc coupé par un trou de plus de 10 s
constexpr double kOutlierSigma = 4.0;  // écarts à la pente rejetés au-delà (frontières de fond dans un bloc)

double Median(std::vector<double> v) {
  if (v.empty()) return kNaN;
  const size_t m = v.size() / 2;
  std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(m), v.end());
  double x = v[m];
  if (v.size() % 2 == 0) {
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(m - 1), v.end());
    x = 0.5 * (x + v[m - 1]);
  }
  return x;
}

// Pente y(x) à l'intérieur des blocs (x et y centrés par bloc), avec rejet des écarts au-delà de 4 σ (MAD)
DepthSlope FitSlope(const std::vector<std::vector<std::pair<double, double>>>& blocks, double z) {
  DepthSlope d;
  std::vector<double> dx, dy;
  int nb = 0;
  for (const auto& b : blocks) {
    if (static_cast<int>(b.size()) < kMinBlock) continue;
    double mx = 0, my = 0;
    for (const auto& p : b) {
      mx += p.first;
      my += p.second;
    }
    mx /= double(b.size());
    my /= double(b.size());
    for (const auto& p : b) {
      dx.push_back(p.first - mx);
      dy.push_back(p.second - my);
    }
    ++nb;
  }
  if (nb < 2 || dx.size() < 20) return d;
  std::vector<char> keep(dx.size(), 1);
  double s = 0, sxx = 0;
  for (int pass = 0; pass < 3; ++pass) {
    double sxy = 0;
    sxx = 0;
    for (size_t i = 0; i < dx.size(); ++i)
      if (keep[i]) {
        sxy += dx[i] * dy[i];
        sxx += dx[i] * dx[i];
      }
    if (!(sxx > 1e-6)) return d;  // profondeur presque constante dans les blocs : pente inconnue
    s = sxy / sxx;
    if (pass == 2) break;
    std::vector<double> ar;
    for (size_t i = 0; i < dx.size(); ++i)
      if (keep[i]) ar.push_back(std::fabs(dy[i] - s * dx[i]));
    const double sig = 1.4826 * Median(ar);
    if (!(sig > 0)) break;
    for (size_t i = 0; i < dx.size(); ++i) keep[i] = std::fabs(dy[i] - s * dx[i]) <= kOutlierSigma * sig;
  }
  double rss = 0;
  int n = 0;
  for (size_t i = 0; i < dx.size(); ++i)
    if (keep[i]) {
      const double r = dy[i] - s * dx[i];
      rss += r * r;
      ++n;
    }
  const int dof = n - nb - 1;
  if (dof < 5) return d;
  d.slopeDb = s;
  d.sigmaDb = std::sqrt(rss / dof) / std::sqrt(sxx);
  d.blocks = nb;
  d.pings = n;
  d.known = std::fabs(s) > z * d.sigmaDb;
  return d;
}

double ToDb(int k, const BottomPing& p) {
  const float v = k == 0 ? p.biRaw : k == 1 ? p.e1Raw : p.e2Raw;
  if (!std::isfinite(v)) return kNaN;
  return k == 0 ? double(v) : 10.0 * std::log10(std::max(double(v), kMinEnergy));
}

}  // namespace

const char* BottomStatusKey(BottomStatus s) {
  switch (s) {
    case BottomStatus::kOk: return "ok";
    case BottomStatus::kNoDepth: return "no_depth";
    case BottomStatus::kNoPick: return "no_pick";
    case BottomStatus::kDisagree: return "disagree";
    default: return "no_samples";
  }
}

int PickStepIndex(const float* pr, int n, double dr, float depthM) {
  if (n < 32) return -1;
  std::vector<double> cs(n + 1, 0.0);
  for (int j = 0; j < n; ++j) cs[j + 1] = cs[j] + pr[j];
  const int k = std::max(3, n / 150);
  int j0 = 3 + k, j1 = n / 2;
  if (depthM > 0) {
    j0 = std::max(j0, (int)(0.5 * depthM / dr));
    j1 = std::min(n - k - 1, (int)(1.5 * depthM / dr) + 1);
  }
  double best = 0;
  int bj = -1;
  for (int j = j0; j <= j1 && j + k <= n; ++j) {
    const double after = (cs[j + k] - cs[j]) / k, before = (cs[j] - cs[j - k]) / k;
    const double sc = after - before;
    if (sc > best && after > 1.4 * before + 4) { best = sc; bj = j; }
  }
  if (bj < 0 || best < 8) return -1;
  return bj;
}

void PingBottom(const uint8_t* s, int n, double upperM, double lowerM, double deviceM, bool downScan,
                const BottomOptions& o, BottomPing& out) {
  out.pickM = kNaN;
  out.biRaw = out.e1Raw = out.e2Raw = kNoAttr;
  out.bi = out.e1 = out.e2 = kNoAttr;
  out.deviceM = std::isfinite(deviceM) && deviceM > 0 ? deviceM : kNaN;
  if (!std::isfinite(out.deviceM)) {
    out.status = BottomStatus::kNoDepth;
    return;
  }
  const double span = lowerM - upperM;
  out.status = BottomStatus::kNoSamples;
  if (!s || n < 32 || !(span > 0.1) || !(span < 3000) || !std::isfinite(upperM)) return;
  const double dr = span / n;
  std::vector<float> pr(static_cast<size_t>(n));
  for (int j = 0; j < n; ++j) pr[static_cast<size_t>(j)] = s[j];
  const double rel = deviceM - upperM;  // profondeur de l'appareil sur l'image
  out.status = BottomStatus::kNoPick;
  if (!(rel > 0)) return;
  const int bj = PickStepIndex(pr.data(), n, dr, static_cast<float>(rel));
  if (bj < 0) return;
  // début de l'écho : premier échantillon à mi-hauteur du saut (autour du saut trouvé)
  const int k = std::max(3, n / 150);
  double before = 0, after = 0;
  for (int j = bj - k; j < bj; ++j) before += pr[static_cast<size_t>(j)];
  for (int j = bj; j < bj + k; ++j) after += pr[static_cast<size_t>(j)];
  before /= k;
  after /= k;
  const double half = before + 0.5 * (after - before);
  int jp = bj - k;
  while (jp < bj + k && pr[static_cast<size_t>(jp)] < half) ++jp;
  const double pick = upperM + jp * dr;
  out.pickM = pick;
  if (std::fabs(pick - deviceM) > std::max(o.pickTolM, o.pickTolFrac * deviceM)) {
    out.status = BottomStatus::kDisagree;
    return;
  }
  // moyenne de a (ou de a²) sur [r0, r1) ; false si la fenêtre sort de l'image
  const auto window = [&](double r0, double r1, bool square, double& v) {
    const int j0 = static_cast<int>(std::floor((r0 - upperM) / dr));
    const int j1 = std::max(j0 + 2, static_cast<int>(std::ceil((r1 - upperM) / dr)));
    if (j0 < 0 || j1 > n) return false;
    double sum = 0;
    for (int j = j0; j < j1; ++j) {
      const double a = s[j] / 255.0;
      sum += square ? a * a : a;
    }
    v = sum / (j1 - j0);
    return true;
  };
  double m = 0;
  if (!window(pick, pick + o.biWindowM, false, m)) {
    out.status = BottomStatus::kNoSamples;
    return;
  }
  out.status = BottomStatus::kOk;
  out.biRaw = static_cast<float>(20.0 * std::log10(std::max(m, 0.5 / 255.0)));
  if (!downScan) {
    // niveau de la colonne d'eau : médiane de a² entre 0,5 et 0,9 fois la portée du fond
    double noise = 0;
    {
      const int j0 = std::max(0, static_cast<int>(std::floor((0.5 * pick - upperM) / dr)));
      const int j1 = std::min(n, static_cast<int>(std::floor((0.9 * pick - upperM) / dr)));
      if (j1 - j0 >= 8) {
        std::vector<double> w;
        w.reserve(static_cast<size_t>(j1 - j0));
        for (int j = j0; j < j1; ++j) w.push_back((s[j] / 255.0) * (s[j] / 255.0));
        noise = Median(w);
      }
    }
    if (window(pick, pick + o.e1WindowM, true, m)) out.e1Raw = static_cast<float>(std::max(m - noise, kMinEnergy));
    // 2e écho : au-dessus du niveau juste avant lui (traîne du 1er écho, longue sur fond meuble, et bruit)
    // (en amplitude : la traîne et le 2e écho s'ajoutent en amplitude, leur produit fausserait l'énergie)
    // fenêtres jamais plus fines que les échantillons : le début du 2e écho n'est connu qu'à un échantillon près
    double base = 0;
    const double lead = std::max(o.e2LeadM, o.e2LeadMinSamples * dr);
    const double baseLen = std::max(o.e2BaseM, o.e2BaseMinSamples * dr);
    const double echoLen = std::max(o.e2WindowM, o.e2WindowMinSamples * dr);
    if (window(2 * pick - lead, 2 * pick + echoLen, false, m) &&
        window(2 * pick - lead - baseLen, 2 * pick - lead, false, base)) {
      const double a2 = std::max(m - base, 0.0);
      out.e2Raw = static_cast<float>(std::max(a2 * a2, kMinEnergy));
    }
  }
  out.bi = out.biRaw;
  out.e1 = out.e1Raw;
  out.e2 = out.e2Raw;
}

void NormalizeByDepth(std::vector<BottomPing>& pings, const std::vector<size_t>& idx, const BottomOptions& o,
                      BottomChannel& ch) {
  std::vector<double> depths;
  for (size_t i : idx)
    if (pings[i].status == BottomStatus::kOk) depths.push_back(pings[i].deviceM);
  ch.refDepthM = Median(depths);
  ch.bi = ch.e1 = ch.e2 = DepthSlope();
  if (depths.empty()) return;
  const double xref = std::log10(ch.refDepthM);
  DepthSlope* slopes[3] = {&ch.bi, &ch.e1, &ch.e2};
  for (int k = 0; k < 3; ++k) {
    // blocs de pings voisins : blockPings valeurs, coupés par un trou de plus de 10 s
    std::vector<std::vector<std::pair<double, double>>> blocks(1);
    int64_t last = 0;
    bool first = true;
    for (size_t i : idx) {
      const BottomPing& p = pings[i];
      if (p.status != BottomStatus::kOk) continue;
      const double y = ToDb(k, p);
      if (!std::isfinite(y)) continue;
      if (!first && (p.logUs - last > kBlockGapUs || static_cast<int>(blocks.back().size()) >= o.blockPings))
        blocks.emplace_back();
      blocks.back().push_back({std::log10(p.deviceM), y});
      last = p.logUs;
      first = false;
    }
    *slopes[k] = FitSlope(blocks, o.slopeZ);
    if (!o.normalize || !slopes[k]->known) continue;
    const double sl = slopes[k]->slopeDb;
    for (size_t i : idx) {
      BottomPing& p = pings[i];
      const double y = ToDb(k, p);
      if (p.status != BottomStatus::kOk || !std::isfinite(y)) continue;
      const double yn = y - sl * (std::log10(p.deviceM) - xref);
      if (k == 0) p.bi = static_cast<float>(yn);
      else if (k == 1) p.e1 = static_cast<float>(std::pow(10.0, yn / 10.0));
      else p.e2 = static_cast<float>(std::pow(10.0, yn / 10.0));
    }
  }
}

bool ReadBottomAttributes(SonarLog& log, const BottomOptions& o, BottomResult& r) {
  r = BottomResult();
  const std::vector<SonarFrame>& frames = log.Frames();
  for (size_t i = 0; i < frames.size(); ++i) {
    const SonarFrame& fr = frames[i];
    if (fr.chan != kChanPrimary && fr.chan != kChanDownScan) continue;
    BottomPing p;
    p.frame = static_cast<uint32_t>(i);
    p.channel = fr.channel;
    p.chan = fr.chan;
    p.fKHz = fr.FreqKHz();
    p.logUs = log.StartDate() != 0 ? static_cast<int64_t>(log.UtcUs(fr)) : static_cast<int64_t>(fr.timeMs) * 1000;
    const uint8_t* s = log.Samples(fr);
    PingBottom(s, fr.samples, fr.UpperM(), fr.LowerM(), fr.DepthM(), fr.chan == kChanDownScan, o, p);
    r.pings.push_back(p);
  }
  if (r.pings.empty()) return false;
  std::vector<uint16_t> chans;
  for (const auto& p : r.pings) chans.push_back(p.channel);
  std::sort(chans.begin(), chans.end());
  chans.erase(std::unique(chans.begin(), chans.end()), chans.end());
  for (uint16_t c : chans) {
    BottomChannel ch;
    ch.channel = c;
    std::vector<size_t> idx;
    for (size_t i = 0; i < r.pings.size(); ++i) {
      const BottomPing& p = r.pings[i];
      if (p.channel != c) continue;
      idx.push_back(i);
      ch.chan = p.chan;
      if (!std::isfinite(ch.fKHz) && std::isfinite(p.fKHz)) ch.fKHz = p.fKHz;
      ++ch.pings;
      switch (p.status) {
        case BottomStatus::kOk: ++ch.ok; break;
        case BottomStatus::kNoDepth: ++ch.noDepth; break;
        case BottomStatus::kNoPick: ++ch.noPick; break;
        case BottomStatus::kDisagree: ++ch.disagree; break;
        default: ++ch.noSamples;
      }
      if (std::isfinite(p.e2Raw)) ++ch.e2InRange;
    }
    NormalizeByDepth(r.pings, idx, o, ch);
    r.channels.push_back(ch);
  }
  return true;
}

}  // namespace bathycore::sonar
