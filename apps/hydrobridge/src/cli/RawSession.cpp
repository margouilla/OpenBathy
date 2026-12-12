// OpenBathy - HydroBridge : session du brut vue par la ligne de commande (inspection, rejeu)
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

#include "cli/RawSession.h"

#include "decode/Nmea2000.h"
#include "decode/SignalK.h"
#include "io/Connection.h"
#include "io/RawReader.h"

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <set>
#include <system_error>

namespace hb::cli {

namespace fs = std::filesystem;
using bathycore::util::Format;
using bathycore::util::Json;
using bathycore::util::Tr;

namespace {

const std::string kExt = ".hbr.mcap";
const std::string kRaw = "/raw/";

bool EndsWith(const std::string& s, const std::string& e) {
  return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}

std::string Meta(const std::map<std::string, std::string>& m, const char* k) {
  auto it = m.find(k);
  return it == m.end() ? std::string() : it->second;
}

}  // namespace

bool FindSessionFiles(const std::string& path, std::vector<std::string>& files, std::string& err) {
  files.clear();
  std::error_code ec;
  const fs::path p = bathycore::util::U8Path(path);
  if (fs::is_regular_file(p, ec)) {
    if (!EndsWith(path, kExt)) {
      err = Format(Tr("pas un fichier brut (.hbr.mcap) : {0}"), {path});
      return false;
    }
    io::RawReader r;
    if (!r.open(path)) {
      err = Format(Tr("brut illisible : {0}"), {r.error()});
      return false;
    }
    std::string dir = p.parent_path().u8string();
    if (dir.empty()) dir = ".";
    files = io::RawSessionReader::FindFiles(dir, r.sessionId());
    if (files.empty()) files.push_back(path);
    return true;
  }
  if (!fs::is_directory(p, ec)) {
    err = Format(Tr("introuvable : {0}"), {path});
    return false;
  }
  std::vector<std::string> all;
  for (fs::directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->is_regular_file(ec)) continue;
    const std::string n = it->path().filename().u8string();
    if (EndsWith(n, kExt)) all.push_back(it->path().u8string());
  }
  std::sort(all.begin(), all.end());
  if (all.empty()) {
    err = Format(Tr("aucun fichier brut (.hbr.mcap) dans {0}"), {path});
    return false;
  }
  io::RawReader r;
  if (!r.open(all.front())) {
    err = Format(Tr("brut illisible : {0}"), {r.error()});
    return false;
  }
  files = io::RawSessionReader::FindFiles(p.u8string(), r.sessionId());
  if (files.size() != all.size()) {
    err = Format(Tr("plusieurs sessions dans {0} : donnez un fichier .hbr.mcap de la session voulue"), {path});
    files.clear();
    return false;
  }
  return true;
}

bool OpenRawSession(const std::vector<std::string>& files, RawSessionInfo& out, std::string& err) {
  out = RawSessionInfo();
  io::RawSessionReader rs;
  if (!rs.open(files)) {
    err = Format(Tr("brut illisible : {0}"), {rs.error()});
    return false;
  }
  out.files = files;
  out.sessionId = rs.sessionId();
  const auto& meta = rs.file(0).session();
  out.hbVersion = Meta(meta, "hb_version");
  out.hostId = Meta(meta, "host_id");
  out.hydrosimSession = Meta(meta, "hydrosim_session");
  out.simulated = rs.file(0).simulated();
  // connexions : canaux /raw/ de tous les fichiers, dans l'ordre de leurs numéros (même ordre dans chaque fichier)
  std::set<std::string> seen;
  for (size_t i = 0; i < rs.size(); ++i) {
    std::vector<io::RawChannelInfo> ch = rs.file(i).channels();
    std::sort(ch.begin(), ch.end(), [](const io::RawChannelInfo& a, const io::RawChannelInfo& b) { return a.id < b.id; });
    for (const auto& c : ch) {
      if (c.topic.compare(0, kRaw.size(), kRaw) != 0 || !seen.insert(c.topic).second) continue;
      out.sources.push_back({c.topic.substr(kRaw.size()), Meta(c.metadata, "transport"), c.encoding});
    }
    std::vector<std::string> reg;
    if (!rs.file(i).attachments("registry.json", reg)) {
      err = Format(Tr("brut illisible : {0}"), {Tr("pièce jointe registry.json abîmée")});
      return false;
    }
    if (!reg.empty()) out.registry = reg.back();
  }
  // réglages de la recette : configuration rangée dans le registre (autre registre : aucune correction)
  if (!out.registry.empty()) {
    std::vector<std::string> errors;
    if (!app::RegistryConfig(out.registry, out.config, out.configKnown, errors)) {
      err = Format(Tr("réglages enregistrés dans le brut illisibles : {0}"), {errors.empty() ? std::string() : errors.front()});
      return false;
    }
  }
  out.recipe = app::RecipeFromConfig(out.config);
  out.recipe.sessionSimulated = out.simulated;
  // début de session (écrit avant toute phrase) et premier message d'une connexion
  const bool ok = rs.forEach([&](const io::RawMessage& m) {
    if (m.channel->topic == "/hb/events" && out.startNs < 0) {
      bathycore::util::Json j;
      std::string e;
      if (bathycore::util::Json::Parse(m.text(), j, e) && j["type"].str() == "session_start")
        out.startNs = static_cast<int64_t>(m.logTime);
      return true;
    }
    if (m.channel->topic.compare(0, kRaw.size(), kRaw) != 0) return true;
    out.firstNs = static_cast<int64_t>(m.logTime);
    return false;
  });
  if (!ok) {
    err = Format(Tr("brut illisible : {0}"), {rs.error()});
    return false;
  }
  return true;
}

std::vector<std::string> PingLines(const std::string& name, bool omniscan, const bathycore::sonar::PingStreamStats& st,
                                   const std::string& indent) {
  const auto& f = st.framer;
  const auto& d = st.decoder;
  const auto n = [](uint64_t v) { return std::to_string(v); };
  std::vector<std::string> out;
  out.push_back(indent + Format(Tr("sonar {0} ({1}) : {2} trames, {3} sommes fausses, {4} octets perdus, {5} "
                                   "resynchronisations, {6} trames coupées, {7} messages inconnus"),
                                {name, omniscan ? std::string("Omniscan 450") : std::string("Ping 1D"), n(f.frames),
                                 n(f.badChecksum), n(f.lostBytes), n(f.resyncs), n(f.cutFrames), n(d.unknown)}));
  if (omniscan)
    out.push_back(indent + Format(Tr("  {0} pings latéraux (deux bords), {1} incomplets"),
                                  {n(d.sidePings), n(d.sideIncomplete)}));
  else
    out.push_back(indent + Format(Tr("  {0} pings de sondeur, dont {1} avec profil, {2} sans fond"),
                                  {n(d.echoPings), n(d.echoProfiles), n(d.echoNoBottom)}));
  if (!d.text.empty()) out.push_back(indent + Format(Tr("  appareil : « {0} »"), {d.text}));
  if (d.simulated) out.push_back(indent + Tr("  SIMULATION : l'appareil annonce des données simulées"));
  return out;
}

service::ReplayFeed MakeReplayFeed(const RawSessionInfo& s, const std::atomic<bool>* stop,
                                   std::shared_ptr<PingReplay> ping) {
  service::ReplayFeed f;
  f.sources = s.sources;
  f.startUtcNs = s.firstNs;
  std::map<std::string, int> index;
  for (size_t i = 0; i < s.sources.size(); ++i) index[kRaw + s.sources[i].name] = static_cast<int>(i);
  const std::vector<std::string> files = s.files;
  const std::vector<process::RecipeSource> sources = s.sources;
  f.forEach = [files, index, stop, ping, sources](const service::ReplaySink& sink, std::string& err) {
    io::RawSessionReader rs;
    if (!rs.open(files)) {
      err = Format(Tr("brut illisible : {0}"), {rs.error()});
      return false;
    }
    // sonars au protocole Ping : flux recomposé dans l'ordre des messages et relu (T19c)
    std::vector<std::unique_ptr<bathycore::sonar::PingStream>> pings(sources.size());
    std::vector<bool> omni(sources.size(), false);
    for (size_t i = 0; i < sources.size(); ++i) {
      bool o = false;
      if (!io::IsPingEncoding(sources[i].encoding, &o)) continue;
      omni[i] = o;
      pings[i] = std::make_unique<bathycore::sonar::PingStream>(io::PingFramerFor(o), io::PingDecoderFor(o));
    }
    const bathycore::sonar::PingDecoder::Sinks none;  // compteurs ; pings : recette (T19d)
    const auto keep = [&] {
      if (!ping) return;
      std::lock_guard<std::mutex> lk(ping->m);
      ping->channels.clear();
      for (size_t i = 0; i < sources.size(); ++i)
        if (pings[i]) {
          pings[i]->Flush(none);
          ping->channels.push_back({sources[i].name, omni[i], pings[i]->Stats()});
        }
    };
    bool stopped = false, ended = false;
    const bool ok = rs.forEach([&](const io::RawMessage& m) {
      if (stop && stop->load()) {
        stopped = true;
        return false;
      }
      auto it = index.find(m.channel->topic);
      if (it != index.end() && pings[static_cast<size_t>(it->second)]) {
        pings[static_cast<size_t>(it->second)]->Push(reinterpret_cast<const uint8_t*>(m.data), static_cast<size_t>(m.size), none);
        // T19d : morceau du flux donné à la recette comme en direct (sondes du Ping 1D, pings de l'échogramme)
        const std::string_view bytes(reinterpret_cast<const char*>(m.data), static_cast<size_t>(m.size));
        if (!sink(it->second, static_cast<int64_t>(m.logTime), bytes)) {
          ended = true;
          return false;
        }
        return true;
      }
      decode::N2kFormat nf = decode::N2kFormat::YdRaw;
      // encodages lus par la recette : NMEA 0183, NMEA 2000, Signal K (T12)
      if (it == index.end() || (m.channel->encoding != "nmea0183" && m.channel->encoding != decode::kSignalKEncoding &&
                                !decode::N2kFormatOfEncoding(m.channel->encoding, nf)))
        return true;
      const std::string_view text(reinterpret_cast<const char*>(m.data), static_cast<size_t>(m.size));
      if (!sink(it->second, static_cast<int64_t>(m.logTime), text)) {
        ended = true;
        return false;
      }
      return true;
    });
    keep();
    if (!ok) {
      err = Format(Tr("brut illisible : {0}"), {rs.error()});
      return false;
    }
    if (stopped) {
      err = Tr("interrompu");
      return false;
    }
    return !ended;
  };
  return f;
}

bool ScanRawSession(const std::vector<std::string>& files, RawScan& out, std::string& err) {
  out = RawScan();
  io::RawSessionReader rs;
  if (!rs.open(files)) {
    err = Format(Tr("brut illisible : {0}"), {rs.error()});
    return false;
  }
  std::map<std::string, size_t> chan;
  std::vector<std::unique_ptr<decode::N2kStream>> n2k;  // par connexion NMEA 2000
  std::vector<std::unique_ptr<bathycore::sonar::PingStream>> pings;  // par sonar au protocole Ping (T19c)
  std::vector<decode::N2kMessage> msgs;
  for (size_t i = 0; i < rs.size(); ++i) {
    io::RawReader& r = rs.file(i);
    RawFileScan f;
    f.path = r.path();
    f.index = r.fileIndex();
    f.size = bathycore::util::FileSize(r.path());
    f.complete = r.complete();
    out.files.push_back(f);
    std::vector<io::RawChannelInfo> ch = r.channels();
    std::sort(ch.begin(), ch.end(), [](const io::RawChannelInfo& a, const io::RawChannelInfo& b) { return a.id < b.id; });
    for (const auto& c : ch)
      if (c.topic.compare(0, kRaw.size(), kRaw) == 0 && !chan.count(c.topic)) {
        chan[c.topic] = out.channels.size();
        RawChannelScan x;
        x.topic = c.topic;
        x.transport = Meta(c.metadata, "transport");
        x.encoding = c.encoding;
        decode::N2kFormat nf = decode::N2kFormat::YdRaw;
        x.n2k = decode::N2kFormatOfEncoding(c.encoding, nf);
        x.ping = io::IsPingEncoding(c.encoding, &x.omniscan);
        out.channels.push_back(x);
        n2k.push_back(x.n2k ? std::make_unique<decode::N2kStream>(nf) : nullptr);
        pings.push_back(x.ping ? std::make_unique<bathycore::sonar::PingStream>(io::PingFramerFor(x.omniscan),
                                                                                io::PingDecoderFor(x.omniscan))
                               : nullptr);
      }
  }
  const bool ok = rs.forEach([&](const io::RawMessage& m) {
    const int64_t t = static_cast<int64_t>(m.logTime);
    const std::string& topic = m.channel->topic;
    if (out.firstNs < 0 || t < out.firstNs) out.firstNs = t;
    if (t > out.lastNs) out.lastNs = t;
    auto it = chan.find(topic);
    if (it != chan.end()) {
      RawChannelScan& c = out.channels[it->second];
      ++c.messages;
      if (c.firstNs < 0) c.firstNs = t;
      c.lastNs = t;
      if (bathycore::sonar::PingStream* ps = pings[it->second].get())
        ps->Push(reinterpret_cast<const uint8_t*>(m.data), static_cast<size_t>(m.size),
                 bathycore::sonar::PingDecoder::Sinks());
      if (decode::N2kStream* ns = n2k[it->second].get()) {
        msgs.clear();
        ns->push(std::string_view(reinterpret_cast<const char*>(m.data), static_cast<size_t>(m.size)), msgs);
        for (const auto& x : msgs) {
          decode::N2kProduct pr;
          std::string& model = c.devices[x.source];
          if (decode::N2kProductInfo(x, pr)) model = pr.model;
        }
        c.n2kMessages = ns->messages();
        c.n2kIncomplete = ns->incomplete();
        c.n2kUnreadable = ns->unreadable();
      }
    } else if (topic == "/hb/clock") {
      ++out.clockMarks;
      Json j;
      std::string je;
      if (Json::Parse(m.text(), j, je) && j.isObject()) {
        if (j.has("gnss_utc_ns")) {
          RawClockMark c;
          c.monoNs = j["mono_ns"].integer(0);
          c.gnssUtcNs = j["gnss_utc_ns"].integer(0);
          c.connection = j["source"].str();
          c.sentence = j["sentence"].str();
          c.address = static_cast<int>(j["address"].integer(-1));
          out.gnssMarks.push_back(c);
        } else if (j.has("system_utc_ns") && !out.monoToLogKnown) {
          out.monoToLogNs = t - j["mono_ns"].integer(0);  // même instant que log_time (pris ensemble)
          out.monoToLogKnown = true;
        }
      }
    } else if (topic == "/hb/events") {
      Json j;
      std::string je;
      RawEventScan e;
      e.tNs = t;
      if (Json::Parse(m.text(), j, je)) {
        e.type = j["type"].str();
        e.connection = j["connection"].str();
        e.reason = j["reason"].str();
        e.text = j["text"].str();
        e.line = j["line"].integer(-1);
      } else {
        e.type = "?";
      }
      out.events.push_back(e);
    }
    return true;
  });
  if (!ok) {
    err = Format(Tr("brut illisible : {0}"), {rs.error()});
    return false;
  }
  for (size_t i = 0; i < rs.size(); ++i) out.files[i].problems = rs.file(i).problems();
  for (size_t i = 0; i < pings.size(); ++i)
    if (pings[i]) {
      pings[i]->Flush(bathycore::sonar::PingDecoder::Sinks());
      out.channels[i].pingStats = pings[i]->Stats();
    }
  return true;
}

process::RecipeClock RawClock(const RawSessionInfo& s, const RawScan& sc) {
  process::RecipeClock c;
  if (!sc.monoToLogKnown) return c;
  process::ClockModel m(s.recipe.clock);
  std::map<std::string, int> index;
  for (size_t i = 0; i < s.sources.size(); ++i) index[s.sources[i].name] = static_cast<int>(i);
  int64_t last = 0;
  for (const auto& k : sc.gnssMarks) {
    auto it = index.find(k.connection);
    if (it == index.end()) continue;
    auto lt = s.recipe.connectionLatencyNs.find(k.connection);
    const int64_t lat = lt == s.recipe.connectionLatencyNs.end() ? 0 : lt->second;
    const std::string device = k.address >= 0 ? std::to_string(k.address) : k.sentence.substr(0, 2);
    const int64_t recv = k.monoNs + sc.monoToLogNs;
    m.mark(it->second, device, k.sentence, recv, k.gnssUtcNs + lat);
    last = std::max(last, recv);
  }
  c.source = m.source();
  c.device = m.device();
  c.sentence = m.sentence();
  c.marks = m.marks();
  c.rejected = m.rejected();
  int64_t d = 0;
  if (m.offsetAt(last, d)) {
    c.gnss = true;
    c.pcMinusGnssNs = d;  // réception enregistrée = heure du PC
    c.lastMarkAgeNs = 0;
  }
  for (const auto& j : m.jumps()) c.jumps.push_back({j.gnssNs, j.stepNs, j.sourceChanged});
  return c;
}

}  // namespace hb::cli
