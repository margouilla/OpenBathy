// OpenBathy - HydroBridge : modèle d'horloge (heure GNSS des mesures, recette « direct » 0.4)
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

#include "process/Clock.h"

#include <algorithm>
#include <utility>

namespace hb::process {

namespace {
// repères gardés : les sondes et positions demandent l'écart de quelques secondes en arrière au plus
constexpr int64_t kKeepNs = 600LL * 1000000000LL;

int64_t Abs(int64_t v) { return v < 0 ? -v : v; }
}  // namespace

ClockModel::ClockModel(const ClockOptions& o) : o_(o) {}

bool ClockModel::estimate(const Segment& s, int64_t asOf, int64_t windowNs, int64_t& d) {
  auto end = std::upper_bound(s.marks.begin(), s.marks.end(), asOf,
                              [](int64_t t, const Mark& m) { return t < m.recv; });
  if (end == s.marks.begin()) return false;
  const int64_t lo = std::prev(end)->recv - windowNs;
  bool any = false;
  for (auto it = end; it != s.marks.begin();) {
    --it;
    if (it->recv < lo) break;
    if (!any || it->d < d) d = it->d;
    any = true;
  }
  return any;
}

bool ClockModel::offsetAt(int64_t asOf, int64_t& d) const {
  for (auto it = seg_.rbegin(); it != seg_.rend(); ++it)
    if (it->start <= asOf) return estimate(*it, asOf, o_.windowNs, d);
  return false;
}

bool ClockModel::first(int64_t& start, int64_t& d) const {
  if (seg_.empty()) return false;
  start = seg_.front().start;
  return estimate(seg_.front(), start, o_.windowNs, d);
}

void ClockModel::openSegment(int64_t start, std::deque<Mark> marks, int64_t gnssNs, bool sourceChanged) {
  int64_t dOld = 0;
  const bool had = !seg_.empty() && estimate(seg_.back(), start, o_.windowNs, dOld);
  Segment s;
  s.start = start;
  s.marks = std::move(marks);
  int64_t dNew = 0;
  estimate(s, start, o_.windowNs, dNew);
  if (had && (!sourceChanged || Abs(dOld - dNew) > o_.toleranceNs)) {
    ClockJump j;
    j.recv = start;
    j.gnssNs = gnssNs;
    j.stepNs = dOld - dNew;
    j.sourceChanged = sourceChanged;
    jumps_.push_back(j);
  }
  seg_.push_back(std::move(s));
  // segments et repères anciens oubliés (jamais ceux de la fenêtre du dernier repère d'un segment)
  while (seg_.size() > 1 && seg_[1].start < start - kKeepNs) seg_.erase(seg_.begin());
}

bool ClockModel::mark(int source, const std::string& device, const std::string& sentence, int64_t recv,
                      int64_t gnssNs) {
  const bool same = source == source_ && device == device_;
  if (!same && source_ >= 0 && recv - lastRecv_ <= o_.silenceNs) return false;  // autre source : ignorée
  const Mark m{recv, recv - gnssNs};
  lastRecv_ = recv;
  sentence_ = sentence;
  if (!same) {  // première source, ou source muette remplacée
    const bool changed = source_ >= 0;
    source_ = source;
    device_ = device;
    rejected_ += cand_.size();
    cand_.clear();
    openSegment(recv, std::deque<Mark>{m}, gnssNs, changed);
    ++marks_;
    return true;
  }
  Segment& cur = seg_.back();
  int64_t est = 0;
  estimate(cur, recv, o_.windowNs, est);
  if (Abs(m.d - est) <= o_.toleranceNs) {
    rejected_ += cand_.size();
    cand_.clear();
    cur.marks.push_back(m);
    while (cur.marks.size() > 1 && cur.marks.front().recv < recv - kKeepNs) cur.marks.pop_front();
    ++marks_;
    return true;
  }
  // hors du modèle : en attente ; des repères concordants de suite ouvrent un nouveau segment (saut)
  if (!cand_.empty()) {
    int64_t lo = cand_.front().d;
    for (const auto& c : cand_) lo = std::min(lo, c.d);
    if (Abs(m.d - lo) > o_.toleranceNs) {
      rejected_ += cand_.size();
      cand_.clear();
    }
  }
  cand_.push_back(m);
  if (static_cast<int>(cand_.size()) < o_.confirmMarks) return false;
  std::deque<Mark> marks(cand_.begin(), cand_.end());
  marks_ += cand_.size();
  cand_.clear();
  openSegment(recv, std::move(marks), gnssNs, false);
  return true;
}

}  // namespace hb::process
