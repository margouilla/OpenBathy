// BathyView - marée de Nouvelle-Zélande : prédictions LINZ et marégraphes GeoNet
// Copyright (C) 2026 Marcaurelio Franzetti
// SPDX-License-Identifier: GPL-2.0-or-later
#include "NewZealand.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <map>

#include "Lang.h"
#include "PointCloud.h"
#include "WaterLevel.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Number.h"

namespace fs = std::filesystem;

namespace pd {
namespace nz {

namespace {
constexpr long long kDay = 86400;
constexpr long long kCalib = 7 * kDay;  // demi-fenêtre du calage
constexpr int kBlockDays = 8;           // tranche GeoNet, alignée sur 1970
constexpr int kMeanSec = 600;           // moyenne demandée à GeoNet

struct Port { const char* id; const char* name; double lon, lat; };
// Ports principaux de LINZ (numéro, nom de fichier et position de l'entête du CSV)
const Port kPorts[] = {
    {"070", "Auckland", 174 + 46 / 60.0, -(36 + 51 / 60.0)},
    {"072", "Bluff", 168 + 21 / 60.0, -(46 + 36 / 60.0)},
    {"028", "Dunedin", 170 + 30 / 60.0, -(45 + 53 / 60.0)},
    {"078", "Gisborne", 178 + 2 / 60.0, -(38 + 40 / 60.0)},
    {"107", "Lyttelton", 172 + 43 / 60.0, -(43 + 36 / 60.0)},
    {"079", "Marsden Point", 174 + 30 / 60.0, -(35 + 50 / 60.0)},
    {"097", "Napier", 176 + 55 / 60.0, -(39 + 29 / 60.0)},
    {"077", "Nelson", 173 + 16 / 60.0, -(41 + 16 / 60.0)},
    {"027", "Onehunga", 174 + 47 / 60.0, -(36 + 56 / 60.0)},
    {"043", "Picton", 174.0, -(41 + 17 / 60.0)},
    {"030", "Port Chalmers", 170 + 39 / 60.0, -(45 + 49 / 60.0)},
    {"076", "Port Taranaki", 174 + 2 / 60.0, -(39 + 3 / 60.0)},
    {"073", "Tauranga", 176 + 11 / 60.0, -(37 + 39 / 60.0)},
    {"034", "Timaru", 171 + 15 / 60.0, -(44 + 23 / 60.0)},
    {"071", "Wellington", 174 + 47 / 60.0, -(41 + 17 / 60.0)},
    {"074", "Westport", 171 + 36 / 60.0, -(41 + 45 / 60.0)},
};

struct Gauge { const char* id; const char* name; double lon, lat; const char* port; };
// Marégraphes GeoNet placés dans un port de LINZ (les autres n'ont pas de prédiction pour caler leur zéro)
const Gauge kGauges[] = {
    {"AUCT", "Auckland", 174.7865, -36.8314, "070"},      {"GIST", "Gisborne", 178.0229, -38.6754, "078"},
    {"NAPT", "Napier", 176.9201, -39.4757, "097"},        {"OTAT", "Port Chalmers", 170.6294, -45.8143, "030"},
    {"TPTT", "Port Taranaki", 174.0385, -39.0567, "076"}, {"TAUT", "Tauranga", 176.1812, -37.6411, "073"},
    {"WLGT", "Wellington", 174.7799, -41.2845, "071"},
};

struct Secondary {
  const char *id, *name;
  double lon, lat;
  const char* port;
  int high, low;  // min
  double mslPort, msl, ratio;
  bool approx;
};
const Secondary kSecondary[] = {
#include "NzSecondaryPorts.inc"
};

const Secondary* FindSecondary(const std::string& id) {
  for (const auto& s : kSecondary)
    if (id == s.id) return &s;
  return nullptr;
}

const Port* FindPort(const std::string& id) {
  for (const auto& p : kPorts)
    if (id == p.id) return &p;
  return nullptr;
}
const Gauge* FindGauge(const std::string& id) {
  for (const auto& g : kGauges)
    if (id == g.id) return &g;
  return nullptr;
}

GaugeStation MakeStation(const char* provider, const char* network, const char* id, const char* name, double lon,
                         double lat) {
  GaugeStation s;
  s.provider = provider;
  s.network = network;
  s.id = id;
  s.name = name;
  s.lon = lon;
  s.lat = lat;
  return s;
}

long long FloorDay(long long t) { return (t >= 0 ? t / kDay : -((-t + kDay - 1) / kDay)) * kDay; }

long long Midnight(int y, int m, int d) {
  char b[32];
  std::snprintf(b, sizeof b, "%04d-%02d-%02d", y, m, d);
  long long t = 0;
  ParseDateTime(b, "", 1, t);
  return t;
}
int YearOf(long long t) { return std::atoi(FormatTime(t).substr(0, 4).c_str()); }
int WeekDay(long long t) { return (int)(((t / kDay) % 7 + 11) % 7); }  // 0 : dimanche (1er janvier 1970 : jeudi)

std::string ReadAll(const std::string& path) {
  std::string s;
  FILE* f = bathycore::util::OpenUtf8(path, "rb");
  if (!f) return s;
  char b[16384];
  size_t n;
  while ((n = std::fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
  std::fclose(f);
  return s;
}

std::vector<std::string> Split(const std::string& l, char sep) {
  std::vector<std::string> v(1);
  for (char c : l) {
    if (c == sep) v.emplace_back();
    else if (c != '\r') v.back() += c;
  }
  return v;
}

template <class F>
void EachLine(const std::string& text, F f) {
  for (size_t p = 0; p < text.size();) {
    size_t e = text.find('\n', p);
    if (e == std::string::npos) e = text.size();
    f(text.substr(p, e - p));
    p = e + 1;
  }
}

void SortExtremes(std::vector<Extreme>& e) {
  std::sort(e.begin(), e.end(), [](const Extreme& a, const Extreme& b) { return a.t < b.t; });
  e.erase(std::unique(e.begin(), e.end(), [](const Extreme& a, const Extreme& b) { return a.t == b.t; }), e.end());
}

double Median(std::vector<double> v) {
  std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
  return v[v.size() / 2];
}
}  // namespace

long long LocalToUtc(long long local, long long previous) {
  const int y = YearOf(local);
  long long apr = Midnight(y, 4, 1), sep = Midnight(y, 9, 30);
  apr += ((7 - WeekDay(apr)) % 7) * kDay + 3 * 3600;  // premier dimanche d'avril, 3 h (heure d'été)
  sep += -WeekDay(sep) * kDay + 2 * 3600;             // dernier dimanche de septembre, 2 h
  const long long summer = local - 13 * 3600, winter = local - 12 * 3600;
  if (local >= apr - 3600 && local < apr && previous) {  // heure répétée : intervalle le plus proche d'une demi-marée
    const long long half = 22357;
    return std::llabs(summer - previous - half) <= std::llabs(winter - previous - half) ? summer : winter;
  }
  return local < apr || local >= sep ? summer : winter;
}

bool ParseExtremes(const std::string& csv, std::vector<Extreme>& out, int& skipped, std::string& err) {
  out.clear();
  skipped = 0;
  int line = 0;
  long long prev = 0;
  EachLine(csv, [&](const std::string& l) {
    if (++line <= 3) return;  // entête
    const auto v = Split(l, ',');
    if (v.size() < 6) { if (l.find_first_not_of(" \r\t,") != std::string::npos) ++skipped; return; }
    const int d = std::atoi(v[0].c_str()), m = std::atoi(v[2].c_str()), y = std::atoi(v[3].c_str());
    if (d < 1 || d > 31 || m < 1 || m > 12 || y < 1990 || y > 2200) { ++skipped; return; }
    char date[32];
    std::snprintf(date, sizeof date, "%04d-%02d-%02d", y, m, d);
    for (size_t i = 4; i + 1 < v.size(); i += 2) {
      if (v[i].empty()) continue;
      long long t;
      double h;
      if (!ParseDateTime(date, v[i], 1, t) || !bathycore::util::ParseNumber(v[i + 1], '.', h) || !std::isfinite(h)) {
        ++skipped;
        continue;
      }
      prev = LocalToUtc(t, prev);
      out.push_back({prev, h});
    }
  });
  SortExtremes(out);
  if (out.empty()) { err = tr("Aucune marée dans le fichier LINZ"); return false; }
  return true;
}

bool HeightAt(const std::vector<Extreme>& e, long long t, double& h) {
  const auto it = std::upper_bound(e.begin(), e.end(), t, [](long long x, const Extreme& a) { return x < a.t; });
  if (it == e.begin()) return false;
  const Extreme& a = *(it - 1);
  if (it == e.end()) {
    if (a.t != t) return false;
    h = a.h;
    return true;
  }
  if (it->t - a.t > 9 * 3600) return false;
  const double f = (double)(t - a.t) / (double)(it->t - a.t);
  h = 0.5 * (a.h + it->h) + 0.5 * (a.h - it->h) * std::cos(M_PI * f);
  return true;
}

std::vector<double> Calibrate(const std::vector<long long>& t, const std::vector<double>& h,
                              const std::vector<Extreme>& ref) {
  std::vector<double> out(t.size(), NAN);
  // écarts mesure - prédiction près des marées : la demi-cosinusoïde n'y a pas d'erreur de forme
  std::vector<long long> rt;
  std::vector<double> rv;
  for (const Extreme& e : ref)
    for (size_t i = std::lower_bound(t.begin(), t.end(), e.t - 900) - t.begin(); i < t.size() && t[i] <= e.t + 900; ++i)
      if (std::isfinite(h[i])) { rt.push_back(t[i]); rv.push_back(h[i] - e.h); }
  if (rt.empty()) return out;
  // zéro du capteur toutes les 6 h
  const long long step = 6 * 3600, k0 = t.front() / step;
  std::vector<double> zero((size_t)(t.back() / step - k0 + 2), NAN);
  for (size_t k = 0; k < zero.size(); ++k) {
    const long long c = (k0 + (long long)k) * step;
    const size_t a = std::lower_bound(rt.begin(), rt.end(), c - kCalib) - rt.begin();
    const size_t b = std::upper_bound(rt.begin(), rt.end(), c + kCalib) - rt.begin();
    if (b < a + 30 || rt[b - 1] - rt[a] < 3 * kDay) continue;  // moins de 3 jours : calage trop incertain
    zero[k] = Median(std::vector<double>(rv.begin() + (std::ptrdiff_t)a, rv.begin() + (std::ptrdiff_t)b));
  }
  for (size_t i = 0; i < t.size(); ++i) {
    const size_t k = (size_t)(t[i] / step - k0);
    const double f = (double)(t[i] % step) / (double)step, z0 = zero[k], z1 = zero[k + 1];
    const double z = std::isnan(z0) ? z1 : std::isnan(z1) ? z0 : z0 + f * (z1 - z0);
    double p;
    if (!HeightAt(ref, t[i], p)) continue;
    const double v = h[i] - z;
    if (std::fabs(v - p) <= 1.0) out[i] = v;  // faux si NAN
  }
  return out;
}

std::string StandardPortOf(const std::string& id) {
  const Secondary* s = FindSecondary(id);
  const Port* p = s ? FindPort(s->port) : nullptr;
  return p ? p->name : std::string();
}

void ToSecondary(const std::string& id, std::vector<Extreme>& e) {
  const Secondary* s = FindSecondary(id);
  if (!s) return;
  std::vector<Extreme> o;
  for (size_t i = 0; i < e.size(); ++i) {
    const bool high = i ? e[i].h >= e[i - 1].h : e.size() > 1 ? e[0].h >= e[1].h : e[0].h >= s->mslPort;
    o.push_back({e[i].t + 60LL * (high ? s->high : s->low), s->msl + s->ratio * (e[i].h - s->mslPort)});
  }
  e.swap(o);
}

// ------------------------------------------------------------------ LINZ
namespace {
class LinzProvider : public GaugeProvider {
 public:
  std::string id() const override { return "linz"; }
  std::string title() const override { return "LINZ"; }
  std::string dirName() const override { return "LINZ"; }
  std::string region() const override { return tr("Nouvelle-Zélande, marée prédite"); }
  std::string datum() const override { return "CD"; }
  std::string licence() const override { return "CC BY 4.0"; }
  std::string citation() const override { return "Toitū Te Whenua Land Information New Zealand, CC BY 4.0"; }
  std::string stationsUrl() const override { return std::string(); }
  int maxChunkDays() const override { return 367; }
  bool predicted() const override { return true; }
  bool builtinStations(std::vector<GaugeStation>& out) const override {
    out.clear();
    for (const auto& p : kPorts) out.push_back(MakeStation("linz", "LINZ", p.id, p.name, p.lon, p.lat));
    for (const auto& s : kSecondary) {
      GaugeStation g = MakeStation("linz", "LINZ", s.id, s.name, s.lon, s.lat);
      g.network = "LINZ (" + StandardPortOf(s.id) + ")";
      if (s.approx) g.state = tr("approximatif");
      out.push_back(g);
    }
    return true;
  }
  bool parseStations(const std::string&, std::vector<GaugeStation>& out, std::string&) const override {
    return builtinStations(out);
  }
  std::string yearUrl(const std::string& id, int year) const {
    const Secondary* s = FindSecondary(id);
    const Port* p = FindPort(s ? s->port : id);
    if (!p) return std::string();
    std::string n;
    for (const char* c = p->name; *c; ++c) n += *c == ' ' ? std::string("%20") : std::string(1, *c);
    return "https://static.charts.linz.govt.nz/tide-tables/maj-ports/csv/" + n + "%20" + std::to_string(year) + ".csv";
  }
  std::string dataUrl(const std::string& id, long long t0, long long) const override {
    return yearUrl(id, YearOf(t0 + kDay));
  }
  // Un fichier par année légale : du 31 décembre (UTC) au 31 décembre suivant inclus. À moins d'un jour du
  // changement d'année, le fichier voisin complète la courbe (facultatif : LINZ n'en publie que quelques-uns).
  std::vector<GaugeChunk> chunks(const std::string& id, long long t0, long long t1, int) const override {
    std::vector<GaugeChunk> v;
    for (int y = YearOf(t0 - kDay); y <= YearOf(t1 + kDay); ++y) {
      GaugeChunk c;
      c.t0 = Midnight(y, 1, 1) - kDay;
      c.t1 = Midnight(y + 1, 1, 1);
      c.url = yearUrl(id, y);
      c.file = gauge::ChunkFile(id, c.t0, (int)((c.t1 - c.t0) / kDay));
      c.optional = c.t1 - 13 * 3600 <= t0 || c.t0 + 11 * 3600 >= t1;
      v.push_back(c);
    }
    return v;
  }
  long long margin() const override { return kDay; }
  bool recognises(const std::string& head) const override {
    return head.find("Local Std or Daylight Time") != std::string::npos &&
           head.find("Tidal heights in metres") != std::string::npos;
  }
  bool hasData(const std::string& text) const override {
    std::vector<Extreme> e;
    int sk;
    std::string err;
    return recognises(text.substr(0, 512)) && ParseExtremes(text, e, sk, err);
  }
  bool parse(const std::string& text, std::vector<long long>& t, std::vector<double>& h, int& skipped,
             std::string& err) const override {
    t.clear();
    h.clear();
    std::vector<Extreme> e;
    if (!ParseExtremes(text, e, skipped, err)) return false;
    for (const auto& x : e) { t.push_back(x.t); h.push_back(x.h); }
    return true;
  }
  static std::vector<Extreme> extremes(const std::vector<std::string>& files, int& skipped, std::string& err) {
    std::vector<Extreme> all;
    skipped = 0;
    for (const auto& f : files) {
      std::vector<Extreme> e;
      int sk = 0;
      if (ParseExtremes(ReadAll(f), e, sk, err)) {
        const std::string fn = bathycore::util::U8Path(f).filename().u8string();
        ToSecondary(fn.substr(0, fn.find('_')), e);
        all.insert(all.end(), e.begin(), e.end());
      }
      skipped += sk;
    }
    SortExtremes(all);
    return all;
  }
  // Courbe entre les marées, toutes les 5 min
  bool series(const std::vector<std::string>& files, std::vector<long long>& T, std::vector<double>& H, int& skipped,
              std::string& err) const override {
    T.clear();
    H.clear();
    const auto e = extremes(files, skipped, err);
    for (size_t i = 0; i < e.size(); ++i) {
      T.push_back(e[i].t);
      H.push_back(e[i].h);
      if (i + 1 == e.size() || e[i + 1].t - e[i].t > 9 * 3600) continue;
      for (long long t = (e[i].t / 300 + 1) * 300; t < e[i + 1].t; t += 300) {
        double h;
        if (HeightAt(e, t, h)) { T.push_back(t); H.push_back(h); }
      }
    }
    return !T.empty();
  }
};

// ---------------------------------------------------------------- GeoNet
const char* kGeoMarker = "# GeoNet water-height mean=10min units=m time_zone=UTC zero=sensor station=";

class GeoNetProvider : public GaugeProvider {
 public:
  std::string id() const override { return "geonet"; }
  std::string title() const override { return "GeoNet"; }
  std::string dirName() const override { return "GeoNet"; }
  std::string region() const override { return tr("Nouvelle-Zélande, hauteurs mesurées"); }
  std::string datum() const override { return "CD"; }
  std::string licence() const override { return tr("Creative Commons BY (politique de données de GeoNet)"); }
  std::string citation() const override { return "GeoNet (NHC, GNS Science, LINZ, NEMA, MBIE), geonet.org.nz"; }
  std::string note() const override {
    return tr("zéro du marégraphe estimé d'après les prédictions LINZ sur ± 7 jours");
  }
  std::string stationsUrl() const override { return std::string(); }
  int maxChunkDays() const override { return kBlockDays; }
  bool builtinStations(std::vector<GaugeStation>& out) const override {
    out.clear();
    for (const auto& g : kGauges) out.push_back(MakeStation("geonet", "GeoNet", g.id, g.name, g.lon, g.lat));
    return true;
  }
  bool parseStations(const std::string&, std::vector<GaugeStation>& out, std::string&) const override {
    return builtinStations(out);
  }
  bool reference(const std::string& id, const GaugeProvider*& p, GaugeStation& s) const override {
    const Gauge* g = FindGauge(id);
    const Port* q = g ? FindPort(g->port) : nullptr;
    if (!q) return false;
    p = &Linz();
    s = MakeStation("linz", "LINZ", q->id, q->name, q->lon, q->lat);
    return true;
  }
  // GeoNet refuse une période qui finit dans l'avenir (erreur 400) : au plus aujourd'hui (UTC)
  std::string dataUrl(const std::string& id, long long t0, long long t1) const override {
    t1 = std::max(t0 + kDay, std::min(t1, FloorDay((long long)std::time(nullptr)) + kDay));
    return "https://tilde.geonet.org.nz/v4/data/coastal/" + id + "/water-height/-/15s/nil/" +
           FormatTime(t0).substr(0, 10) + "/" + FormatTime(t1 - kDay).substr(0, 10) +
           "?aggregationPeriod=10m&aggregationFunction=mean";
  }
  // Tranches fixes de 8 jours, avec la semaine de part et d'autre qui sert au calage
  std::vector<GaugeChunk> chunks(const std::string& id, long long t0, long long t1, int) const override {
    std::vector<GaugeChunk> v;
    const long long b = kBlockDays * kDay;
    for (long long a = FloorDay(t0 - kCalib) / b * b; a < t1 + kCalib; a += b) {
      GaugeChunk c;
      c.t0 = a;
      c.t1 = a + b;
      c.url = dataUrl(id, c.t0, c.t1);
      c.file = gauge::ChunkFile(id, a, kBlockDays);
      c.optional = c.t1 <= t0 || c.t0 >= t1;
      v.push_back(c);
    }
    return v;
  }
  long long margin() const override { return kCalib; }
  bool recognises(const std::string& head) const override {
    return head.compare(0, std::strlen(kGeoMarker), kGeoMarker) == 0;
  }
  bool hasData(const std::string& text) const override {
    std::vector<long long> t;
    std::vector<double> h;
    int sk;
    std::string err;
    return parse(store(text), t, h, sk, err);
  }
  // Réponse JSON -> « AAAA-MM-JJ hh:mm,capteur 40,capteur 41 » (milieu de la moyenne)
  std::string store(const std::string& response) const override {
    if (recognises(response)) return response;
    bathycore::util::Json j;
    std::string err;
    if (!bathycore::util::Json::Parse(response, j, err) || !j.isArray()) return response;
    std::map<long long, std::pair<double, double>> m;
    std::string st;
    for (const auto& s : j.items()) {
      const std::string code = s["series"]["sensorCode"].str();
      if (code != "40" && code != "41") continue;
      st = s["series"]["station"].str();
      for (const auto& d : s["data"].items()) {
        const std::string ts = d["ts"].str();
        const double v = d["val"].num(NAN);
        long long t;
        if (ts.size() < 19 || !std::isfinite(v) || !ParseDateTime(ts.substr(0, 10), ts.substr(11, 8), 1, t)) continue;
        auto& p = m.emplace(t + kMeanSec / 2, std::make_pair(NAN, NAN)).first->second;
        (code == "40" ? p.first : p.second) = v;
      }
    }
    if (m.empty() || !FindGauge(st)) return response;
    std::string o = kGeoMarker + st + "\n";
    auto num = [](double v) {
      char b[48];
      std::snprintf(b, sizeof b, "%.4f", v);
      for (char* c = b; *c; ++c)
        if (*c == ',') *c = '.';
      return std::isfinite(v) ? std::string(b) : std::string();
    };
    for (const auto& kv : m) o += FormatTime(kv.first) + "," + num(kv.second.first) + "," + num(kv.second.second) + "\n";
    return o;
  }
  struct Raw { std::string station; std::map<long long, double> s[2]; };
  static bool readStored(const std::string& text, Raw& r, int& skipped) {
    size_t n = 0;
    EachLine(text, [&](const std::string& l) {
      if (l.compare(0, std::strlen(kGeoMarker), kGeoMarker) == 0) {
        r.station = l.substr(std::strlen(kGeoMarker));
        while (!r.station.empty() && r.station.back() == '\r') r.station.pop_back();
        return;
      }
      if (l.empty() || l[0] == '#') return;
      const auto v = Split(l, ',');
      long long t;
      if (v.size() != 3 || v[0].size() < 16 || !ParseDateTime(v[0].substr(0, 10), v[0].substr(11), 1, t)) {
        ++skipped;
        return;
      }
      for (int k = 0; k < 2; ++k) {
        double h;
        if (!v[(size_t)k + 1].empty() && bathycore::util::ParseNumber(v[(size_t)k + 1], '.', h)) { r.s[k][t] = h; ++n; }
      }
    });
    return n > 0;
  }
  // Mesures brutes (zéro du capteur) : contrôle d'un fichier seulement, la lecture passe par series()
  bool parse(const std::string& text, std::vector<long long>& t, std::vector<double>& h, int& skipped,
             std::string& err) const override {
    t.clear();
    h.clear();
    skipped = 0;
    Raw r;
    if (!recognises(text) || !readStored(text, r, skipped)) { err = tr("Aucune mesure dans le fichier GeoNet"); return false; }
    for (const auto& kv : r.s[r.s[0].empty() ? 1 : 0]) { t.push_back(kv.first); h.push_back(kv.second); }
    return true;
  }
  bool series(const std::vector<std::string>& files, std::vector<long long>& T, std::vector<double>& H, int& skipped,
              std::string& err) const override {
    T.clear();
    H.clear();
    skipped = 0;
    Raw r;
    for (const auto& f : files) readStored(ReadAll(f), r, skipped);
    const GaugeProvider* lp = nullptr;
    GaugeStation port;
    if (files.empty() || (r.s[0].empty() && r.s[1].empty()) || !reference(r.station, lp, port)) {
      err = tr("Aucune mesure dans le fichier GeoNet");
      return false;
    }
    // prédictions du port : <références>/LINZ/<port>, à côté de <références>/GeoNet/<station>
    const fs::path dir = bathycore::util::U8Path(files.front()).parent_path().parent_path().parent_path() /
                         bathycore::util::U8Path(lp->dirName()) / bathycore::util::U8Path(port.folder());
    std::vector<std::string> lf;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
      long long c0;
      int days;
      if (e.is_regular_file(ec) && gauge::ParseChunkFile(e.path().filename().u8string(), c0, days))
        lf.push_back(e.path().u8string());
    }
    int sk = 0;
    std::string e2;
    const auto ref = LinzProvider::extremes(lf, sk, e2);
    if (ref.empty()) {
      err = tr("Marégraphe GeoNet : prédictions LINZ du port introuvables (télécharger de nouveau le marégraphe)");
      return false;
    }
    std::map<long long, std::pair<double, double>> m;
    for (int k = 0; k < 2; ++k) {
      std::vector<long long> t;
      std::vector<double> h;
      for (const auto& kv : r.s[k]) { t.push_back(kv.first); h.push_back(kv.second); }
      if (t.empty()) continue;
      const auto c = Calibrate(t, h, ref);
      for (size_t i = 0; i < t.size(); ++i) {
        if (std::isnan(c[i])) continue;
        auto& p = m.emplace(t[i], std::make_pair(NAN, NAN)).first->second;
        (k ? p.second : p.first) = c[i];
      }
    }
    for (const auto& kv : m) {
      const double a = kv.second.first, b = kv.second.second;
      if (std::fabs(a - b) > 0.15) { ++skipped; continue; }  // capteurs en désaccord : ni l'un ni l'autre
      T.push_back(kv.first);
      H.push_back(std::isnan(a) ? b : std::isnan(b) ? a : 0.5 * (a + b));
    }
    if (T.empty()) {
      err = tr("Marégraphe GeoNet : mesures impossibles à caler (moins de 3 jours, ou capteurs en désaccord)");
      return false;
    }
    return true;
  }
};
}  // namespace

const GaugeProvider& Linz() {
  static const LinzProvider p;
  return p;
}
const GaugeProvider& GeoNet() {
  static const GeoNetProvider p;
  return p;
}

}  // namespace nz
}  // namespace pd
