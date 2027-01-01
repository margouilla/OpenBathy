// PersonalDepth_pi - personal bathymetry plugin for OpenCPN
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

#include "BathyDb.h"
#include "SurveyShape.h"
#include "Triangulate.h"
#include "Lang.h"
#include "bathycore/util/FileOpen.h"

#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <random>
#include <thread>
#include <tuple>
#include <unordered_map>

#include "sqlite3.h"
#include "WebMerc.h"
#include "LiveGrid.h"
#include "SpikeFilter.h"
#include "WaterLevel.h"

namespace pd {
namespace fs = std::filesystem;
using Key = std::tuple<int, int, int>;  // z, x, y

// ================================================================ fichier
class DbCell {
 public:
  ~DbCell() {
    for (sqlite3_stmt* s : {getSrc, putSrc, getMerged, putMerged, delMerged, putRej})
      if (s) sqlite3_finalize(s);
    if (db) {
      // opération interrompue (arrêt, erreur) : rien de partiel n'est gardé
      if (inTx) sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
      // journal vidé si personne d'autre ne lit le fichier ; sinon on n'attend
      // pas (le journal sera repris à la prochaine fermeture)
      sqlite3_busy_timeout(db, 0);
      sqlite3_wal_checkpoint_v2(db, nullptr, SQLITE_CHECKPOINT_TRUNCATE, nullptr, nullptr);
      sqlite3_close(db);
    }
  }
  bool open(const std::string& p, bool create, std::string& err, double cellDeg = 0) {
    path = p;
    const int flags = SQLITE_OPEN_READWRITE | (create ? SQLITE_OPEN_CREATE : 0) | SQLITE_OPEN_NOMUTEX;
    if (sqlite3_open_v2(fs::u8path(p).u8string().c_str(), &db, flags, nullptr) != SQLITE_OK) {
      err = pd::tr("Base : ouverture impossible de ") + p + (db ? std::string(" (") + sqlite3_errmsg(db) + ")" : "");
      if (db) { sqlite3_close(db); db = nullptr; }
      return false;
    }
    sqlite3_busy_timeout(db, 15000);
    const char* schema =
        "PRAGMA journal_mode=WAL;"
        "PRAGMA synchronous=NORMAL;"
        "CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT);"
        "CREATE TABLE IF NOT EXISTS sources(id INTEGER PRIMARY KEY, name TEXT, path TEXT, date TEXT,"
        " level INTEGER, res REAL, rank INTEGER, visible INTEGER, crs TEXT, vref TEXT, zmin REAL,"
        " zmax REAL, count INTEGER, lonmin REAL, lonmax REAL, latmin REAL, latmax REAL, imported TEXT,"
        " grp TEXT, params TEXT, info TEXT, datum INTEGER);"
        "CREATE TABLE IF NOT EXISTS src_tiles(src INTEGER, z INTEGER, x INTEGER, y INTEGER,"
        " data BLOB, PRIMARY KEY(src, z, x, y));"
        "CREATE TABLE IF NOT EXISTS merged(z INTEGER, x INTEGER, y INTEGER, zmin REAL, zmax REAL,"
        " data BLOB, PRIMARY KEY(z, x, y));"
        // copie des surfaces de référence verticale sur l'emprise du fichier
        // (même forme que PersonalDepth_datum.sqlite, voir BathyDb::syncDatum)
        "CREATE TABLE IF NOT EXISTS datum_surf(kind INTEGER, tx INTEGER, ty INTEGER,"
        " origin INTEGER, model TEXT, data BLOB, PRIMARY KEY(kind, tx, ty));"
        // sondes rejetées (T20 : filtre des sondes aberrantes, éditions manuelles), gardées pour l'affichage et le
        // rétablissement : position au 1e-7 degré, profondeur à la référence d'origine (mm), raison (SoundingFlag) ;
        // rangées dans le fichier de la cellule du point. Table ajoutée sans changer de format (les versions
        // antérieures l'ignorent).
        "CREATE TABLE IF NOT EXISTS rejected(src INTEGER, qlon INTEGER, qlat INTEGER, z INTEGER, why INTEGER);"
        "CREATE INDEX IF NOT EXISTS rejected_pos ON rejected(qlon, qlat);"
        // fiches des levés (T25), sans auteur ni remarque : copie de BathyView_surveys.json (voir SurveyCard.h)
        "CREATE TABLE IF NOT EXISTS survey_cards(src INTEGER PRIMARY KEY, card TEXT);"
        "INSERT OR IGNORE INTO meta VALUES('format', 'PersonalDepth 1');";
    if (!exec(schema, err)) return false;
    // contacts du sonar latéral (T19e) : fichiers d'imagerie ; table ajoutée sans changer de format
    if (p.size() > 4 && p.compare(p.size() - 4, 4, ".pdi") == 0 &&
        !exec("CREATE TABLE IF NOT EXISTS contacts(uuid TEXT PRIMARY KEY, session TEXT, product TEXT, t INTEGER,"
              " lat REAL, lon REAL, kind TEXT, name TEXT, note TEXT, length REAL, width REAL, height REAL,"
              " simulated INTEGER, gone INTEGER, thumb BLOB, west REAL, south REAL, east REAL, north REAL,"
              " outline BLOB);", err))
      return false;
    if (p.size() > 4 && p.compare(p.size() - 4, 4, ".pdi") == 0) {  // contour (T19e, suite) : colonne ajoutée
      bool hasOutline = false;
      sqlite3_stmt* t = nullptr;
      sqlite3_prepare_v2(db, "PRAGMA table_info(contacts)", -1, &t, nullptr);
      while (t && sqlite3_step(t) == SQLITE_ROW) {
        const unsigned char* n = sqlite3_column_text(t, 1);
        if (n && std::strcmp((const char*)n, "outline") == 0) hasOutline = true;
      }
      sqlite3_finalize(t);
      if (!hasOutline && !exec("ALTER TABLE contacts ADD COLUMN outline BLOB", err)) return false;
    }
    if (create && cellDeg > 0) {  // taille des cellules du découpage (lue à l'ouverture)
      char m[96];
      std::snprintf(m, sizeof m, "INSERT OR IGNORE INTO meta VALUES('cell_deg', '%.6g');", cellDeg);
      if (!exec(m, err)) return false;
    }
    // bases plus anciennes : colonne « classe » ajoutée
    bool hasGrp = false, hasParams = false, hasInfo = false, hasDatum = false, hasUnit = false, hasTech = false;
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(db, "PRAGMA table_info(sources)", -1, &q, nullptr);
    while (q && sqlite3_step(q) == SQLITE_ROW) {
      const unsigned char* n = sqlite3_column_text(q, 1);
      if (n && std::strcmp((const char*)n, "grp") == 0) hasGrp = true;
      if (n && std::strcmp((const char*)n, "params") == 0) hasParams = true;
      if (n && std::strcmp((const char*)n, "info") == 0) hasInfo = true;
      if (n && std::strcmp((const char*)n, "datum") == 0) hasDatum = true;
      if (n && std::strcmp((const char*)n, "vunit") == 0) hasUnit = true;
      if (n && std::strcmp((const char*)n, "tech") == 0) hasTech = true;
    }
    sqlite3_finalize(q);
    // bases plus anciennes : paramètres d'import de chaque source (relecture)
    return (hasGrp || exec("ALTER TABLE sources ADD COLUMN grp TEXT", err)) &&
           (hasParams || exec("ALTER TABLE sources ADD COLUMN params TEXT", err)) &&
           (hasInfo || exec("ALTER TABLE sources ADD COLUMN info TEXT", err)) &&
           // bases antérieures au niveau moyen : colonne vide = profondeurs au
           // zéro des cartes, à migrer (Datum::Legacy)
           (hasDatum || exec("ALTER TABLE sources ADD COLUMN datum INTEGER", err)) &&
           // imagerie (beta.13) : unité et étirement d'affichage des valeurs
           (hasUnit || (exec("ALTER TABLE sources ADD COLUMN vunit TEXT", err) &&
                        exec("ALTER TABLE sources ADD COLUMN vlo REAL", err) &&
                        exec("ALTER TABLE sources ADD COLUMN vhi REAL", err))) &&
           // T20 : valeurs techniques de l'import (DbSource::tech), pour recalculer une zone après une édition
           (hasTech || exec("ALTER TABLE sources ADD COLUMN tech TEXT", err));
  }
  bool exec(const char* sql, std::string& err) {
    char* msg = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &msg) != SQLITE_OK) {
      err = std::string(pd::tr("Base : ")) + (msg ? msg : pd::tr("erreur SQL")) + " (" + path + ")";
      sqlite3_free(msg);
      return false;
    }
    return true;
  }
  sqlite3_stmt* prep(sqlite3_stmt*& s, const char* sql) {
    if (!s) sqlite3_prepare_v2(db, sql, -1, &s, nullptr);
    else sqlite3_reset(s);
    return s;
  }
  bool begin(std::string& err) {
    if (inTx) return true;
    if (!exec("BEGIN IMMEDIATE", err)) return false;
    inTx = true;
    return true;
  }
  void rollback() {
    if (!inTx) return;
    inTx = false;
    sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
  }
  bool commit(std::string& err) {
    if (!inTx) return true;
    inTx = false;
    return exec("COMMIT", err);
  }
  bool getBlob(sqlite3_stmt* s, DepthTile& t) {
    if (sqlite3_step(s) != SQLITE_ROW) { sqlite3_reset(s); return false; }
    const void* b = sqlite3_column_blob(s, 0);
    const int n = sqlite3_column_bytes(s, 0);
    std::string err;
    const bool ok = b && DecodeTile((const uint8_t*)b, (size_t)n, t, err);
    sqlite3_reset(s);  // fin de la lecture : pas de transaction de lecture laissée ouverte
    return ok;
  }

  sqlite3* db = nullptr;
  std::string path;
  bool inTx = false;
  sqlite3_stmt *getSrc = nullptr, *putSrc = nullptr, *getMerged = nullptr, *putMerged = nullptr,
               *delMerged = nullptr, *putRej = nullptr;
};

// ================================================================ outils
// Fichier d'une cellule : « PD_N48W005.pdb » (1°, ancien découpage) ou
// « PD_N4815W00430.pdb » (coin sud-ouest en degrés et minutes, cellules < 1°)
std::string CellFileName(double lon, double lat, double deg, const char* ext) {
  const double la = std::floor(lat / deg + 1e-9) * deg, lo = std::floor(lon / deg + 1e-9) * deg;
  char b[40];
  if (deg >= 1.0 - 1e-9) {
    std::snprintf(b, sizeof b, "PD_%c%02d%c%03d%s", la < 0 ? 'S' : 'N', (int)std::lround(std::fabs(la)),
                  lo < 0 ? 'W' : 'E', (int)std::lround(std::fabs(lo)), ext);
    return b;
  }
  auto dm = [](double v, int& d, int& m) {
    const long t = std::lround(std::fabs(v) * 60.0);  // minutes entières
    d = (int)(t / 60); m = (int)(t % 60);
  };
  int ad, am, od, om;
  dm(la, ad, am);
  dm(lo, od, om);
  std::snprintf(b, sizeof b, "PD_%c%02d%02d%c%03d%02d%s", la < 0 ? 'S' : 'N', ad, am,
                lo < 0 ? 'W' : 'E', od, om, ext);
  return b;
}

bool ParseCellFileName(const std::string& n, double& lonW, double& latS, bool& legacy, const char* ext) {
  char ns, ew;
  int a, b, c, d;
  char tail[8];
  if (n.size() == 14 && std::sscanf(n.c_str(), "PD_%c%2d%c%3d%4s", &ns, &a, &ew, &b, tail) == 5) {
    legacy = true;
    latS = (ns == 'S' ? -1 : 1) * a;
    lonW = (ew == 'W' ? -1 : 1) * b;
  } else if (n.size() == 18 &&
             std::sscanf(n.c_str(), "PD_%c%2d%2d%c%3d%2d%4s", &ns, &a, &b, &ew, &c, &d, tail) == 7) {
    legacy = false;
    latS = (ns == 'S' ? -1 : 1) * (a + b / 60.0);
    lonW = (ew == 'W' ? -1 : 1) * (c + d / 60.0);
  } else {
    return false;
  }
  return (ns == 'N' || ns == 'S') && (ew == 'E' || ew == 'W') && std::string(tail) == ext;
}

static std::string Today() {
  std::time_t t = std::time(nullptr);
  char b[32];
  std::strftime(b, sizeof b, "%Y-%m-%d", std::localtime(&t));
  return b;
}

static std::string NowUtc() {
  const std::string s = FormatTime((long long)std::time(nullptr), true);  // « AAAA-MM-JJ hh:mm:ss »
  return s.size() < 19 ? s : s.substr(0, 10) + "T" + s.substr(11, 8) + "Z";
}

std::string GuessSurveyDate(const std::string& path) {
  const std::string d = SurveyDateFromName(path);
  if (!d.empty()) return d;
  if (const long long mt = bathycore::util::FileMTime(path)) {
    std::time_t t = (std::time_t)mt;
    char b[32];
    std::strftime(b, sizeof b, "%Y-%m-%d", std::localtime(&t));
    return b;
  }
  return Today();
}

std::string SurveyDateFromName(const std::string& path) {
  const std::string name = fs::u8path(path).filename().u8string();
  for (size_t k = 0; k + 8 <= name.size(); ++k) {
    bool digits = true;
    for (size_t q = 0; q < 8; ++q) digits = digits && std::isdigit((unsigned char)name[k + q]);
    if (!digits || (k > 0 && std::isdigit((unsigned char)name[k - 1])) ||
        (k + 8 < name.size() && std::isdigit((unsigned char)name[k + 8])))
      continue;
    const int y = std::stoi(name.substr(k, 4)), m = std::stoi(name.substr(k + 4, 2)),
              d = std::stoi(name.substr(k + 6, 2));
    if (y >= 1900 && y <= 2100 && m >= 1 && m <= 12 && d >= 1 && d <= 31) {
      char b[16];
      std::snprintf(b, sizeof b, "%04d-%02d-%02d", y, m, d);
      return b;
    }
  }
  return std::string();
}

std::string GuessSourceGroup(const std::string& path) {
  std::string name = fs::u8path(path).stem().u8string(), tok;
  auto take = [&]() -> bool {
    int letters = 0;
    for (char c : tok) letters += std::isalpha((unsigned char)c) != 0;
    return letters >= 2;
  };
  for (size_t k = 0; k <= name.size(); ++k) {
    const char c = k < name.size() ? name[k] : ' ';
    if (c == '_' || c == '-' || c == ' ' || c == '.') {
      if (take()) {
        for (char& q : tok) q = (char)std::toupper((unsigned char)q);
        return tok;
      }
      tok.clear();
    } else {
      tok += c;
    }
  }
  return "Divers";
}

double EstimateResolution(const PointCloud& pc, bool& gridded) {
  gridded = false;
  if (pc.empty()) return 0;
  const SurveyShape sh = AnalyzeSurvey(pc);
  gridded = sh.isGrid();
  return sh.storeRes;
}

// Ordre de priorité des sources pour une règle donnée (la première l'emporte)
static bool Before(const DbSource& a, const DbSource& b, DbPriority p) {
  auto res = [](const DbSource& s, const DbSource& t) -> int {
    if (s.level != t.level) return s.level > t.level ? -1 : 1;
    if (std::fabs(s.res - t.res) > 1e-6) return s.res < t.res ? -1 : 1;
    return 0;
  };
  auto date = [](const DbSource& s, const DbSource& t) -> int {
    if (s.date != t.date) return s.date > t.date ? -1 : 1;
    return 0;
  };
  int c = 0;
  switch (p) {
    case DbPriority::Newest: c = date(a, b); if (!c) c = res(a, b); break;
    case DbPriority::Manual: c = a.rank != b.rank ? (a.rank < b.rank ? -1 : 1) : res(a, b); break;
    default: c = res(a, b); if (!c) c = date(a, b); break;
  }
  if (!c) c = a.rank != b.rank ? (a.rank < b.rank ? -1 : 1) : 0;
  if (!c) c = a.id < b.id ? -1 : (a.id > b.id ? 1 : 0);
  return c < 0;
}

// ================================================================ base
BathyDb::BathyDb() = default;
BathyDb::~BathyDb() = default;

bool BathyDb::open(const std::string& folder, std::string& err, double newDeg, DbKind kind) {
  cells_.clear();
  sources_.clear();
  folder_ = folder;
  kind_ = kind;
  datum_.close();
  std::error_code ec;
  fs::create_directories(fs::u8path(folder), ec);
  if (!fs::is_directory(fs::u8path(folder), ec)) {
    err = pd::tr("Dossier de base inaccessible : ") + folder;
    return false;
  }
  // découpage du dossier : 1° pour les anciennes bases, sinon celui inscrit
  // dans les fichiers ; `newDeg` pour une base vide
  cellDeg_ = newDeg > 0 ? newDeg : kDefaultCellDeg;
  bool legacy = false;
  std::string first;
  for (auto& e : fs::directory_iterator(fs::u8path(folder), ec)) {
    const std::string n = e.path().filename().u8string();
    double lw, ls;
    bool lg;
    if (!ParseCellFileName(n, lw, ls, lg, ext())) continue;
    if (lg) legacy = true;
    else if (first.empty()) first = n;
  }
  if (legacy) {
    cellDeg_ = 1.0;
  } else if (!first.empty()) {
    if (DbCell* c = cellByName(first, false, err)) {
      sqlite3_stmt* q = nullptr;
      sqlite3_prepare_v2(c->db, "SELECT value FROM meta WHERE key='cell_deg'", -1, &q, nullptr);
      if (q && sqlite3_step(q) == SQLITE_ROW) {
        const double d = sqlite3_column_double(q, 0);
        if (d > 0.01 && d <= 1.0) cellDeg_ = d;
      }
      sqlite3_finalize(q);
    }
  }
  if (kind_ == DbKind::Depth && !datum_.open(folder, err)) return false;  // imagerie : sans référence verticale
  return reloadSources(err);
}

std::vector<DbCellInfo> BathyDb::cellInfo() {
  std::string err;
  std::vector<DbCellInfo> out;
  for (DbCell* c : allCells(err)) {
    DbCellInfo i;
    i.name = fs::u8path(c->path).filename().u8string();
    bool lg;
    if (!ParseCellFileName(i.name, i.lonW, i.latS, lg, ext())) continue;
    i.deg = lg ? 1.0 : cellDeg_;
    std::error_code ec;
    i.bytes = (long long)fs::file_size(fs::u8path(c->path), ec);
    const auto wal = fs::file_size(fs::u8path(c->path + "-wal"), ec);
    if (!ec) i.bytes += (long long)wal;
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(c->db, "SELECT COUNT(*) FROM sources", -1, &q, nullptr);
    if (q && sqlite3_step(q) == SQLITE_ROW) i.sources = sqlite3_column_int(q, 0);
    sqlite3_finalize(q);
    out.push_back(i);
  }
  std::sort(out.begin(), out.end(), [](const DbCellInfo& a, const DbCellInfo& b) {
    return a.latS != b.latS ? a.latS > b.latS : a.lonW < b.lonW;  // nord -> sud, ouest -> est
  });
  return out;
}

void BathyDb::setHiddenCells(const std::set<std::string>& names) {
  hidden_.clear();
  for (const auto& n : names) {
    double lw, ls;
    bool lg;
    if (!ParseCellFileName(n, lw, ls, lg, ext())) continue;
    const double d = lg ? 1.0 : cellDeg_;
    hidden_.insert({(int)std::floor(lw / d + 1e-6), (int)std::floor(ls / d + 1e-6)});
  }
}

bool BathyDb::hiddenAt(double lon, double lat) const {
  if (hidden_.empty()) return false;
  return hidden_.count({(int)std::floor(lon / cellDeg_ + 1e-9), (int)std::floor(lat / cellDeg_ + 1e-9)}) > 0;
}

DbCell* BathyDb::cellByName(const std::string& name, bool create, std::string& err) {
  auto it = cells_.find(name);
  if (it != cells_.end()) return it->second.get();
  const fs::path p = fs::u8path(folder_) / fs::u8path(name);
  std::error_code ec;
  if (!create && !fs::exists(p, ec)) return nullptr;
  auto c = std::make_unique<DbCell>();
  if (!c->open(p.u8string(), create, err, cellDeg_)) return nullptr;
  DbCell* raw = c.get();
  cells_[name] = std::move(c);
  return raw;
}

DbCell* BathyDb::cellFor(int z, int x, int y, bool create, std::string& err) {
  double lon, lat;
  PixelToLonLat(z, (x + 0.5) * kTileSize, (y + 0.5) * kTileSize, lon, lat);
  return cellByName(CellFileName(lon, lat, cellDeg_, ext()), create, err);
}

std::vector<DbCell*> BathyDb::allCells(std::string& err) {
  std::error_code ec;
  for (auto& e : fs::directory_iterator(fs::u8path(folder_), ec)) {
    const std::string n = e.path().filename().u8string();
    double lw, ls;
    bool lg;
    if (ParseCellFileName(n, lw, ls, lg, ext())) cellByName(n, false, err);
  }
  std::vector<DbCell*> v;
  for (auto& kv : cells_) v.push_back(kv.second.get());
  return v;
}

bool BathyDb::reloadSources(std::string& err) {
  std::map<int64_t, DbSource> m;
  for (DbCell* c : allCells(err)) {
    sqlite3_stmt* s = nullptr;
    if (sqlite3_prepare_v2(c->db,
                           "SELECT id,name,path,date,level,res,rank,visible,crs,vref,zmin,zmax,count,"
                           "lonmin,lonmax,latmin,latmax,imported,grp,params,info,datum,vunit,vlo,vhi,tech FROM sources",
                           -1, &s, nullptr) != SQLITE_OK)
      continue;
    while (sqlite3_step(s) == SQLITE_ROW) {
      DbSource d;
      auto txt = [&](int i) {
        const unsigned char* t = sqlite3_column_text(s, i);
        return t ? std::string((const char*)t) : std::string();
      };
      d.id = sqlite3_column_int64(s, 0);
      d.name = txt(1); d.path = txt(2); d.date = txt(3);
      d.level = sqlite3_column_int(s, 4);
      d.res = sqlite3_column_double(s, 5);
      d.rank = sqlite3_column_int(s, 6);
      d.visible = sqlite3_column_int(s, 7) != 0;
      d.crs = txt(8); d.vref = txt(9);
      d.zmin = (float)sqlite3_column_double(s, 10);
      d.zmax = (float)sqlite3_column_double(s, 11);
      d.count = sqlite3_column_int64(s, 12);
      d.lonMin = sqlite3_column_double(s, 13); d.lonMax = sqlite3_column_double(s, 14);
      d.latMin = sqlite3_column_double(s, 15); d.latMax = sqlite3_column_double(s, 16);
      d.imported = txt(17);
      d.group = txt(18);
      d.params = txt(19);
      d.info = txt(20);
      d.datum = sqlite3_column_type(s, 21) == SQLITE_NULL ? (int)Datum::Legacy : sqlite3_column_int(s, 21);
      d.vunit = txt(22);
      d.vlo = sqlite3_column_double(s, 23);
      d.vhi = sqlite3_column_double(s, 24);
      d.tech = txt(25);
      if (d.group.empty()) d.group = GuessSourceGroup(d.name);  // bases antérieures aux classes
      m[d.id] = d;  // même ligne dans chaque fichier touché
    }
    sqlite3_finalize(s);
  }
  // sondes rejetées par source (T20) ; table absente des bases antérieures : rien
  for (DbCell* c : allCells(err)) {
    sqlite3_stmt* s = nullptr;
    if (sqlite3_prepare_v2(c->db, "SELECT src,why,COUNT(*) FROM rejected GROUP BY src,why", -1, &s, nullptr) !=
        SQLITE_OK) {
      sqlite3_finalize(s);
      continue;
    }
    while (sqlite3_step(s) == SQLITE_ROW) {
      auto it = m.find(sqlite3_column_int64(s, 0));
      if (it == m.end()) continue;
      const long long n = sqlite3_column_int64(s, 2);
      (sqlite3_column_int(s, 1) == kSoundManual ? it->second.rejectedEdit : it->second.rejectedFilter) += n;
    }
    sqlite3_finalize(s);
  }
  sources_.clear();
  for (auto& kv : m) sources_.push_back(kv.second);
  std::sort(sources_.begin(), sources_.end(),
            [](const DbSource& a, const DbSource& b) { return a.rank < b.rank; });
  attachCards(allCells(err));
  return true;
}

// ------------------------------------------------------------- fiches des levés (T25)
void BathyDb::attachCards(const std::vector<DbCell*>& cells) {
  cards_.clear();
  cardsErr_.clear();
  cardsDirty_ = false;
  if (kind_ != DbKind::Depth) return;
  const bool readable = LoadSurveyCards(folder_, cards_, cardsErr_);
  if (!readable && cardsErr_.empty()) cardsErr_ = pd::tr("Fiches des levés : format inconnu");
  // source réimportée par une version plus ancienne : nouveau numéro, même fichier d'origine ; rattachée s'il n'y a
  // aucun doute (une seule fiche sans source et une seule source de ce chemin)
  std::vector<int64_t> lost;
  for (const auto& kv : cards_)
    if (!source(kv.first)) lost.push_back(kv.first);
  for (const int64_t id : lost) {
    const std::string path = cards_[id].path;
    int n = 0, m = 0;
    int64_t to = 0;
    for (const int64_t o : lost) {
      const auto it = cards_.find(o);
      n += it != cards_.end() && SameSurveyPath(it->second.path, path);
    }
    for (const DbSource& d : sources_)
      if (SameSurveyPath(d.path, path)) {
        ++m;
        to = d.id;
      }
    if (n != 1 || m != 1 || cards_.count(to)) continue;
    cards_[to] = cards_[id];
    cards_.erase(id);
    cardsDirty_ = true;
  }
  // .pdb venu d'un autre dossier : sa copie sert quand le fichier des fiches ne connaît pas la source
  std::map<int64_t, SurveyCard> copies;
  for (DbCell* c : cells) {
    sqlite3_stmt* q = nullptr;
    if (sqlite3_prepare_v2(c->db, "SELECT src, card FROM survey_cards", -1, &q, nullptr) == SQLITE_OK)
      while (sqlite3_step(q) == SQLITE_ROW) {
        const unsigned char* t = sqlite3_column_text(q, 1);
        SurveyCard k;
        if (!t || !ParseSurveyCard((const char*)t, k) || !k.touched()) continue;
        SurveyCard& best = copies[sqlite3_column_int64(q, 0)];
        if (k.changed > best.changed) best = k;
      }
    sqlite3_finalize(q);
  }
  for (DbSource& d : sources_) {
    const auto it = cards_.find(d.id);
    const auto cp = copies.find(d.id);
    if (it != cards_.end()) {
      d.card = it->second.card;
    } else if (cp != copies.end()) {
      d.card = cp->second;
      cardsDirty_ = true;
    } else {
      d.card = SurveyCard();
    }
  }
}

bool BathyDb::saveCards(std::string& err) {
  if (!cardsErr_.empty()) {
    err = cardsErr_;
    return false;
  }
  for (const DbSource& d : sources_) {
    if (d.card.touched()) cards_[d.id] = {d.card, d.name, d.path};
    else cards_.erase(d.id);
  }
  if (!SaveSurveyCards(folder_, cards_, err)) return false;
  cardsDirty_ = false;
  return true;
}

bool BathyDb::syncCards(std::string& err) {
  if (kind_ != DbKind::Depth || !cardsErr_.empty()) return true;  // fichier illisible : rien n'est touché
  if (cardsDirty_ && !saveCards(err)) return false;
  for (DbCell* c : allCells(err)) {
    std::map<int64_t, std::string> have, want;
    sqlite3_stmt* q = nullptr;
    if (sqlite3_prepare_v2(c->db, "SELECT src, card FROM survey_cards", -1, &q, nullptr) == SQLITE_OK)
      while (sqlite3_step(q) == SQLITE_ROW) {
        const unsigned char* t = sqlite3_column_text(q, 1);
        have[sqlite3_column_int64(q, 0)] = t ? (const char*)t : "";
      }
    sqlite3_finalize(q);
    q = nullptr;
    if (sqlite3_prepare_v2(c->db, "SELECT id FROM sources", -1, &q, nullptr) == SQLITE_OK)
      while (sqlite3_step(q) == SQLITE_ROW) {
        const DbSource* d = source(sqlite3_column_int64(q, 0));
        if (d && d->card.touched()) want[d->id] = SurveyCardJson(d->card, false);
      }
    sqlite3_finalize(q);
    if (have == want) continue;
    if (!c->begin(err)) return false;
    bool ok = c->exec("DELETE FROM survey_cards", err);
    q = nullptr;
    ok = ok && sqlite3_prepare_v2(c->db, "INSERT INTO survey_cards VALUES(?,?)", -1, &q, nullptr) == SQLITE_OK;
    for (auto it = want.begin(); ok && it != want.end(); ++it) {
      sqlite3_bind_int64(q, 1, it->first);
      sqlite3_bind_text(q, 2, it->second.c_str(), -1, SQLITE_TRANSIENT);
      ok = sqlite3_step(q) == SQLITE_DONE;
      sqlite3_reset(q);
    }
    if (!ok && err.empty()) err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(c->db);
    sqlite3_finalize(q);
    if (!ok) {
      c->rollback();
      return false;
    }
  }
  return commitAll(err);
}

bool BathyDb::setCards(const std::vector<int64_t>& ids, const SurveyCardChange& ch, std::string& err) {
  if (!cardsErr_.empty() || kind_ != DbKind::Depth) {
    err = cardsErr_.empty() ? std::string("base d'imagerie") : cardsErr_;
    return false;
  }
  for (const int64_t id : ids)
    if (!source(id)) {
      err = pd::tr("Source inconnue");
      return false;
    }
  const std::vector<DbSource> before = sources_;
  const SurveyCardMap was = cards_;
  const std::string today = Today(), now = NowUtc();
  bool diff = false;
  for (DbSource& d : sources_)
    if (std::find(ids.begin(), ids.end(), d.id) != ids.end()) diff = ApplyCardChange(d.card, ch, today, now) || diff;
  if (!diff) return true;
  if (!saveCards(err)) {
    sources_ = before;
    cards_ = was;
    return false;
  }
  return syncCards(err);
}

bool BathyDb::replaceCards(int64_t newId, const std::vector<int64_t>& old, std::string& err) {
  // fichier illisible : les fiches y restent, et seront rattachées par le chemin quand il sera lisible
  if (kind_ != DbKind::Depth || !cardsErr_.empty()) return true;
  DbSource* to = nullptr;
  for (DbSource& d : sources_)
    if (d.id == newId) to = &d;
  if (!to) return true;
  std::vector<SurveyCard> from;
  for (const int64_t id : old)
    if (const DbSource* d = source(id))
      if (id != newId) from.push_back(d->card);
  bool change = to->card.touched();
  to->card = MergeCards(from);
  change = change || to->card.touched();
  for (auto it = cards_.begin(); it != cards_.end();) {
    const bool drop = !source(it->first) && SameSurveyPath(it->second.path, to->path);
    change = change || drop;
    it = drop ? cards_.erase(it) : std::next(it);
  }
  return !change || (saveCards(err) && syncCards(err));
}

bool BathyDb::needsRepair() const {
  for (const DbSource& d : sources_)
    if (!DepthTile::plausible(d.zmin * 1000.0) || !DepthTile::plausible(d.zmax * 1000.0)) return true;
  return false;
}

bool BathyDb::repairStats(std::string& err) {
  std::vector<DbCell*> cells = allCells(err);
  // Bases créées avant le filtre des valeurs de remplissage : statistiques
  // recalculées sur les tuiles natives (les valeurs aberrantes sont ignorées
  // à la lecture), une fois pour toutes.
  for (DbSource& d : sources_) {
    if (DepthTile::plausible(d.zmin * 1000.0) && DepthTile::plausible(d.zmax * 1000.0)) continue;
    long long count = 0;
    int32_t lo = INT32_MAX, hi = INT32_MIN;
    for (DbCell* c : cells) {
      sqlite3_stmt* q = nullptr;
      if (sqlite3_prepare_v2(c->db, "SELECT data FROM src_tiles WHERE src=? AND z=?", -1, &q,
                             nullptr) != SQLITE_OK)
        continue;
      sqlite3_bind_int64(q, 1, d.id);
      sqlite3_bind_int(q, 2, d.level);
      DepthTile t;
      std::string e;
      while (sqlite3_step(q) == SQLITE_ROW) {
        const uint8_t* b = (const uint8_t*)sqlite3_column_blob(q, 0);
        if (!b || !DecodeTile(b, (size_t)sqlite3_column_bytes(q, 0), t, e)) continue;
        for (int32_t v : t.v)
          if (v != DepthTile::kEmpty) { ++count; lo = std::min(lo, v); hi = std::max(hi, v); }
      }
      sqlite3_finalize(q);
    }
    if (!count) continue;
    d.count = count; d.zmin = lo / 1000.f; d.zmax = hi / 1000.f;
    for (DbCell* c : cells) {
      sqlite3_stmt* q = nullptr;
      if (sqlite3_prepare_v2(c->db, "UPDATE sources SET zmin=?, zmax=?, count=? WHERE id=?", -1, &q,
                             nullptr) != SQLITE_OK)
        continue;
      sqlite3_bind_double(q, 1, d.zmin);
      sqlite3_bind_double(q, 2, d.zmax);
      sqlite3_bind_int64(q, 3, d.count);
      sqlite3_bind_int64(q, 4, d.id);
      sqlite3_step(q);
      sqlite3_finalize(q);
    }
  }
  return true;
}

const DbSource* BathyDb::source(int64_t id) const {
  for (const auto& s : sources_)
    if (s.id == id) return &s;
  return nullptr;
}

bool BathyDb::readSrc(int64_t id, int z, int x, int y, DepthTile& t) {
  if (pendingSrc_ && !flushWrites(flushErr_)) return false;  // lecture après écriture
  std::string err;
  DbCell* c = cellFor(z, x, y, false, err);
  if (!c) return false;
  sqlite3_stmt* s = c->prep(c->getSrc, "SELECT data FROM src_tiles WHERE src=? AND z=? AND x=? AND y=?");
  sqlite3_bind_int64(s, 1, id);
  sqlite3_bind_int(s, 2, z); sqlite3_bind_int(s, 3, x); sqlite3_bind_int(s, 4, y);
  return c->getBlob(s, t);
}

// Écritures de tuiles regroupées : l'encodage (prédiction + compression) est
// réparti sur les cœurs, l'écriture SQLite reste séquentielle
bool BathyDb::writeSrc(int64_t id, int z, int x, int y, const DepthTile& t, std::string& err) {
  if (t.count() == 0) return true;  // tuile vide : rien à écrire
  pending_.push_back({false, id, z, x, y, t});
  ++pendingSrc_;
  return pending_.size() < kWriteBatch || flushWrites(err);
}

bool BathyDb::writeMerged(int z, int x, int y, DepthTile&& t, std::string& err) {
  pending_.push_back({true, 0, z, x, y, std::move(t)});
  ++pendingMerged_;
  return pending_.size() < kWriteBatch || flushWrites(err);
}

bool BathyDb::flushWrites(std::string& err) {
  if (pending_.empty()) return true;
  const size_t n = pending_.size();
  std::vector<std::vector<uint8_t>> blobs(n);
  std::vector<int32_t> lo(n, INT32_MAX), hi(n, INT32_MIN);
  std::atomic<size_t> next(0);
  auto work = [&]() {
    for (size_t k; (k = next++) < n;) {
      EncodeTile(pending_[k].t, blobs[k]);
      if (pending_[k].merged)
        for (int32_t v : pending_[k].t.v)
          if (v != DepthTile::kEmpty) { lo[k] = std::min(lo[k], v); hi[k] = std::max(hi[k], v); }
    }
  };
  const unsigned hw = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
  std::vector<std::thread> th;
  for (unsigned w = 1; w < hw && w < n; ++w) th.emplace_back(work);
  work();
  for (auto& t : th) t.join();
  bool ok = true;
  for (size_t k = 0; k < n && ok; ++k) {
    const PendingWrite& w = pending_[k];
    if (blobs[k].empty()) continue;
    DbCell* c = cellFor(w.z, w.x, w.y, true, err);
    if (!c || !c->begin(err)) { ok = false; break; }
    sqlite3_stmt* s;
    if (w.merged) {
      s = c->prep(c->putMerged, "INSERT OR REPLACE INTO merged VALUES(?,?,?,?,?,?)");
      sqlite3_bind_int(s, 1, w.z); sqlite3_bind_int(s, 2, w.x); sqlite3_bind_int(s, 3, w.y);
      sqlite3_bind_double(s, 4, lo[k] / 1000.0);
      sqlite3_bind_double(s, 5, hi[k] / 1000.0);
      sqlite3_bind_blob(s, 6, blobs[k].data(), (int)blobs[k].size(), SQLITE_STATIC);
    } else {
      s = c->prep(c->putSrc, "INSERT OR REPLACE INTO src_tiles VALUES(?,?,?,?,?)");
      sqlite3_bind_int64(s, 1, w.id);
      sqlite3_bind_int(s, 2, w.z); sqlite3_bind_int(s, 3, w.x); sqlite3_bind_int(s, 4, w.y);
      sqlite3_bind_blob(s, 5, blobs[k].data(), (int)blobs[k].size(), SQLITE_STATIC);
    }
    if (sqlite3_step(s) != SQLITE_DONE) { err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(c->db); ok = false; }
    sqlite3_reset(s);
  }
  pending_.clear();
  pendingSrc_ = pendingMerged_ = 0;
  return ok;
}

bool BathyDb::readMerged(int z, int x, int y, DepthTile& t) {
  if (pendingMerged_ && !flushWrites(flushErr_)) return false;
  std::string err;
  DbCell* c = cellFor(z, x, y, false, err);
  if (!c) return false;
  sqlite3_stmt* s = c->prep(c->getMerged, "SELECT data FROM merged WHERE z=? AND x=? AND y=?");
  sqlite3_bind_int(s, 1, z); sqlite3_bind_int(s, 2, x); sqlite3_bind_int(s, 3, y);
  return c->getBlob(s, t);
}

bool BathyDb::upsertSource(const DbSource& d, std::string& err) {
  if (!flushWrites(err)) return false;
  for (auto& kv : cells_) {
    DbCell* c = kv.second.get();
    // fichiers où la source a des tuiles (ou déjà une ligne)
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(c->db,
                       "SELECT 1 FROM src_tiles WHERE src=?1 UNION ALL SELECT 1 FROM rejected WHERE src=?1 "
                       "UNION ALL SELECT 1 FROM sources WHERE id=?1 LIMIT 1",
                       -1, &q, nullptr);
    sqlite3_bind_int64(q, 1, d.id);
    const bool has = sqlite3_step(q) == SQLITE_ROW;
    sqlite3_finalize(q);
    if (!has) continue;
    if (!c->begin(err)) return false;
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(c->db,
                       "INSERT OR REPLACE INTO sources (id,name,path,date,level,res,rank,visible,crs,vref,zmin,zmax,"
                       "count,lonmin,lonmax,latmin,latmax,imported,grp,params,info,datum,vunit,vlo,vhi,tech) "
                       "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)", -1,
                       &s, nullptr);
    int k = 1;
    sqlite3_bind_int64(s, k++, d.id);
    sqlite3_bind_text(s, k++, d.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, k++, d.path.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, k++, d.date.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(s, k++, d.level);
    sqlite3_bind_double(s, k++, d.res);
    sqlite3_bind_int(s, k++, d.rank);
    sqlite3_bind_int(s, k++, d.visible ? 1 : 0);
    sqlite3_bind_text(s, k++, d.crs.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, k++, d.vref.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(s, k++, d.zmin);
    sqlite3_bind_double(s, k++, d.zmax);
    sqlite3_bind_int64(s, k++, d.count);
    sqlite3_bind_double(s, k++, d.lonMin);
    sqlite3_bind_double(s, k++, d.lonMax);
    sqlite3_bind_double(s, k++, d.latMin);
    sqlite3_bind_double(s, k++, d.latMax);
    sqlite3_bind_text(s, k++, d.imported.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, k++, d.group.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, k++, d.params.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, k++, d.info.c_str(), -1, SQLITE_TRANSIENT);
    if (d.datum == (int)Datum::Legacy) sqlite3_bind_null(s, k++);
    else sqlite3_bind_int(s, k++, d.datum);
    sqlite3_bind_text(s, k++, d.vunit.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(s, k++, d.vlo);
    sqlite3_bind_double(s, k++, d.vhi);
    sqlite3_bind_text(s, k++, d.tech.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(s);
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE) { err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(c->db); return false; }
  }
  return true;
}

bool BathyDb::commitAll(std::string& err) {
  if (!flushWrites(err)) return false;
  if (!flushErr_.empty()) { err = flushErr_; flushErr_.clear(); return false; }
  bool ok = true;
  for (auto& kv : cells_) ok = kv.second->commit(err) && ok;
  return ok;
}

// ------------------------------------------------------------- fusion
bool BathyDb::remergeTile(int z, int x, int y, DbPriority prio, std::string& err) {
  // imagerie : « plus faible valeur » sans objet -> meilleure résolution puis plus récente
  if (kind_ == DbKind::Imagery && prio == DbPriority::Shoalest) prio = DbPriority::ResolutionDate;
  double lonW, lonE, latS, latN;
  TileBounds(z, x, y, lonW, lonE, latS, latN);
  std::vector<const DbSource*> cand;
  for (const auto& s : sources_)
    if (s.visible && s.lonMax >= lonW && s.lonMin <= lonE && s.latMax >= latS && s.latMin <= latN)
      cand.push_back(&s);
  std::sort(cand.begin(), cand.end(),
            [prio](const DbSource* a, const DbSource* b) { return Before(*a, *b, prio); });
  DepthTile m;
  m.reset();
  std::vector<uint8_t> idx(DepthTile::kN, 0);
  std::vector<int64_t> ids;
  // tuiles des sources, par ordre de priorité
  std::vector<std::pair<const DbSource*, DepthTile>> got;
  bool anyInterp = false;
  for (const DbSource* s : cand) {
    DepthTile t;
    const int d = z - s->level;
    bool have;
    if (d <= 0) {
      have = readSrc(s->id, z, x, y, t);
    } else {  // source plus grossière : pixels répétés
      DepthTile p;
      have = d < 31 && readSrc(s->id, s->level, x >> d, y >> d, p);
      if (have) {
        t.reset();
        const long long gx0 = (long long)x * kTileSize, gy0 = (long long)y * kTileSize;
        const long long px0 = (long long)(x >> d) * kTileSize, py0 = (long long)(y >> d) * kTileSize;
        for (int j = 0; j < 256; ++j) {
          const long long sj = ((gy0 + j) >> d) - py0;
          for (int i = 0; i < 256; ++i) {
            const long long si = ((gx0 + i) >> d) - px0;
            t.v[j * 256 + i] = p.v[(size_t)(sj * 256 + si)];  // sj, si < 256
            if (const uint8_t f = p.flags((int)(sj * 256 + si))) t.setFlags(j * 256 + i, f);
          }
        }
      }
    }
    if (!have) continue;
    anyInterp = anyInterp || !t.interp.empty();
    got.emplace_back(s, std::move(t));
  }
  // passe 1 : sondes mesurées ; passe 2 : valeurs interpolées dans les vides
  std::vector<int> slotOf(got.size(), -1);
  for (int pass = 0; pass < (anyInterp ? 2 : 1); ++pass) {
    for (size_t g = 0; g < got.size(); ++g) {
      const DepthTile& t = got[g].second;
      for (int k = 0; k < DepthTile::kN; ++k) {
        const int32_t v = t.v[k];
        if (v == DepthTile::kEmpty || t.isInterp(k) != (pass == 1)) continue;
        bool take;
        if (pass == 0) take = m.v[k] == DepthTile::kEmpty || (prio == DbPriority::Shoalest && v < m.v[k]);
        else take = m.v[k] == DepthTile::kEmpty ||
                    (m.isInterp(k) && prio == DbPriority::Shoalest && v < m.v[k]);
        if (!take) continue;
        if (slotOf[g] < 0) {
          if (ids.size() >= 255) continue;
          slotOf[g] = (int)ids.size();
          ids.push_back(got[g].first->id);
        }
        m.v[k] = v;
        idx[k] = (uint8_t)slotOf[g];
        m.setFlags(k, pass == 1 ? 1 : (uint8_t)(t.flags(k) & 2));
      }
    }
  }
  DbCell* c = cellFor(z, x, y, !ids.empty(), err);
  if (!c) return ids.empty();
  if (!c->begin(err)) return false;
  if (ids.empty()) {
    if (pendingMerged_ && !flushWrites(err)) return false;
    sqlite3_stmt* s = c->prep(c->delMerged, "DELETE FROM merged WHERE z=? AND x=? AND y=?");
    sqlite3_bind_int(s, 1, z); sqlite3_bind_int(s, 2, x); sqlite3_bind_int(s, 3, y);
    sqlite3_step(s);
    return true;
  }
  m.srcIds = ids;
  if (ids.size() > 1) m.src = idx;
  return writeMerged(z, x, y, std::move(m), err);
}

bool BathyDb::remergeSet(const std::set<Key>& keys, DbPriority prio, std::string& err,
                         const DbProgress& progress, const std::atomic<bool>* cancel) {
  size_t k = 0;
  for (const Key& key : keys) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    if (!remergeTile(std::get<0>(key), std::get<1>(key), std::get<2>(key), prio, err)) return false;
    if (progress && (++k % 64 == 0 || k == keys.size()))
      progress((float)k / keys.size(), pd::tr("Fusion des tuiles"));
  }
  return true;
}

// Tuiles fusionnées existantes plus fines que la source, dans son emprise
void BathyDb::affectedByBox(const DbSource& s, std::set<Key>& keys) {
  std::string err;
  for (DbCell* c : allCells(err)) {
    for (int z = s.level + 1; z <= kDbMaxLevel; ++z) {
      double x0, y0, x1, y1;
      LonLatToPixel(z, s.lonMin, s.latMax, x0, y0);
      LonLatToPixel(z, s.lonMax, s.latMin, x1, y1);
      sqlite3_stmt* q = nullptr;
      sqlite3_prepare_v2(c->db, "SELECT x,y FROM merged WHERE z=? AND x BETWEEN ? AND ? AND y BETWEEN ? AND ?",
                         -1, &q, nullptr);
      sqlite3_bind_int(q, 1, z);
      sqlite3_bind_int64(q, 2, (long long)std::floor(x0 / kTileSize));
      sqlite3_bind_int64(q, 3, (long long)std::floor(x1 / kTileSize));
      sqlite3_bind_int64(q, 4, (long long)std::floor(y0 / kTileSize));
      sqlite3_bind_int64(q, 5, (long long)std::floor(y1 / kTileSize));
      while (sqlite3_step(q) == SQLITE_ROW)
        keys.insert(Key(z, sqlite3_column_int(q, 0), sqlite3_column_int(q, 1)));
      sqlite3_finalize(q);
    }
  }
}

// ------------------------------------------------------------- import
void BathyDb::rollbackAll() {
  pending_.clear();
  pendingSrc_ = pendingMerged_ = 0;
  flushErr_.clear();
  for (auto& kv : cells_) kv.second->rollback();
  std::string e;
  reloadSources(e);
}

namespace {

// Levé maillé (import d'une grille ou d'une image, imagerie reçue de HydroBridge) : écart toléré entre deux nœuds,
// en pixels du niveau `zs` (la maille en pixels ; 2 si elle est inconnue)
int GridFillSpan(double step, double midLat, int zs) {
  const double pxM = 156543.03392804097 * std::cos(midLat * M_PI / 180.0) / std::ldexp(1.0, zs);
  return step > 0 ? std::max(2, std::min(16, (int)std::ceil(step / pxM + 0.25))) : 2;
}

// Une passe du comblement d'une tuile `key` (le long des lignes si `horiz`, sinon des colonnes) : pixels vides entre
// deux nœuds distants de `k` pixels au plus, interpolés linéairement (`nearest` : nœud le plus proche, pour des
// classes) et marqués « comblés » ; voisins lus par
// `tileAt` (nul : tuile absente). Rend vrai si `out` (copie de `t`) a changé.
bool FillGridPass(const DepthTile& t, const std::pair<int, int>& key, bool horiz, int k,
                  const std::function<const DepthTile*(const std::pair<int, int>&)>& tileAt, DepthTile& out,
                  bool nearest = false) {
  using TK = std::pair<int, int>;
  auto at = [&](int i, int j) -> int32_t {
    TK o = key;
    while (i < 0) { o.first--; i += 256; }
    while (i > 255) { o.first++; i -= 256; }
    while (j < 0) { o.second--; j += 256; }
    while (j > 255) { o.second++; j -= 256; }
    if (o == key) return t.v[j * 256 + i];
    const DepthTile* n2 = tileAt(o);
    return n2 ? n2->v[j * 256 + i] : DepthTile::kEmpty;
  };
  bool changed = false;
  out = t;
  for (int j = 0; j < 256; ++j)
    for (int i = 0; i < 256; ++i) {
      if (t.v[j * 256 + i] != DepthTile::kEmpty) continue;
      int32_t va = DepthTile::kEmpty, vb = DepthTile::kEmpty;
      int da = 0, db = 0;
      for (int d = 1; d < k && va == DepthTile::kEmpty; ++d) {
        va = horiz ? at(i - d, j) : at(i, j - d);
        da = d;
      }
      if (va == DepthTile::kEmpty) continue;
      for (int d = 1; d + da <= k && vb == DepthTile::kEmpty; ++d) {
        vb = horiz ? at(i + d, j) : at(i, j + d);
        db = d;
      }
      if (vb == DepthTile::kEmpty) continue;
      out.v[j * 256 + i] = nearest ? (da <= db ? va : vb) : (int32_t)std::llround(va + (double)(vb - va) * da / (da + db));
      out.setFill(j * 256 + i, true);
      changed = true;
    }
  return changed;
}

}  // namespace

bool BathyDb::importCloud(const PointCloud& pc, DbSource meta, bool gridded, DbPriority prio,
                          std::string& err, const DbProgress& progress,
                          const std::atomic<bool>* cancel, int64_t* newId, const std::vector<SoundingEdit>* edits) {
  // échec ou arrêt : la source partiellement écrite est annulée
  if (pc.empty()) { err = pd::tr("Source vide"); return false; }
  try {
    if (importCloudImpl(&pc, nullptr, 0.5 * (pc.latMin + pc.latMax), meta, gridded, prio, err, progress,
                        cancel, newId, edits))
      return true;
  } catch (const std::bad_alloc&) {  // mémoire épuisée : la base reste telle qu'avant
    err = MemImportMessage();
  }
  rollbackAll();
  return false;
}

bool BathyDb::importCloudStream(const CloudFeed& feed, double midLat, DbSource meta, bool gridded,
                                DbPriority prio, std::string& err, const DbProgress& progress,
                                const std::atomic<bool>* cancel, int64_t* newId,
                                const std::vector<SoundingEdit>* edits) {
  try {
    if (importCloudImpl(nullptr, &feed, midLat, meta, gridded, prio, err, progress, cancel, newId, edits))
      return true;
  } catch (const std::bad_alloc&) {
    err = MemImportMessage();
  }
  rollbackAll();
  return false;
}

// Surface interpolée dans les pixels vides d'un nuage, au niveau `zl` des sondes (une seule surface, la même à
// toutes les échelles), sans franchir une arête de plus de D ni garder les sondes presque alignées. Calcul tuile par
// tuile avec une marge de D (sommets des tuiles voisines, lus par `get` parmi `keys`) ; `only` : tuiles cibles (mise
// à jour d'une zone), sinon `keys` et leur marge. Les tuiles cibles nouvelles sont ajoutées à `keys`.
bool BathyDb::interpolateTiles(const DbSource& meta, double midLat, int zl, std::set<std::pair<int, int>>& keys,
                               const std::vector<std::pair<int, int>>* only,
                               const std::function<const DepthTile*(const std::pair<int, int>&)>& get,
                               const std::function<bool(const std::pair<int, int>&, DepthTile&)>& put, float p0,
                               float p1, const DbProgress& progress, const std::atomic<bool>* cancel,
                               long long& nInterp, std::string& err) {
  using TK = std::pair<int, int>;
  const double pxM = 156543.03392804097 * std::cos(midLat * M_PI / 180.0) / std::ldexp(1.0, zl);
  const double Dpx = meta.interpD / std::max(1e-6, pxM);
  if (Dpx < 1.5) return true;
  // marge de sommets autour de la tuile : D (TIN, IDW) ; 2 D pour le voisin
  // naturel, dont la valeur dépend des sondes jusqu'à ~1,2 D (sinon coupure
  // droite au bord des tuiles)
  const InterpMethod method = (InterpMethod)meta.interpMethod;
  const double Mpx = (method == InterpMethod::NaturalNeighbour ? 2.0 : 1.0) * Dpx + 2;
  const int mt = std::max(1, (int)std::ceil(Mpx / 256.0));
  struct Vx { int32_t x, y, v; };
  std::map<TK, std::vector<Vx>> vcache;
  auto vertsOf = [&](const TK& k) -> const std::vector<Vx>& {
    auto it = vcache.find(k);
    if (it != vcache.end()) return it->second;
    std::vector<Vx>& out = vcache[k];
    const DepthTile* t = get(k);
    if (t)
      for (int q = 0; q < DepthTile::kN; ++q)
        if (t->v[q] != DepthTile::kEmpty && !t->isInterp(q))
          out.push_back({k.first * 256 + (q & 255), k.second * 256 + (q >> 8), t->v[q]});
    return out;
  };
  std::vector<TK> targets;
  if (only) {  // mise à jour d'une zone : ces tuiles seulement
    targets = *only;
  } else {
    std::set<TK> tset;
    for (const TK& k : keys)
      for (int dy = -mt; dy <= mt; ++dy)
        for (int dx = -mt; dx <= mt; ++dx) tset.insert(TK(k.first + dx, k.second + dy));
    targets.assign(tset.begin(), tset.end());
  }
  std::sort(targets.begin(), targets.end(), [](const TK& u, const TK& v) {
    return u.second != v.second ? u.second < v.second : u.first < v.first;
  });
  std::set<TK> added;
  size_t q = 0;
  std::vector<double> xy, seg;
  const bool shoreOn = shore_ && land_ && land_->isOpen() && meta.datum == (int)Datum::Free;
  const bool shoreBase = !landUnknown_ && !(customWater_ && land_ && land_->hasCustomPolygons());
  const double shoreStep = std::min(16.0, std::max(2.0, Dpx / 4));
  std::vector<int32_t> val;
  std::vector<int> filled;  // pixels remplis (i, j) pour une autre méthode que le TIN
  const double D2 = Dpx * Dpx;
  for (const TK& T : targets) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    if (progress && (++q % 16 == 0))
      progress(p0 + (p1 - p0) * q / targets.size(), pd::tr("Interpolation entre les sondes"));
    for (auto it = vcache.begin(); it != vcache.end();)  // rangées passées
      it = it->first.second < T.second - mt ? vcache.erase(it) : std::next(it);
    const double bx0 = T.first * 256.0 - Mpx, bx1 = T.first * 256.0 + 256 + Mpx;
    const double by0 = T.second * 256.0 - Mpx, by1 = T.second * 256.0 + 256 + Mpx;
    xy.clear();
    val.clear();
    for (int dy = -mt; dy <= mt; ++dy)
      for (int dx = -mt; dx <= mt; ++dx) {
        const TK k(T.first + dx, T.second + dy);
        if (!keys.count(k)) continue;
        for (const Vx& p : vertsOf(k)) {
          const double px = p.x + 0.5, py = p.y + 0.5;
          if (px < bx0 || px > bx1 || py < by0 || py > by1) continue;
          xy.push_back(px - T.first * 256.0);
          xy.push_back(py - T.second * 256.0);
          val.push_back(p.v);
        }
      }
    if (val.size() < 3) continue;
    // trait de côte = isobathe 0 du plan d'eau (sources non rattachées) :
    // sommets virtuels le long du rivage, pour l'interpolation seulement
    // (jamais rangés comme sondes) ; triangles faits de seuls sommets
    // virtuels ignorés, arêtes > D toujours écartées
    const size_t nReal = val.size();
    if (shoreOn) {
      if (!land_->shoreSegments(zl, T.first * 256.0 - Mpx, T.second * 256.0 - Mpx,
                                T.first * 256.0 + 256 + Mpx, T.second * 256.0 + 256 + Mpx, shoreBase,
                                true, seg, err))
        return false;
      for (size_t q = 0; q + 3 < seg.size(); q += 4) {
        const double ax = seg[q] - T.first * 256.0, ay = seg[q + 1] - T.second * 256.0;
        const double dx = seg[q + 2] - seg[q], dy = seg[q + 3] - seg[q + 1];
        const int n = std::max(1, (int)std::ceil(std::hypot(dx, dy) / shoreStep));
        for (int k = 0; k < n; ++k) {  // extrémité suivante : début du segment suivant
          const double x = ax + dx * k / n, y = ay + dy * k / n;
          if (x < -Mpx || x > 256 + Mpx || y < -Mpx || y > 256 + Mpx) continue;
          xy.push_back(x);
          xy.push_back(y);
          val.push_back(0);
        }
      }
    }
    const DepthTile* base = keys.count(T) ? get(T) : nullptr;
    DepthTile out;
    if (base) out = *base;
    else out.reset();
    bool changed = false;
    filled.clear();
    const auto tri = Triangulate(xy);
    for (size_t t = 0; t + 2 < tri.size(); t += 3) {
      const size_t ia = tri[t], ib = tri[t + 1], ic = tri[t + 2];
      if (ia >= nReal && ib >= nReal && ic >= nReal) continue;  // rivage seul
      const double x0 = xy[2 * ia], y0 = xy[2 * ia + 1], x1 = xy[2 * ib], y1 = xy[2 * ib + 1];
      const double x2 = xy[2 * ic], y2 = xy[2 * ic + 1];
      if (std::max({x0, x1, x2}) < 0 || std::min({x0, x1, x2}) > 256 ||
          std::max({y0, y1, y2}) < 0 || std::min({y0, y1, y2}) > 256)
        continue;  // hors de la tuile
      const double e0 = (x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0);
      const double e1 = (x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1);
      const double e2 = (x0 - x2) * (x0 - x2) + (y0 - y2) * (y0 - y2);
      const double L2 = std::max({e0, e1, e2});
      if (L2 > D2) continue;  // arête plus longue que D
      const double den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2);
      if (std::fabs(den) < 1e-9) continue;
      {  // sondes presque alignées (profil unique, route sinueuse) : plus grand angle
         // proche de 180° ; les triangles fins entre deux lignes sont gardés
        const double b2 = std::min({e0, e1, e2}), a2 = e0 + e1 + e2 - L2 - b2;
        if ((a2 + b2 - L2) / (2 * std::sqrt(a2 * b2) + 1e-30) < -0.985) continue;
      }
      const int i0 = std::max(0, (int)std::floor(std::min({x0, x1, x2})));
      const int i1 = std::min(255, (int)std::ceil(std::max({x0, x1, x2})));
      const int j0 = std::max(0, (int)std::floor(std::min({y0, y1, y2})));
      const int j1 = std::min(255, (int)std::ceil(std::max({y0, y1, y2})));
      for (int j = j0; j <= j1; ++j)
        for (int i = i0; i <= i1; ++i) {
          const int k = j * 256 + i;
          if (out.v[k] != DepthTile::kEmpty) continue;  // mesuré (ou déjà rempli)
          const double px = i + 0.5, py = j + 0.5;
          const double wa = ((y1 - y2) * (px - x2) + (x2 - x1) * (py - y2)) / den;
          const double wb = ((y2 - y0) * (px - x2) + (x0 - x2) * (py - y2)) / den;
          const double wc = 1 - wa - wb;
          if (wa < -1e-9 || wb < -1e-9 || wc < -1e-9) continue;
          out.v[k] = (int32_t)std::lround(wa * val[ia] + wb * val[ib] + wc * val[ic]);
          out.setInterp(k, true);
          changed = true;
          ++nInterp;
          if (method != InterpMethod::Tin) { filled.push_back(i); filled.push_back(j); }
        }
    }
    if (!changed) continue;
    // autre méthode : mêmes pixels (zone du TIN limité par D), autres valeurs
    if (method != InterpMethod::Tin && !filled.empty()) {
      std::vector<double> dval(val.begin(), val.end()), res;
      InterpolatePixels(method, xy, dval, filled, Dpx, res);
      for (size_t q = 0; q < res.size(); ++q)
        if (std::isfinite(res[q]))
          out.v[filled[2 * q + 1] * 256 + filled[2 * q]] = (int32_t)std::lround(res[q]);
      filled.clear();
    }
    if (!keys.count(T)) added.insert(T);
    if (!put(T, out)) return false;
  }
  for (const TK& k : added) keys.insert(k);
  return true;
}

bool BathyDb::importCloudImpl(const PointCloud* whole, const CloudFeed* feed, double midLat,
                              DbSource meta, bool gridded, DbPriority prio, std::string& err,
                              const DbProgress& progress, const std::atomic<bool>* cancel,
                              int64_t* newId, const std::vector<SoundingEdit>* edits) {
  if (needsMigration()) {
    err = pd::tr("Base d'une version antérieure : la migrer vers le niveau moyen avant d'importer "
                 "(Gestion des données)");
    return false;
  }
  // Référence d'origine : profondeurs ramenées au niveau moyen à la répartition
  // (profondeur_NM = profondeur + S), surfaces calculées au besoin
  if (meta.datum == (int)Datum::Legacy) meta.datum = (int)Datum::Cd;
  if (kind_ == DbKind::Imagery) meta.datum = (int)Datum::Free;  // imagerie : valeurs gardées telles quelles
  const bool convert = DatumHasSurface((Datum)meta.datum);
  DatumSampler vS(datum_, (Datum)meta.datum);
  size_t noDatum = 0;
  // surface interpolée calculée au niveau des sondes : pixel d'au moins D / 128
  // (coût de l'interpolation borné, quel que soit le D choisi)
  if (!gridded && meta.interpD > 0) meta.res = std::max(meta.res, meta.interpD / 128.0);
  const int zs = meta.level > 0 ? meta.level : LevelForResolution(meta.res, midLat);
  std::mt19937_64 rng((uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count() ^
                      (uint64_t)std::random_device{}());
  meta.id = (int64_t)(rng() >> 2) + 1;
  meta.level = zs;
  if (meta.imported.empty()) meta.imported = Today();
  if (meta.date.empty()) meta.date = meta.imported;
  int maxRank = -1;
  for (const auto& s : sources_) maxRank = std::max(maxRank, s.rank);
  meta.rank = maxRank + 1;
  if (whole) {
    meta.lonMin = whole->lonMin; meta.lonMax = whole->lonMax;
    meta.latMin = whole->latMin; meta.latMax = whole->latMax;
  } else {  // par blocs : emprise cumulée
    meta.lonMin = meta.latMin = 1e9;
    meta.lonMax = meta.latMax = -1e9;
  }

  // Tuiles du niveau natif : en mémoire si la source est de taille raisonnable
  // (une seule écriture par tuile), sinon écrites au fil de l'eau
  using TK = std::pair<int, int>;
  bool inMemory = false;  // par blocs : toujours au fil de l'eau
  if (whole) {
    double gx0, gy0, gx1, gy1;
    LonLatToPixel(zs, whole->lonMin, whole->latMax, gx0, gy0);
    LonLatToPixel(zs, whole->lonMax, whole->latMin, gx1, gy1);
    const double tileBound = (std::floor(gx1 / 256) - std::floor(gx0 / 256) + 1) *
                             (std::floor(gy1 / 256) - std::floor(gy0 / 256) + 1);
    inMemory = tileBound <= 700;  // ~180 Mo au plus
  }
  std::map<TK, DepthTile> mem;             // tuiles en mémoire (toutes si inMemory)
  std::map<TK, uint64_t> used;
  std::set<TK> keysZs;                     // tuiles déjà écrites (mode flux)
  uint64_t clock = 0;
  // Écrit des tuiles sorties de la mémoire, fusionnées avec leur version déjà
  // écrite : toutes les relectures d'abord, puis toutes les écritures (une
  // relecture force l'écriture de ce qui attend : une par une, l'écriture
  // groupée et la compression sur plusieurs cœurs étaient perdues).
  auto flushSet = [&](const std::vector<TK>& keys) -> bool {
    for (const TK& key : keys) {
      if (!keysZs.count(key)) continue;
      DepthTile& t = mem[key];
      DepthTile old;
      if (readSrc(meta.id, zs, key.first, key.second, old))
        for (int k = 0; k < DepthTile::kN; ++k)
          if (old.v[k] != DepthTile::kEmpty && (t.v[k] == DepthTile::kEmpty || old.v[k] < t.v[k]))
            t.v[k] = old.v[k];
    }
    bool ok = true;
    for (const TK& key : keys) {
      keysZs.insert(key);
      ok = ok && writeSrc(meta.id, zs, key.first, key.second, mem[key], err);
      mem.erase(key);
      used.erase(key);
    }
    return ok;
  };

  // 1) répartition des sondes par pixel : plus faible sonde du pixel
  size_t rejected = 0;
  // Sondes rejetées (T20) : verdict du filtre (pc.flag), puis éditions manuelles appliquées au centre du pixel ;
  // rangées à part (table `rejected`), jamais perdues
  const bool hasEdits = edits && !edits->empty();
  double eLon0 = 1e9, eLon1 = -1e9, eLat0 = 1e9, eLat1 = -1e9;
  if (hasEdits) {
    for (const SoundingEdit& e : *edits) {
      double a, b, c, d;
      e.bounds(a, b, c, d);
      eLon0 = std::min(eLon0, a); eLon1 = std::max(eLon1, b); eLat0 = std::min(eLat0, c); eLat1 = std::max(eLat1, d);
    }
    const double m = 2 * 360.0 / std::ldexp(256.0, zs);  // deux pixels : centre du pixel hors du polygone
    eLon0 -= m; eLon1 += m; eLat0 -= m; eLat1 += m;
  }
  std::vector<RejectedSounding> rej;
  long long rejN[4] = {0, 0, 0, 0}, editRestored = 0;
  bool anyFlags = false;
  auto keepPoint = [&](const PointCloud& pc, size_t k, double gx, double gy) -> bool {
    uint8_t f = pc.flag.empty() ? (uint8_t)kSoundKept : pc.flag[k];
    if (hasEdits) {
      const double lo = pc.lon(k), la = pc.lat(k);
      if (lo >= eLon0 && lo <= eLon1 && la >= eLat0 && la <= eLat1) {
        double cl, ca;
        PixelToLonLat(zs, std::floor(gx) + 0.5, std::floor(gy) + 0.5, cl, ca);
        const uint8_t f2 = ApplyEdits(*edits, cl, ca, f);
        if (f2 == kSoundKept && f != kSoundKept) ++editRestored;
        f = f2;
      }
    }
    if (f == kSoundKept) return true;
    ++rejN[std::min<int>(3, f)];
    rej.push_back({meta.id, pc.lon(k), pc.lat(k), pc.z[k], f});
    return false;
  };
  DepthTile* curTile = nullptr;
  TK curKey(0, 0);
  float fed0 = 0.f;  // part déjà lue (par blocs)
  CloudSink bin = [&](const PointCloud& pc, float fed) -> bool {
  if (!whole && !pc.empty()) {
    meta.lonMin = std::min(meta.lonMin, pc.lonMin); meta.lonMax = std::max(meta.lonMax, pc.lonMax);
    meta.latMin = std::min(meta.latMin, pc.latMin); meta.latMax = std::max(meta.latMax, pc.latMax);
  }
  const size_t n = pc.size();
  anyFlags = anyFlags || !pc.flag.empty();
  if (convert && n &&
      !ensureDatum((Datum)meta.datum, pc.lonMin - 0.01, pc.lonMax + 0.01, pc.latMin - 0.01,
                   pc.latMax + 0.01, err, cancel))
    return false;
  // zéro des cartes local : référence d'affichage par défaut
  if (n && meta.datum != (int)Datum::Free && meta.datum != (int)Datum::Cd &&
      !ensureDatum(Datum::Cd, pc.lonMin - 0.01, pc.lonMax + 0.01, pc.latMin - 0.01, pc.latMax + 0.01, err,
                   cancel))
    return false;
  // valeur rangée (mm) : profondeur + S au point ; NaN si la surface manque
  auto stored = [&](size_t k) -> double {
    double z = (double)pc.z[k];
    if (convert) {
      const double S = vS.at(pc.lon(k), pc.lat(k));
      if (std::isnan(S)) { ++noDatum; return NAN; }
      z += S;
    }
    return std::round(z * 1000.0);
  };
  // dépôt d'une sonde (pixel ix, iy du niveau zs, valeur en mm) : la plus faible
  auto put = [&](long long ix, long long iy, int32_t v) -> bool {
    const TK key((int)(ix >> 8), (int)(iy >> 8));
    if (!curTile || key != curKey) {  // points voisins : le plus souvent la même tuile
      DepthTile& t = mem[key];
      if (!t.allocated()) t.reset();
      if (!inMemory) used[key] = ++clock;
      curTile = &t;
      curKey = key;
    }
    int32_t& c = curTile->v[(size_t)(iy & 255) * 256 + (size_t)(ix & 255)];
    if (c == DepthTile::kEmpty || v < c) c = v;
    if (!inMemory && mem.size() > 320) {  // écrit les 64 tuiles les moins récemment touchées
      std::vector<std::pair<uint64_t, TK>> age;
      for (auto& kv : used) age.push_back({kv.second, kv.first});
      std::nth_element(age.begin(), age.begin() + 64, age.end());
      std::vector<TK> out;
      for (int q = 0; q < 64; ++q) out.push_back(age[q].second);
      if (!flushSet(out)) return false;
      curTile = nullptr;
    }
    return true;
  };
  auto step = [&](size_t k) -> bool {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    if (progress) progress(0.4f * (fed0 + (fed - fed0) * k / n), pd::tr("Répartition des sondes"));
    return true;
  };
  if (inMemory) {  // toutes les tuiles en mémoire : ordre du fichier
    for (size_t k = 0; k < n; ++k) {
      double gx, gy;
      LonLatToPixel(zs, pc.lon(k), pc.lat(k), gx, gy);
      if (!keepPoint(pc, k, gx, gy)) continue;
      const double mm = stored(k);
      if (!DepthTile::plausible(mm)) { ++rejected; continue; }  // remplissage, NaN
      if (!put((long long)std::floor(gx), (long long)std::floor(gy), (int32_t)mm)) return false;
      if ((k & 0xFFFFF) == 0 && !step(k)) return false;
    }
  } else {
    // Mode flux : sondes triées par tuile, par paquets de 4 M (64 Mo), pour que
    // chaque tuile ne soit visitée qu'une fois par paquet. Sinon une route de
    // sondes repasse sans cesse par des tuiles déjà écrites sur disque (relues,
    // fusionnées, réécrites) : 16 s au lieu de 7 pour 10 M sondes en lignes.
    struct SP { uint64_t key; uint32_t pix; int32_t v; };
    std::vector<SP> sp;
    const size_t kChunk = (size_t)4 << 20;
    for (size_t c0 = 0; c0 < n; c0 += kChunk) {
      if (!step(c0)) return false;
      const size_t c1 = std::min(n, c0 + kChunk);
      sp.clear();
      sp.reserve(c1 - c0);
      for (size_t k = c0; k < c1; ++k) {
        double gx, gy;
        LonLatToPixel(zs, pc.lon(k), pc.lat(k), gx, gy);
        if (!keepPoint(pc, k, gx, gy)) continue;
        const double mm = stored(k);
        if (!DepthTile::plausible(mm)) { ++rejected; continue; }  // remplissage, NaN
        const long long px = (long long)std::floor(gx), py = (long long)std::floor(gy);
        // clé : rangée puis colonne de tuile (indices de tuile >= 0 en Web Mercator)
        sp.push_back({((uint64_t)(uint32_t)(py >> 8) << 32) | (uint32_t)(px >> 8),
                      (uint32_t)((py & 255) * 256 + (px & 255)), (int32_t)mm});
      }
      std::sort(sp.begin(), sp.end(), [](const SP& a, const SP& b) { return a.key < b.key; });
      for (const SP& p : sp) {
        const long long tx = (long long)(uint32_t)p.key, ty = (long long)(uint32_t)(p.key >> 32);
        if (!put(tx * 256 + (p.pix & 255), ty * 256 + (p.pix >> 8), p.v)) return false;
      }
    }
    std::vector<SP>().swap(sp);
  }
  if (rej.size() >= ((size_t)1 << 20) && !writeRejected(rej, err)) return false;  // mémoire bornée
  fed0 = fed;
  return true;
  };
  if (whole) {
    if (!bin(*whole, 1.f)) return false;
  } else {
    // une erreur dans `bin` (écriture, arrêt) arrête la lecture : err renseigné
    if (!(*feed)(bin, err) || !err.empty()) {
      if (err.empty()) err = pd::tr("Aucune sonde importée");
      return false;
    }
    if (meta.lonMin > meta.lonMax) { err = pd::tr("Aucune sonde importée"); return false; }
  }
  if (!inMemory) {
    while (!mem.empty()) {
      std::vector<TK> out;
      for (auto it = mem.begin(); it != mem.end() && out.size() < 64; ++it) out.push_back(it->first);
      if (!flushSet(out)) return false;
    }
  } else {
    for (auto& kv : mem) keysZs.insert(kv.first);
  }

  // accès aux tuiles natives (mémoire, sinon base avec petit cache)
  std::map<TK, DepthTile> rcache;
  auto tileAt = [&](const TK& key) -> const DepthTile* {
    auto m = mem.find(key);
    if (m != mem.end()) return &m->second;
    if (!keysZs.count(key)) return nullptr;
    auto it = rcache.find(key);
    if (it == rcache.end()) {
      if (rcache.size() > 48) rcache.clear();
      DepthTile t;
      if (!readSrc(meta.id, zs, key.first, key.second, t)) return nullptr;
      it = rcache.emplace(key, std::move(t)).first;
    }
    return &it->second;
  };

  // 2) levé maillé rééchantillonné : pixels vides entre deux nœuds de la grille
  //    (pixel plus fin que la maille, rangées et colonnes « sautées ») comblés
  //    par interpolation linéaire entre les deux nœuds, d'abord le long des
  //    lignes puis des colonnes (bilinéaire) ; seulement entre deux nœuds
  //    (bords et trous de la grille gardés). Pixels marqués « comblés » :
  //    jamais pris comme sondes chiffrées. Écart toléré : la maille en pixels
  //    (1 pixel vide si elle est inconnue).
  //    Une tuile comblée ne remplace l'originale qu'après le passage de ses deux voisines le long de la passe
  //    (elles lisent ses nœuds d'origine) : parcours rangée par rangée (passe horizontale) ou colonne par colonne
  //    (verticale), tuiles comblées gardées seulement le temps de ces deux voisines (mémoire bornée, quelle que
  //    soit la taille du levé ; T17).
  if (gridded) {
    const int kx = GridFillSpan(meta.gridStepX, midLat, zs), ky = GridFillSpan(meta.gridStepY, midLat, zs);
    size_t q = 0;
    for (int pass = 0; pass < 2; ++pass) {
      const bool horiz = pass == 0;
      const int k = horiz ? kx : ky;  // deux nœuds au plus k pixels l'un de l'autre
      // ordre du parcours : le long de la passe en dernier (voisines consécutives)
      std::vector<TK> order(keysZs.begin(), keysZs.end());
      if (horiz)
        std::sort(order.begin(), order.end(), [](const TK& a, const TK& b) {
          return a.second != b.second ? a.second < b.second : a.first < b.first;
        });
      std::deque<std::pair<TK, DepthTile>> filled;
      auto apply = [&](std::pair<TK, DepthTile>& kv) -> bool {
        rcache.erase(kv.first);
        if (inMemory) { mem[kv.first] = std::move(kv.second); return true; }
        return writeSrc(meta.id, zs, kv.first.first, kv.first.second, kv.second, err);
      };
      // plus lue par une tuile à venir : rangée (colonne) passée, ou deux tuiles derrière
      auto done = [&](const TK& a, const TK& cur) {
        const int la = horiz ? a.second : a.first, lc = horiz ? cur.second : cur.first;
        const int ia = horiz ? a.first : a.second, ic = horiz ? cur.first : cur.second;
        return la != lc || ia < ic - 1;
      };
      for (const TK& key : order) {
        while (!filled.empty() && done(filled.front().first, key)) {
          if (!apply(filled.front())) return false;
          filled.pop_front();
        }
        const DepthTile* tp = tileAt(key);
        if (!tp) continue;
        const DepthTile t = *tp;
        DepthTile out;
        if (FillGridPass(t, key, horiz, k, tileAt, out)) filled.emplace_back(key, std::move(out));
        if (progress && (++q % 32 == 0))
          progress(0.4f + 0.1f * q / (2 * keysZs.size()), pd::tr("Comblement des trous"));
      }
      for (auto& kv : filled)
        if (!apply(kv)) return false;
      rcache.clear();
    }
  }

  // 2 bis) nuage : surface interpolée dans les pixels vides, au niveau même des
  //    sondes (une seule surface, la même à toutes les échelles), sans franchir
  //    une arête de plus de D ni garder les sondes presque alignées. Calcul
  //    tuile par tuile avec une marge de D (sommets des tuiles voisines).
  long long nInterp = 0;
  auto interpolate = [&](int zl, std::set<TK>& keys, const std::function<const DepthTile*(const TK&)>& get,
                         const std::function<bool(const TK&, DepthTile&)>& put, float p0, float p1) -> bool {
    return interpolateTiles(meta, midLat, zl, keys, nullptr, get, put, p0, p1, progress, cancel, nInterp, err);
  };
  if (!gridded && meta.interpD > 0) {
    if (land_ && land_->isOpen()) {  // le trait de côte connaît-il ce plan d'eau ?
      if (progress) progress(0.4f, pd::tr("Trait de côte"));
      if (!landVote(zs, std::vector<TK>(keysZs.begin(), keysZs.end()), tileAt, err, cancel)) return false;
      if (landUnknown_ && !(customWater_ && land_->hasCustomPolygons()))
        meta.info += pd::tr(" ; plan d'eau absent du fond de carte : trait de côte OSM/GSHHG non appliqué");
    }
    if (!interpolate(
            zs, keysZs, tileAt,
            [&](const TK& T, DepthTile& out) {
              long long gone = 0;  // pas de surface interpolée sur la terre
              if (!maskLand(zs, T.first, T.second, out, gone, err)) return false;
              nInterp -= gone;
              if (inMemory) { mem[T] = std::move(out); return true; }
              rcache.erase(T);
              return writeSrc(meta.id, zs, T.first, T.second, out, err);
            },
            0.4f, 0.5f))
      return false;
  }

  // 3) statistiques, écriture et pyramide de la source (plus faible sonde de 2 × 2)
  long long count = 0;
  int32_t lo = INT32_MAX, hi = INT32_MIN;
  std::set<Key> touched;
  for (const TK& key : keysZs) {
    const DepthTile* t = tileAt(key);
    if (!t) continue;
    for (int q = 0; q < DepthTile::kN; ++q) {  // sondes mesurées seulement
      const int32_t v = t->v[q];
      if (v != DepthTile::kEmpty && !t->isInterp(q)) { ++count; lo = std::min(lo, v); hi = std::max(hi, v); }
    }
    if (inMemory && !writeSrc(meta.id, zs, key.first, key.second, *t, err)) return false;
    touched.insert(Key(zs, key.first, key.second));
  }
  if (!count) {
    err = noDatum ? pd::tr("Aucune sonde importée : levé hors de la couverture de la référence verticale")
                  : pd::tr("Aucune sonde importée");
    return false;
  }
  meta.count = count;
  meta.zmin = lo / 1000.f;
  meta.zmax = hi / 1000.f;
  std::map<TK, DepthTile> level;  // niveau courant (enfants) en mémoire si possible
  if (inMemory) level.swap(mem);
  if (!buildPyramid(meta.id, zs, keysZs, level, inMemory, touched, err,
                    [&](float f) { if (progress) progress(0.5f + 0.1f * f, pd::tr("Pyramide de la source")); },
                    cancel))
    return false;
  meta.interpCount = nInterp;
  if (meta.interpD > 0) {
    char b[200];
    std::snprintf(b, sizeof b, pd::tr(" ; %s, D utilisée %.0f m, %lld pixels interpolés"),
                  pd::tr(InterpMethodName((InterpMethod)meta.interpMethod)), meta.interpD, nInterp);
    meta.info += b;
  }

  // sondes rejetées (T20) : rangées à part, comptées dans l'analyse de la source
  if (!writeRejected(rej, err)) return false;
  std::vector<RejectedSounding>().swap(rej);
  if (anyFlags || hasEdits) {
    char b[320];
    std::snprintf(b, sizeof b,
                  pd::tr(" ; sondes rejetées : %lld (filtre : %lld le long des routes, %lld entre routes ; "
                         "éditions : %lld rejetées, %lld rétablies)"),
                  rejN[1] + rejN[2] + rejN[3], rejN[1], rejN[2], rejN[3], editRestored);
    meta.info += b;
  }
  if (noDatum) {  // jusqu'ici silencieux quand une partie seulement du levé était hors de la référence (T20, Q64 g)
    char b[200];
    std::snprintf(b, sizeof b, pd::tr(" ; %lld sondes écartées hors de la couverture de la référence verticale"),
                  (long long)noDatum);
    meta.info += b;
  }
  {  // valeurs techniques employées (DbSource::tech), pour recalculer une zone après une édition comme un réimport
    char b[200];
    std::snprintf(b, sizeof b, "pdInterpD=%.9g\npdInterpMethod=%d\npdMidLat=%.9g\npdGridded=%d\n", meta.interpD,
                  meta.interpMethod, midLat, gridded ? 1 : 0);
    meta.tech = b;
  }

  // 4) inscription de la source, puis fusion des tuiles concernées
  if (!upsertSource(meta, err)) return false;
  sources_.push_back(meta);
  affectedByBox(meta, touched);
  if (!remergeSet(touched, prio, err,
                  [&](float f, const std::string& m) { if (progress) progress(0.6f + 0.4f * f, m); },
                  cancel))
    return false;
  if (!commitAll(err)) return false;
  if (newId) *newId = meta.id;
  if (progress) progress(1.f, pd::tr("Import terminé"));
  return true;
}

// ------------------------------------------------------------- source « Direct » (T07a)
bool BathyDb::updateLiveSource(DbSource& meta, const std::vector<LivePixel>& px, DbPriority prio,
                               std::string& err, const std::atomic<bool>* cancel, long long* skipped) {
  // échec : rien de ce passage n'est gardé (la source reste celle du passage précédent)
  if (updateLiveImpl(meta, px, prio, err, cancel, skipped)) return true;
  rollbackAll();
  return false;
}

bool BathyDb::updateLiveImpl(DbSource& meta, const std::vector<LivePixel>& px, DbPriority prio,
                             std::string& err, const std::atomic<bool>* cancel, long long* skipped) {
  if (skipped) *skipped = 0;
  if (kind_ != DbKind::Depth) { err = "base d'imagerie"; return false; }
  if (needsMigration()) {
    err = pd::tr("Base d'une version antérieure : la migrer vers le niveau moyen avant d'importer "
                 "(Gestion des données)");
    return false;
  }
  if (px.empty()) return true;
  const DbSource* old = meta.id ? source(meta.id) : nullptr;
  if (old) {
    meta = *old;  // valeurs rangées dans la base (rang, visibilité, classe changés par l'utilisateur)
  } else {
    if (meta.level <= 0) { err = "niveau de la grille du direct"; return false; }
    std::mt19937_64 rng((uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count() ^
                        (uint64_t)std::random_device{}());
    meta.id = (int64_t)(rng() >> 2) + 1;
    int maxRank = -1;
    for (const auto& s : sources_) maxRank = std::max(maxRank, s.rank);
    meta.rank = maxRank + 1;
    if (meta.imported.empty()) meta.imported = Today();
    if (meta.date.empty()) meta.date = meta.imported;
    meta.count = 0;
    meta.lonMin = meta.latMin = 1e9;
    meta.lonMax = meta.latMax = -1e9;
  }
  const int zs = meta.level;
  // emprise des cases de ce passage (bords des pixels)
  double lo0 = 1e9, lo1 = -1e9, la0 = 1e9, la1 = -1e9;
  for (const LivePixel& p : px) {
    double w, n, e, s;
    PixelToLonLat(zs, (double)p.x, (double)p.y, w, n);
    PixelToLonLat(zs, (double)p.x + 1, (double)p.y + 1, e, s);
    lo0 = std::min(lo0, w); lo1 = std::max(lo1, e);
    la0 = std::min(la0, s); la1 = std::max(la1, n);
  }
  // valeur rangée : profondeur + S de la référence d'origine au centre de la case (comme un import)
  const bool convert = DatumHasSurface((Datum)meta.datum);
  if (convert && !ensureDatum((Datum)meta.datum, lo0 - 0.01, lo1 + 0.01, la0 - 0.01, la1 + 0.01, err, cancel))
    return false;
  DatumSampler vS(datum_, (Datum)meta.datum);
  using TK = std::pair<int, int>;
  std::map<TK, std::vector<size_t>> byTile;
  for (size_t k = 0; k < px.size(); ++k) byTile[TK((int)(px[k].x >> 8), (int)(px[k].y >> 8))].push_back(k);
  std::map<TK, DepthTile> level;
  std::set<TK> child;
  std::set<Key> touched;
  long long skip = 0;
  for (const auto& kv : byTile) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    DepthTile t;
    if (!old || !readSrc(meta.id, zs, kv.first.first, kv.first.second, t)) t.reset();
    bool any = false;
    for (size_t k : kv.second) {
      const LivePixel& p = px[k];
      double z = p.z;
      if (convert) {
        double lon, lat;
        PixelToLonLat(zs, (double)p.x + 0.5, (double)p.y + 0.5, lon, lat);
        const double S = vS.at(lon, lat);
        if (std::isnan(S)) { ++skip; continue; }
        z += S;
      }
      const double mm = std::round(z * 1000.0);
      if (!DepthTile::plausible(mm)) { ++skip; continue; }
      const int q = (int)((p.y & 255) * 256 + (p.x & 255));
      t.v[(size_t)q] = (int32_t)mm;
      t.setFlags(q, 0);  // case mesurée
      any = true;
    }
    if (!any) continue;
    if (!writeSrc(meta.id, zs, kv.first.first, kv.first.second, t, err)) return false;
    touched.insert(Key(zs, kv.first.first, kv.first.second));
    child.insert(kv.first);
    level.emplace(kv.first, std::move(t));
  }
  if (skipped) *skipped = skip;
  if (child.empty()) {
    if (!old) {  // rien de rangeable : la source n'est pas créée
      meta.id = 0;
      return true;
    }
    return commitAll(err);
  }
  // statistiques : toutes les tuiles natives de la source (une moyenne peut remonter le minimum)
  long long count = 0;
  int32_t lo = INT32_MAX, hi = INT32_MIN;
  std::set<TK> native;
  if (!flushWrites(err)) return false;  // tuiles en attente écrites : fichiers des nouvelles cellules créés
  for (DbCell* c : allCells(err)) {
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(c->db, "SELECT x,y FROM src_tiles WHERE src=? AND z=?", -1, &q, nullptr);
    sqlite3_bind_int64(q, 1, meta.id);
    sqlite3_bind_int(q, 2, zs);
    while (sqlite3_step(q) == SQLITE_ROW) native.insert(TK(sqlite3_column_int(q, 0), sqlite3_column_int(q, 1)));
    sqlite3_finalize(q);
  }
  for (const TK& key : native) {
    DepthTile tmp;
    const DepthTile* t = nullptr;
    auto it = level.find(key);
    if (it != level.end()) t = &it->second;
    else if (readSrc(meta.id, zs, key.first, key.second, tmp)) t = &tmp;
    if (!t) continue;
    for (int q = 0; q < DepthTile::kN; ++q) {
      const int32_t v = t->v[q];
      if (v != DepthTile::kEmpty && !t->isInterp(q)) { ++count; lo = std::min(lo, v); hi = std::max(hi, v); }
    }
  }
  meta.count = count;
  if (count) {
    meta.zmin = lo / 1000.f;
    meta.zmax = hi / 1000.f;
  }
  meta.lonMin = std::min(meta.lonMin, lo0); meta.lonMax = std::max(meta.lonMax, lo1);
  meta.latMin = std::min(meta.latMin, la0); meta.latMax = std::max(meta.latMax, la1);
  // enfants non touchés par ce passage relus dans la base (T14e : sinon le parent ne gardait que les cases de ce
  // passage)
  if (!buildPyramid(meta.id, zs, child, level, true, touched, err, nullptr, cancel, true)) return false;
  if (!upsertSource(meta, err)) return false;
  bool found = false;
  for (auto& s : sources_)
    if (s.id == meta.id) { s = meta; found = true; }
  if (!found) sources_.push_back(meta);
  // tuiles fusionnées plus fines que la source sur l'emprise de ce passage
  DbSource box = meta;
  box.lonMin = lo0; box.lonMax = lo1; box.latMin = la0; box.latMax = la1;
  affectedByBox(box, touched);
  if (!remergeSet(touched, prio, err, nullptr, cancel)) return false;
  return commitAll(err);
}

// ------------------------------------------------------------- imagerie reçue de HydroBridge (T14e)
bool BathyDb::nativeKeys(int64_t id, int zs, std::set<std::pair<int, int>>& keys, std::string& err) {
  keys.clear();
  if (!flushWrites(err)) return false;  // tuiles en attente écrites : fichiers des nouvelles cellules créés
  for (DbCell* c : allCells(err)) {
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(c->db, "SELECT x,y FROM src_tiles WHERE src=? AND z=?", -1, &q, nullptr);
    sqlite3_bind_int64(q, 1, id);
    sqlite3_bind_int(q, 2, zs);
    while (sqlite3_step(q) == SQLITE_ROW) keys.insert({sqlite3_column_int(q, 0), sqlite3_column_int(q, 1)});
    sqlite3_finalize(q);
  }
  return true;
}

bool BathyDb::sourceTiles(int64_t id, std::set<std::pair<int, int>>& keys, std::string& err) {
  const DbSource* s = source(id);
  if (!s) {
    keys.clear();
    err = pd::tr("Source absente de la base");
    return false;
  }
  return nativeKeys(id, s->level, keys, err);
}

bool BathyDb::readSourceTile(int64_t id, int x, int y, DepthTile& t) {
  const DbSource* s = source(id);
  return s && readSrc(id, s->level, x, y, t);
}

bool IsClassesSource(const DbSource& d) { return ("\n" + d.params + "\n").find("\nkind=classes\n") != std::string::npos; }

bool BathyDb::isClasses(int64_t id) const {
  if (id == classesId_ && id) return true;
  for (const DbSource& s : sources_)
    if (s.id == id) return IsClassesSource(s);
  return false;
}

bool BathyDb::updateLiveImagery(DbSource& meta, double midLat, const std::vector<ImageryTile>& tiles,
                                DbPriority prio, std::string& err, const std::atomic<bool>* cancel) {
  if (updateLiveImageryImpl(meta, midLat, tiles, prio, err, cancel)) return true;
  rollbackAll();
  return false;
}

bool BathyDb::updateLiveImageryImpl(DbSource& meta, double midLat, const std::vector<ImageryTile>& tiles,
                                    DbPriority prio, std::string& err, const std::atomic<bool>* cancel) {
  using TK = std::pair<int, int>;
  if (kind_ != DbKind::Imagery) { err = "base de bathymétrie"; return false; }
  // tuiles reçues → valeurs rangées comme à l'import (niveau × 1000), pixels mesurés
  std::map<TK, DepthTile> recv;
  for (const ImageryTile& it : tiles) {
    if (it.px.size() != (size_t)DepthTile::kN) { err = "tuile d'imagerie de taille invalide"; return false; }
    DepthTile t;
    t.reset();
    bool any = false;
    for (int q = 0; q < DepthTile::kN; ++q)
      if (it.px[(size_t)q]) {
        t.v[(size_t)q] = (int32_t)it.px[(size_t)q] * 1000;
        any = true;
      }
    if (any) recv[TK(it.x, it.y)] = std::move(t);  // reçue deux fois : la dernière
  }
  if (recv.empty()) return true;
  const DbSource* old = meta.id ? source(meta.id) : nullptr;
  const double bw = meta.lonMin, be = meta.lonMax, bs = meta.latMin, bn = meta.latMax;
  if (old) {
    const DbSource given = meta;
    meta = *old;  // valeurs rangées dans la base (rang, visibilité, classe changés par l'utilisateur)
    meta.vlo = given.vlo;
    meta.vhi = given.vhi;
  } else {
    if (meta.level <= 0) { err = "niveau de l'imagerie reçue"; return false; }
    std::mt19937_64 rng((uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count() ^
                        (uint64_t)std::random_device{}());
    meta.id = (int64_t)(rng() >> 2) + 1;
    // source en direct nouvelle : en tête (A-VALIDER Q57 e) ; les autres descendent d'un rang, dans chaque fichier
    // (une ligne de source est rangée dans chaque fichier qu'elle touche), dans la même transaction
    for (DbCell* c : allCells(err)) {
      if (!c->begin(err) || !c->exec("UPDATE sources SET rank=rank+1;", err)) return false;
    }
    for (auto& s : sources_) ++s.rank;
    meta.rank = 0;
    if (meta.imported.empty()) meta.imported = Today();
    if (meta.date.empty()) meta.date = meta.imported;
    meta.datum = (int)Datum::Free;  // imagerie : valeurs gardées telles quelles
  }
  const bool classes = IsClassesSource(meta);
  classesId_ = classes ? meta.id : 0;
  const int zs = meta.level;
  std::set<TK> native;
  if (old && !nativeKeys(meta.id, zs, native, err)) return false;
  // tuiles d'origine (sans les pixels comblés) : reçues, sinon relues
  std::map<TK, DepthTile> orig;
  auto origAt = [&](const TK& k) -> const DepthTile* {
    auto r = recv.find(k);
    if (r != recv.end()) return &r->second;
    if (!native.count(k)) return nullptr;
    auto it = orig.find(k);
    if (it == orig.end()) {
      DepthTile t;
      if (!readSrc(meta.id, zs, k.first, k.second, t)) return nullptr;
      for (int q = 0; q < DepthTile::kN; ++q)
        if (t.isFill(q)) {
          t.v[(size_t)q] = DepthTile::kEmpty;
          t.setFlags(q, 0);
        }
      it = orig.emplace(k, std::move(t)).first;
    }
    return &it->second;
  };
  for (const auto& kv : recv) native.insert(kv.first);
  // tuiles dont le comblement peut changer : reçues et leurs voisines (une maille fait au plus 16 pixels) ; passe
  // le long des lignes aussi sur leurs voisines du dessus et du dessous (lues par la passe des colonnes)
  std::set<TK> affected, hset;
  for (const auto& kv : recv)
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx) {
        const TK k(kv.first.first + dx, kv.first.second + dy);
        if (native.count(k)) affected.insert(k);
      }
  for (const TK& k : affected)
    for (int dy = -1; dy <= 1; ++dy) {
      const TK v(k.first, k.second + dy);
      if (native.count(v)) hset.insert(v);
    }
  const int kx = GridFillSpan(meta.gridStepX, midLat, zs), ky = GridFillSpan(meta.gridStepY, midLat, zs);
  std::map<TK, DepthTile> hmap;
  for (const TK& k : hset) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    const DepthTile* t = origAt(k);
    if (!t) continue;
    DepthTile out;
    FillGridPass(*t, k, true, kx, origAt, out, classes);
    hmap.emplace(k, std::move(out));
  }
  auto hAt = [&](const TK& k) -> const DepthTile* {
    auto it = hmap.find(k);
    return it == hmap.end() ? nullptr : &it->second;
  };
  std::map<TK, DepthTile> level;
  std::set<Key> touched;
  for (const TK& k : affected) {
    const DepthTile* t = hAt(k);
    if (!t) continue;
    DepthTile out;
    FillGridPass(*t, k, false, ky, hAt, out, classes);
    if (!writeSrc(meta.id, zs, k.first, k.second, out, err)) return false;
    touched.insert(Key(zs, k.first, k.second));
    level.emplace(k, std::move(out));
  }
  // statistiques : toutes les tuiles natives (comme l'import : pixels comblés compris)
  long long count = 0;
  int32_t lo = INT32_MAX, hi = INT32_MIN;
  for (const TK& key : native) {
    DepthTile tmp;
    const DepthTile* t = nullptr;
    auto it = level.find(key);
    if (it != level.end()) t = &it->second;
    else if (readSrc(meta.id, zs, key.first, key.second, tmp)) t = &tmp;
    if (!t) continue;
    for (int q = 0; q < DepthTile::kN; ++q) {
      const int32_t v = t->v[q];
      if (v != DepthTile::kEmpty && !t->isInterp(q)) { ++count; lo = std::min(lo, v); hi = std::max(hi, v); }
    }
  }
  meta.count = count;
  if (count) {
    meta.zmin = lo / 1000.f;
    meta.zmax = hi / 1000.f;
  }
  // emprise : celle des points de la mosaïque si elle est donnée, sinon celle des tuiles rangées ; fusion refaite
  // sur les tuiles écrites (comblement des voisines compris)
  double lo0 = 1e9, lo1 = -1e9, la0 = 1e9, la1 = -1e9;
  for (const auto& kv : level) {
    double w, n, e, s;
    PixelToLonLat(zs, kv.first.first * 256.0, kv.first.second * 256.0, w, n);
    PixelToLonLat(zs, kv.first.first * 256.0 + 256, kv.first.second * 256.0 + 256, e, s);
    lo0 = std::min(lo0, w); lo1 = std::max(lo1, e);
    la0 = std::min(la0, s); la1 = std::max(la1, n);
  }
  if (bw <= be && bs <= bn && (bw != 0 || be != 0)) {
    meta.lonMin = bw; meta.lonMax = be; meta.latMin = bs; meta.latMax = bn;
  } else if (!old) {
    meta.lonMin = lo0; meta.lonMax = lo1; meta.latMin = la0; meta.latMax = la1;
  } else {
    meta.lonMin = std::min(meta.lonMin, lo0); meta.lonMax = std::max(meta.lonMax, lo1);
    meta.latMin = std::min(meta.latMin, la0); meta.latMax = std::max(meta.latMax, la1);
  }
  std::set<TK> child;
  for (const auto& kv : level) child.insert(kv.first);
  if (!buildPyramid(meta.id, zs, child, level, true, touched, err, nullptr, cancel, true)) return false;
  if (!upsertSource(meta, err)) return false;
  bool found = false;
  for (auto& s : sources_)
    if (s.id == meta.id) { s = meta; found = true; }
  if (!found) sources_.insert(sources_.begin(), meta);  // rang 0 : en tête de la liste
  DbSource box = meta;
  box.lonMin = lo0; box.lonMax = lo1; box.latMin = la0; box.latMax = la1;
  affectedByBox(box, touched);
  if (!remergeSet(touched, prio, err, nullptr, cancel)) return false;
  return commitAll(err);
}

// ------------------------------------------------------------- découpage
bool BathyDb::resplit(double deg, std::string& err, const DbProgress& progress,
                      const std::atomic<bool>* cancel) {
  if (!(deg >= 0.05 && deg <= 1.0)) { err = pd::tr("Taille de cellule invalide"); return false; }
  if (!commitAll(err) || !syncCards(err)) return false;  // fiches connues des seuls .pdb : gardées dans leur fichier
  const fs::path dir = fs::u8path(folder_), tmp = dir / "_redecoupage";
  std::error_code ec;
  fs::remove_all(tmp, ec);
  fs::create_directories(tmp, ec);
  std::vector<DbCell*> cells = allCells(err);
  long long total = 0, done = 0;
  for (DbCell* c : cells) {
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(c->db, "SELECT (SELECT COUNT(*) FROM src_tiles) + (SELECT COUNT(*) FROM merged)",
                       -1, &q, nullptr);
    if (q && sqlite3_step(q) == SQLITE_ROW) total += sqlite3_column_int64(q, 0);
    sqlite3_finalize(q);
  }
  bool ok = true;
  {
    BathyDb out;
    out.folder_ = tmp.u8string();
    out.cellDeg_ = deg;
    // copie brute des tuiles (sans décodage) vers le fichier de leur centre
    auto copy = [&](DbCell* c, const char* sel, bool merged) -> bool {
      sqlite3_stmt* q = nullptr;
      if (sqlite3_prepare_v2(c->db, sel, -1, &q, nullptr) != SQLITE_OK) {
        err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(c->db);
        return false;
      }
      const int zc = merged ? 0 : 1;  // colonne de z
      while (sqlite3_step(q) == SQLITE_ROW) {
        const int z = sqlite3_column_int(q, zc), x = sqlite3_column_int(q, zc + 1),
                  y = sqlite3_column_int(q, zc + 2);
        DbCell* o = out.cellFor(z, x, y, true, err);
        if (!o || !o->begin(err)) { sqlite3_finalize(q); return false; }
        sqlite3_stmt* w = merged
            ? o->prep(o->putMerged, "INSERT OR REPLACE INTO merged VALUES(?,?,?,?,?,?)")
            : o->prep(o->putSrc, "INSERT OR REPLACE INTO src_tiles VALUES(?,?,?,?,?)");
        const int n = sqlite3_column_count(q);
        for (int k = 0; k < n; ++k) sqlite3_bind_value(w, k + 1, sqlite3_column_value(q, k));
        const int rc = sqlite3_step(w);
        sqlite3_reset(w);
        if (rc != SQLITE_DONE) {
          err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(o->db);
          sqlite3_finalize(q);
          return false;
        }
        if ((++done & 1023) == 0) {
          if (cancel && *cancel) { err = "Annulé"; sqlite3_finalize(q); return false; }
          if (progress) progress(0.95f * done / std::max(1LL, total), pd::tr("Copie des tuiles"));
        }
      }
      sqlite3_finalize(q);
      return true;
    };
    for (DbCell* c : cells) {
      ok = copy(c, "SELECT src,z,x,y,data FROM src_tiles", false) &&
           copy(c, "SELECT z,x,y,zmin,zmax,data FROM merged", true) && out.commitAll(err);
      if (!ok) break;
      // sondes rejetées (T20) : vers le fichier de la cellule de chaque point
      std::vector<RejectedSounding> rv;
      sqlite3_stmt* q = nullptr;
      sqlite3_prepare_v2(c->db, "SELECT src,qlon,qlat,z,why FROM rejected", -1, &q, nullptr);
      while (q && sqlite3_step(q) == SQLITE_ROW) {
        rv.push_back({sqlite3_column_int64(q, 0), sqlite3_column_int(q, 1) * PointCloud::kQ,
                      sqlite3_column_int(q, 2) * PointCloud::kQ, (float)(sqlite3_column_int(q, 3) / 1000.0),
                      (uint8_t)sqlite3_column_int(q, 4)});
        if (rv.size() >= ((size_t)1 << 20)) {
          ok = out.writeRejected(rv, err);
          rv.clear();
          if (!ok) break;
        }
      }
      sqlite3_finalize(q);
      ok = ok && out.writeRejected(rv, err) && out.commitAll(err);
      if (!ok) break;
    }
    if (ok) {  // sources inscrites dans chaque fichier où elles ont des tuiles
      out.sources_ = sources_;
      for (const DbSource& d : sources_)
        if (!(ok = out.upsertSource(d, err))) break;
      ok = ok && out.commitAll(err);
    }
    if (!ok) out.rollbackAll();
  }  // fichiers de la nouvelle base fermés
  if (!ok) {
    fs::remove_all(tmp, ec);
    return false;
  }
  if (progress) progress(0.97f, pd::tr("Remplacement des fichiers"));
  cells_.clear();  // anciens fichiers fermés
  std::vector<fs::path> olds, news;
  for (auto& e : fs::directory_iterator(dir, ec)) olds.push_back(e.path());
  for (auto& e : fs::directory_iterator(tmp, ec)) news.push_back(e.path());
  for (const fs::path& ep : olds) {
    const std::string n = ep.filename().u8string();
    double lw, ls;
    bool lg;
    if (!ParseCellFileName(n, lw, ls, lg, ext())) continue;
    // un fichier encore ouvert ailleurs (lecture de la vue) : quelques essais
    bool gone = false;
    for (int k = 0; k < 50 && !gone; ++k) {
      fs::remove(ep, ec);
      gone = !fs::exists(ep, ec);
      if (!gone) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    if (!gone) {
      err = pd::tr("Impossible de supprimer ") + n + pd::tr(" (fichier ouvert ?) ; la nouvelle base est dans ") +
            tmp.u8string();
      return false;
    }
    fs::remove(fs::u8path(ep.u8string() + "-wal"), ec);
    fs::remove(fs::u8path(ep.u8string() + "-shm"), ec);
  }
  for (const fs::path& ep : news) {
    const std::string n = ep.filename().u8string();
    double lw, ls;
    bool lg;
    if (!ParseCellFileName(n, lw, ls, lg, ext())) continue;
    fs::rename(ep, dir / ep.filename(), ec);
    if (ec) { err = pd::tr("Déplacement impossible : ") + n + " (" + ec.message() + ")"; return false; }
  }
  fs::remove_all(tmp, ec);
  return open(folder_, err) && syncCards(err);
}

// ------------------------------------------------------------- sondes rejetées et éditions (T20)
namespace {
// Valeur numérique d'une clé « k=v » des réglages d'une source, `def` si absente
double ParamNum(const std::string& params, const char* key, double def, bool* found = nullptr) {
  const std::string k = std::string(key) + "=";
  size_t p = 0;
  if (found) *found = false;
  while (p < params.size()) {
    size_t e = params.find('\n', p);
    if (e == std::string::npos) e = params.size();
    if (params.compare(p, k.size(), k) == 0) {
      if (found) *found = true;
      return std::atof(params.substr(p + k.size(), e - p - k.size()).c_str());
    }
    p = e + 1;
  }
  return def;
}
}  // namespace

bool BathyDb::writeRejected(const std::vector<RejectedSounding>& r, std::string& err) {
  for (const RejectedSounding& x : r) {
    DbCell* c = cellByName(CellFileName(x.lon, x.lat, cellDeg_, ext()), true, err);
    if (!c || !c->begin(err)) return false;
    sqlite3_stmt* s = c->prep(c->putRej, "INSERT INTO rejected(src,qlon,qlat,z,why) VALUES(?,?,?,?,?)");
    sqlite3_bind_int64(s, 1, x.src);
    sqlite3_bind_int(s, 2, (int)std::llround(x.lon / PointCloud::kQ));
    sqlite3_bind_int(s, 3, (int)std::llround(x.lat / PointCloud::kQ));
    sqlite3_bind_int(s, 4, (int)std::llround((double)x.z * 1000.0));
    sqlite3_bind_int(s, 5, x.why);
    const int rc = sqlite3_step(s);
    sqlite3_reset(s);
    if (rc != SQLITE_DONE) { err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(c->db); return false; }
  }
  return true;
}

bool BathyDb::deleteSrc(int64_t id, int z, int x, int y, std::string& err) {
  if (!flushWrites(err)) return false;  // une écriture en attente de cette tuile la referait
  DbCell* c = cellFor(z, x, y, false, err);
  if (!c) return true;
  if (!c->begin(err)) return false;
  sqlite3_stmt* q = nullptr;
  sqlite3_prepare_v2(c->db, "DELETE FROM src_tiles WHERE src=? AND z=? AND x=? AND y=?", -1, &q, nullptr);
  sqlite3_bind_int64(q, 1, id);
  sqlite3_bind_int(q, 2, z);
  sqlite3_bind_int(q, 3, x);
  sqlite3_bind_int(q, 4, y);
  const int rc = sqlite3_step(q);
  sqlite3_finalize(q);
  if (rc != SQLITE_DONE) { err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(c->db); return false; }
  return true;
}

bool BathyDb::rejectedIn(double lonMin, double lonMax, double latMin, double latMax,
                         std::vector<RejectedSounding>& out, std::string& err, int64_t src, size_t maxN) {
  out.clear();
  if (!flushWrites(err)) return false;
  const long long a = (long long)std::floor(lonMin / PointCloud::kQ), b = (long long)std::ceil(lonMax / PointCloud::kQ);
  const long long c0 = (long long)std::floor(latMin / PointCloud::kQ), d = (long long)std::ceil(latMax / PointCloud::kQ);
  for (DbCell* c : allCells(err)) {
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(c->db,
                       src ? "SELECT src,qlon,qlat,z,why FROM rejected WHERE qlon BETWEEN ? AND ? AND qlat BETWEEN ? "
                             "AND ? AND src=? LIMIT ?"
                           : "SELECT src,qlon,qlat,z,why FROM rejected WHERE qlon BETWEEN ? AND ? AND qlat BETWEEN ? "
                             "AND ? LIMIT ?",
                       -1, &q, nullptr);
    if (!q) continue;
    int k = 1;
    sqlite3_bind_int64(q, k++, a);
    sqlite3_bind_int64(q, k++, b);
    sqlite3_bind_int64(q, k++, c0);
    sqlite3_bind_int64(q, k++, d);
    if (src) sqlite3_bind_int64(q, k++, src);
    sqlite3_bind_int64(q, k++, (long long)(maxN - out.size()));
    while (sqlite3_step(q) == SQLITE_ROW)
      out.push_back({sqlite3_column_int64(q, 0), sqlite3_column_int(q, 1) * PointCloud::kQ,
                     sqlite3_column_int(q, 2) * PointCloud::kQ, (float)(sqlite3_column_int(q, 3) / 1000.0),
                     (uint8_t)sqlite3_column_int(q, 4)});
    sqlite3_finalize(q);
    if (out.size() >= maxN) break;
  }
  return true;
}

long long BathyDb::rejectedCount(int64_t src) {
  std::string err;
  if (!flushWrites(err)) return -1;
  long long n = 0;
  for (DbCell* c : allCells(err)) {
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(c->db, "SELECT COUNT(*) FROM rejected WHERE src=?", -1, &q, nullptr);
    sqlite3_bind_int64(q, 1, src);
    if (q && sqlite3_step(q) == SQLITE_ROW) n += sqlite3_column_int64(q, 0);
    sqlite3_finalize(q);
  }
  return n;
}

bool BathyDb::applyEdit(const SoundingEdit& e, DbPriority prio, std::string& err, const DbProgress& progress,
                        const std::atomic<bool>* cancel, EditResult* res) {
  EditResult r;
  try {
    if (applyEditImpl(e, prio, err, progress, cancel, r)) {
      if (res) *res = r;
      return true;
    }
  } catch (const std::bad_alloc&) {
    err = MemImportMessage();
  }
  rollbackAll();
  return false;
}

bool BathyDb::applyEditImpl(const SoundingEdit& e, DbPriority prio, std::string& err, const DbProgress& progress,
                            const std::atomic<bool>* cancel, EditResult& res) {
  using TK = std::pair<int, int>;
  if (!e.valid()) { err = pd::tr("Édition des sondes : polygone invalide"); return false; }
  if (kind_ != DbKind::Depth) { err = pd::tr("Édition des sondes : base de profondeurs seulement"); return false; }
  if (!flushWrites(err)) return false;
  double eLon0, eLon1, eLat0, eLat1;
  e.bounds(eLon0, eLon1, eLat0, eLat1);
  std::vector<int64_t> ids;
  for (const DbSource& s : sources_)
    if (e.appliesTo(s.name) && s.lonMax >= eLon0 && s.lonMin <= eLon1 && s.latMax >= eLat0 && s.latMin <= eLat1)
      ids.push_back(s.id);
  std::set<Key> allTouched;
  for (size_t n = 0; n < ids.size(); ++n) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    auto sit = std::find_if(sources_.begin(), sources_.end(), [&](const DbSource& d) { return d.id == ids[n]; });
    if (sit == sources_.end()) continue;
    DbSource& d = *sit;
    const std::string label = pd::tr("Édition des sondes ") + std::to_string(n + 1) + "/" + std::to_string(ids.size());
    auto prog = [&](float f, const char* what) {
      if (progress) progress(0.8f * (n + f) / ids.size(), label + " : " + what);
    };
    bool gk = false;
    const bool gridded = ParamNum(d.tech, "pdGridded", 0, &gk) != 0;
    if (gridded) { ++res.gridded; continue; }  // levé maillé : édition des nuages seulement
    const int zs = d.level;
    // référence d'origine : valeur rangée = profondeur d'origine + S au point
    const bool convert = DatumHasSurface((Datum)d.datum);
    if (convert && !ensureDatum((Datum)d.datum, eLon0 - 0.01, eLon1 + 0.01, eLat0 - 0.01, eLat1 + 0.01, err, cancel))
      return false;
    DatumSampler vS(datum_, (Datum)d.datum);
    // distance d'interpolation et méthode de l'import (réglages enregistrés depuis T20 ; avant : pas de surface
    // recalculée, les pixels interpolés de la zone sont seulement retirés)
    DbSource m = d;
    m.interpD = ParamNum(d.tech, "pdInterpD", 0);
    m.interpMethod = (int)ParamNum(d.tech, "pdInterpMethod", 0);
    const double midLat = ParamNum(d.tech, "pdMidLat", 0.5 * (d.latMin + d.latMax));
    const double pxM = 156543.03392804097 * std::cos(midLat * M_PI / 180.0) / std::ldexp(1.0, zs);
    const double Dpx = m.interpD / std::max(1e-6, pxM);
    const bool reinterp = Dpx >= 1.5;
    const double Mpx = reinterp ? ((InterpMethod)m.interpMethod == InterpMethod::NaturalNeighbour ? 2.0 : 1.0) * Dpx + 2
                                : 0.0;
    double gx0, gy0, gx1, gy1;
    LonLatToPixel(zs, eLon0, eLat1, gx0, gy0);
    LonLatToPixel(zs, eLon1, eLat0, gx1, gy1);
    std::set<TK> keys;
    if (!nativeKeys(d.id, zs, keys, err)) return false;
    // tuiles natives touchées, gardées en mémoire le temps de l'édition
    std::map<TK, DepthTile> tiles;
    if (!gk) {  // source importée avant T20 : maillée si ses tuiles de la zone ont des pixels comblés
      bool fill = false;
      for (int ty = (int)std::floor(gy0 / 256); ty <= (int)std::floor(gy1 / 256) && !fill; ++ty)
        for (int tx = (int)std::floor(gx0 / 256); tx <= (int)std::floor(gx1 / 256) && !fill; ++tx) {
          DepthTile t;
          if (!keys.count(TK(tx, ty)) || !readSrc(d.id, zs, tx, ty, t)) continue;
          for (int k = 0; k < DepthTile::kN && !fill; ++k) fill = t.isFill(k);
        }
      if (fill) { ++res.gridded; continue; }
    }
    std::set<TK> changed;
    auto tileAt = [&](const TK& k) -> const DepthTile* {
      auto it = tiles.find(k);
      if (it != tiles.end()) return &it->second;
      if (!keys.count(k)) return nullptr;
      DepthTile t;
      if (!readSrc(d.id, zs, k.first, k.second, t)) return nullptr;
      return &tiles.emplace(k, std::move(t)).first->second;
    };
    auto tileRW = [&](const TK& k) -> DepthTile& {
      if (const DepthTile* t = tileAt(k)) return const_cast<DepthTile&>(*t);
      DepthTile& t = tiles[k];
      t.reset();
      return t;
    };
    const int32_t zminMm = (int32_t)std::lround(d.zmin * 1000.0), zmaxMm = (int32_t)std::lround(d.zmax * 1000.0);
    bool rescan = false;
    long long count = d.count, rejHere = 0, restHere = 0;
    int32_t lo = zminMm, hi = zmaxMm;
    std::vector<RejectedSounding> newRej;
    prog(0.f, pd::tr("tuiles natives"));
    if (!e.restore) {
      // rejet : pixels dont le centre est dans le polygone ; mesurés rangés comme sondes rejetées
      for (int ty = (int)std::floor(gy0 / 256); ty <= (int)std::floor(gy1 / 256); ++ty)
        for (int tx = (int)std::floor(gx0 / 256); tx <= (int)std::floor(gx1 / 256); ++tx) {
          const TK key(tx, ty);
          if (!keys.count(key)) continue;
          const DepthTile* tp = tileAt(key);
          if (!tp) continue;
          DepthTile& t = const_cast<DepthTile&>(*tp);
          double lonW, lonE, latS, latN;
          TileBounds(zs, tx, ty, lonW, lonE, latS, latN);
          bool ch = false;
          for (int j = 0; j < 256; ++j) {
            const double py = ty * 256.0 + j + 0.5;
            if (py < gy0 - 1 || py > gy1 + 1) continue;
            double lo0, la;
            PixelToLonLat(zs, tx * 256.0 + 0.5, py, lo0, la);
            for (int i = 0; i < 256; ++i) {
              const int k = j * 256 + i;
              if (t.v[k] == DepthTile::kEmpty) continue;
              const double lon = lonW + (i + 0.5) * (lonE - lonW) / 256.0;
              if (!e.contains(lon, la)) continue;
              if (!t.isInterp(k)) {
                const int32_t v = t.v[k];
                double S = convert ? vS.at(lon, la) : 0.0;
                if (std::isnan(S)) S = 0.0;
                newRej.push_back({d.id, lon, la, (float)(v / 1000.0 - S), (uint8_t)kSoundManual});
                if (v <= zminMm || v >= zmaxMm) rescan = true;
                --count;
                ++rejHere;
              }
              t.v[k] = DepthTile::kEmpty;
              t.setFlags(k, 0);
              ch = true;
            }
          }
          if (ch) changed.insert(key);
        }
    } else {
      // rétablissement : sondes rejetées de la source dont le centre du pixel est dans le polygone
      const double mdeg = 2 * 360.0 / std::ldexp(256.0, zs);
      const long long a = (long long)std::floor((eLon0 - mdeg) / PointCloud::kQ),
                      b = (long long)std::ceil((eLon1 + mdeg) / PointCloud::kQ);
      const long long c0 = (long long)std::floor((eLat0 - mdeg) / PointCloud::kQ),
                      c1 = (long long)std::ceil((eLat1 + mdeg) / PointCloud::kQ);
      for (DbCell* c : allCells(err)) {
        std::vector<long long> gone;
        sqlite3_stmt* q = nullptr;
        sqlite3_prepare_v2(c->db,
                           "SELECT rowid,qlon,qlat,z FROM rejected WHERE qlon BETWEEN ? AND ? AND qlat BETWEEN ? AND ? "
                           "AND src=?",
                           -1, &q, nullptr);
        if (!q) continue;
        sqlite3_bind_int64(q, 1, a);
        sqlite3_bind_int64(q, 2, b);
        sqlite3_bind_int64(q, 3, c0);
        sqlite3_bind_int64(q, 4, c1);
        sqlite3_bind_int64(q, 5, d.id);
        struct Row { long long id; double lon, lat, z; };
        std::vector<Row> rows;
        while (sqlite3_step(q) == SQLITE_ROW)
          rows.push_back({sqlite3_column_int64(q, 0), sqlite3_column_int(q, 1) * PointCloud::kQ,
                          sqlite3_column_int(q, 2) * PointCloud::kQ, sqlite3_column_int(q, 3) / 1000.0});
        sqlite3_finalize(q);
        for (const Row& r : rows) {
          double gx, gy;
          LonLatToPixel(zs, r.lon, r.lat, gx, gy);
          const long long px = (long long)std::floor(gx), py = (long long)std::floor(gy);
          double cl, ca;
          PixelToLonLat(zs, px + 0.5, py + 0.5, cl, ca);
          if (!e.contains(cl, ca)) continue;
          double z = r.z;
          if (convert) {
            const double S = vS.at(r.lon, r.lat);
            if (std::isnan(S)) continue;  // hors de la référence : laissée rejetée
            z += S;
          }
          const double mm = std::round(z * 1000.0);
          if (!DepthTile::plausible(mm)) continue;
          const int32_t v = (int32_t)mm;
          const TK key((int)(px >> 8), (int)(py >> 8));
          DepthTile& t = tileRW(key);
          const int k = (int)((py & 255) * 256 + (px & 255));
          int32_t& cv = t.v[k];
          if (cv == DepthTile::kEmpty || t.isInterp(k)) {
            cv = v;
            t.setFlags(k, 0);
            ++count;
          } else if (v < cv) {
            cv = v;
          }
          lo = std::min(lo, v);
          hi = std::max(hi, v);
          changed.insert(key);
          keys.insert(key);
          gone.push_back(r.id);
          ++restHere;
        }
        if (gone.empty()) continue;
        if (!c->begin(err)) return false;
        sqlite3_stmt* del = nullptr;
        sqlite3_prepare_v2(c->db, "DELETE FROM rejected WHERE rowid=?", -1, &del, nullptr);
        for (long long id : gone) {
          sqlite3_bind_int64(del, 1, id);
          sqlite3_step(del);
          sqlite3_reset(del);
        }
        sqlite3_finalize(del);
      }
    }
    if (changed.empty() && newRej.empty()) continue;
    ++res.sources;
    res.rejected += rejHere;
    res.restored += restHere;
    // surface interpolée de la zone : pixels interpolés des tuiles à moins de D du polygone recalculés depuis les
    // sondes mesurées (celles des tuiles voisines comprises), comme à l'import
    if (reinterp) {
      prog(0.3f, pd::tr("interpolation"));
      std::vector<TK> targets;
      for (int ty = (int)std::floor((gy0 - Mpx) / 256); ty <= (int)std::floor((gy1 + Mpx) / 256); ++ty)
        for (int tx = (int)std::floor((gx0 - Mpx) / 256); tx <= (int)std::floor((gx1 + Mpx) / 256); ++tx) {
          const TK key(tx, ty);
          targets.push_back(key);
          if (!keys.count(key)) continue;
          const DepthTile* tp = tileAt(key);
          if (!tp || tp->interp.empty()) continue;
          DepthTile& t = const_cast<DepthTile&>(*tp);
          bool ch = false;
          for (int k = 0; k < DepthTile::kN; ++k)
            if (t.isInterp(k)) { t.v[k] = DepthTile::kEmpty; t.setFlags(k, 0); ch = true; }
          if (ch) changed.insert(key);
        }
      if (land_ && land_->isOpen()) {  // le trait de côte connaît-il ce plan d'eau ? (vote sur toute la source)
        DepthTile tmp;
        std::vector<TK> all(keys.begin(), keys.end());
        if (!landVote(zs, all,
                      [&](const TK& k) -> const DepthTile* {
                        auto it = tiles.find(k);
                        if (it != tiles.end()) return &it->second;
                        return readSrc(d.id, zs, k.first, k.second, tmp) ? &tmp : nullptr;
                      },
                      err, cancel))
          return false;
      }
      long long nInterp = 0;
      if (!interpolateTiles(m, midLat, zs, keys, &targets, tileAt,
                            [&](const TK& T, DepthTile& out) {
                              long long gone = 0;
                              if (!maskLand(zs, T.first, T.second, out, gone, err)) return false;
                              tiles[T] = std::move(out);
                              changed.insert(T);
                              return true;
                            },
                            0.f, 0.f, nullptr, cancel, nInterp, err))
        return false;
    }
    // tuiles natives : réécrites, ou effacées si vides
    prog(0.6f, pd::tr("pyramide"));
    std::set<Key> touched;
    for (const TK& key : changed) {
      const DepthTile& t = tiles[key];
      if (!t.allocated() || t.count() == 0) {
        if (!deleteSrc(d.id, zs, key.first, key.second, err)) return false;
      } else if (!writeSrc(d.id, zs, key.first, key.second, t, err)) {
        return false;
      }
      touched.insert(Key(zs, key.first, key.second));
    }
    tiles.clear();
    std::map<TK, DepthTile> none;
    if (!buildPyramid(d.id, zs, changed, none, false, touched, err, nullptr, cancel, true)) return false;
    // statistiques de la source
    if (rescan) {  // une sonde extrême retirée : relue sur les tuiles natives
      std::set<TK> now;
      if (!nativeKeys(d.id, zs, now, err)) return false;
      count = 0;
      lo = INT32_MAX;
      hi = INT32_MIN;
      for (const TK& k : now) {
        DepthTile t;
        if (!readSrc(d.id, zs, k.first, k.second, t)) continue;
        for (int q = 0; q < DepthTile::kN; ++q)
          if (t.v[q] != DepthTile::kEmpty && !t.isInterp(q)) {
            ++count;
            lo = std::min(lo, t.v[q]);
            hi = std::max(hi, t.v[q]);
          }
      }
    }
    d.count = std::max(0LL, count);
    if (d.count) { d.zmin = lo / 1000.f; d.zmax = hi / 1000.f; }
    if (!writeRejected(newRej, err)) return false;
    if (!upsertSource(d, err)) return false;
    allTouched.insert(touched.begin(), touched.end());
    // tuiles fusionnées plus fines que la source dans la zone
    DbSource box = d;
    const double mdeg = (Mpx + 2) * 360.0 / std::ldexp(256.0, zs);
    box.lonMin = eLon0 - mdeg; box.lonMax = eLon1 + mdeg; box.latMin = eLat0 - mdeg; box.latMax = eLat1 + mdeg;
    affectedByBox(box, allTouched);
  }
  if (!remergeSet(allTouched, prio, err,
                  [&](float f, const std::string& msg) { if (progress) progress(0.8f + 0.2f * f, msg); }, cancel))
    return false;
  return commitAll(err);
}

// ------------------------------------------------------------- gestion
static void SourceKeys(std::vector<DbCell*> cells, int64_t id, std::set<Key>& keys) {
  for (DbCell* c : cells) {
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(c->db, "SELECT z,x,y FROM src_tiles WHERE src=?", -1, &q, nullptr);
    sqlite3_bind_int64(q, 1, id);
    while (sqlite3_step(q) == SQLITE_ROW)
      keys.insert(Key(sqlite3_column_int(q, 0), sqlite3_column_int(q, 1), sqlite3_column_int(q, 2)));
    sqlite3_finalize(q);
  }
}

// Pyramide d'une source (plus faible sonde de 2 × 2) depuis le niveau `zs`,
// tuiles `child` ; `level` : tuiles du niveau zs déjà en mémoire (facultatif)
bool BathyDb::buildPyramid(int64_t id, int zs, std::set<std::pair<int, int>> child,
                           std::map<std::pair<int, int>, DepthTile>& level, bool keepAll,
                           std::set<Key>& touched, std::string& err,
                           const std::function<void(float)>& progress,
                           const std::atomic<bool>* cancel, bool siblings) {
  // `siblings` : mise à jour partielle d'une source déjà rangée ; les enfants absents de `child` sont relus dans la
  // base (sinon le parent ne serait fait que des enfants changés)
  using TK = std::pair<int, int>;
  const bool classes = kind_ == DbKind::Imagery && isClasses(id);
  for (int z = zs - 1; z >= kDbMinLevel; --z) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    std::set<TK> parent;
    for (const auto& c : child) parent.insert({c.first >> 1, c.second >> 1});
    std::map<TK, DepthTile> next;
    for (const auto& p : parent) {
      DepthTile out;
      out.reset();
      bool any = false;
      // imagerie : moyenne des 2 × 2 pixels (une image se réduit en moyenne,
      // la plus faible sonde n'y a pas de sens)
      const bool mean = kind_ == DbKind::Imagery;
      // classes de fond : la plus fréquente des 2 × 2 (à égalité, la plus petite : jamais une classe absente)
      std::vector<std::array<int32_t, 4>> votes;
      if (classes) votes.resize(DepthTile::kN);
      std::vector<int64_t> sum;
      std::vector<uint8_t> cnt;
      if (mean) { sum.assign(DepthTile::kN, 0); cnt.assign(DepthTile::kN, 0); }
      for (int dy = 0; dy < 2; ++dy)
        for (int dx = 0; dx < 2; ++dx) {
          const TK ck(2 * p.first + dx, 2 * p.second + dy);
          if (!siblings && !child.count(ck)) continue;
          DepthTile tmp;
          const DepthTile* c = nullptr;
          auto it = level.find(ck);
          if (it != level.end()) c = &it->second;
          else if (readSrc(id, z + 1, ck.first, ck.second, tmp)) c = &tmp;
          if (!c) continue;
          for (int j = 0; j < 256; ++j)
            for (int i = 0; i < 256; ++i) {
              const int32_t v = c->v[j * 256 + i];
              if (v == DepthTile::kEmpty) continue;
              const int ko = (dy * 128 + j / 2) * 256 + dx * 128 + i / 2;
              if (mean) {
                if (classes) votes[ko][cnt[ko] & 3] = v;
                sum[ko] += v;
                ++cnt[ko];
                any = true;
                continue;
              }
              int32_t& o = out.v[ko];
              // une sonde mesurée l'emporte sur une valeur interpolée, puis la plus faible
              const bool vi = c->isInterp(j * 256 + i), oi = out.isInterp(ko);
              if (o == DepthTile::kEmpty || (oi && !vi) || (oi == vi && v < o)) {
                o = v;
                out.setFlags(ko, c->flags(j * 256 + i));
              }
              any = true;
            }
        }
      if (!any) {  // mise à jour partielle (édition) : parent devenu vide effacé
        if (siblings) {
          if (!deleteSrc(id, z, p.first, p.second, err)) return false;
          touched.insert(Key(z, p.first, p.second));
        }
        continue;
      }
      if (mean)
        for (int k = 0; k < DepthTile::kN; ++k) {
          if (!cnt[k]) continue;
          if (!classes) {
            out.v[k] = (int32_t)((sum[k] + (sum[k] >= 0 ? cnt[k] / 2 : -cnt[k] / 2)) / cnt[k]);
            continue;
          }
          const auto b = votes[k].begin(), e = b + std::min<int>(cnt[k], 4);  // classe la plus fréquente
          std::sort(b, e);
          int best = 0;
          for (auto i = b; i != e; ++i) {
            const int c = (int)std::count(b, e, *i);
            if (c > best) {
              best = c;
              out.v[k] = *i;
            }
          }
        }
      if (!writeSrc(id, z, p.first, p.second, out, err)) return false;
      touched.insert(Key(z, p.first, p.second));
      if (keepAll || parent.size() <= 700) next.emplace(p, std::move(out));
    }
    // seuls les parents écrits servent d'enfants au niveau suivant
    std::set<TK> written;
    for (const auto& p : parent)
      if (touched.count(Key(z, p.first, p.second))) written.insert(p);
    level.swap(next);
    child.swap(written);
    if (progress) progress((float)(zs - z) / std::max(1, zs - kDbMinLevel));
  }
  level.clear();
  return true;
}

// Retire des sources les sondes hors de [zMin, zMax] (m, zéro des cartes local, positif vers le
// bas) et les valeurs de remplissage, puis reconstruit pyramides et fusion
bool BathyDb::cleanSources(const std::vector<int64_t>& ids, float zMin, float zMax, DbPriority prio,
                           std::string& err, const DbProgress& progress,
                           const std::atomic<bool>* cancel, long long* removed) {
  if (cleanSourcesImpl(ids, zMin, zMax, prio, err, progress, cancel, removed)) return true;
  rollbackAll();
  return false;
}

bool BathyDb::cleanSourcesImpl(const std::vector<int64_t>& ids, float zMin, float zMax,
                               DbPriority prio, std::string& err, const DbProgress& progress,
                               const std::atomic<bool>* cancel, long long* removed) {
  using TK = std::pair<int, int>;
  const int64_t lo = (int64_t)std::llround((double)zMin * 1000.0),
                hi = (int64_t)std::llround((double)zMax * 1000.0);
  long long gone = 0;
  std::set<Key> keys;
  std::vector<DbCell*> cells = allCells(err);
  DatumSampler cdS(datum_, Datum::Cd);
  for (size_t n = 0; n < ids.size(); ++n) {
    auto sit = std::find_if(sources_.begin(), sources_.end(),
                            [&](const DbSource& d) { return d.id == ids[n]; });
    if (sit == sources_.end()) continue;
    DbSource& d = *sit;
    const std::string label = pd::tr("Nettoyage ") + std::to_string(n + 1) + "/" + std::to_string(ids.size());
    auto prog = [&](float f, const char* what) {
      if (progress) progress(0.8f * (n + f) / ids.size(), label + " : " + what);
    };
    if (!flushWrites(err)) return false;
    // anciennes tuiles (toutes refusionnées ensuite) et tuiles natives
    std::set<Key> old;
    SourceKeys(cells, d.id, old);
    keys.insert(old.begin(), old.end());
    std::vector<TK> native;
    for (const Key& k : old)
      if (std::get<0>(k) == d.level) native.push_back({std::get<1>(k), std::get<2>(k)});
    // niveaux inférieurs effacés : reconstruits depuis le niveau natif
    for (DbCell* c : cells) {
      sqlite3_stmt* q = nullptr;
      sqlite3_prepare_v2(c->db, "DELETE FROM src_tiles WHERE src=? AND z<?", -1, &q, nullptr);
      sqlite3_bind_int64(q, 1, d.id);
      sqlite3_bind_int(q, 2, d.level);
      sqlite3_step(q);
      sqlite3_finalize(q);
    }
    std::set<TK> kept;
    long long count = 0;
    int32_t zlo = INT32_MAX, zhi = INT32_MIN;
    for (size_t k = 0; k < native.size(); ++k) {
      if (cancel && *cancel) { err = "Annulé"; return false; }
      const TK& t = native[k];
      DepthTile tile;
      if (!readSrc(d.id, d.level, t.first, t.second, tile)) continue;  // lecture : filtre ±12 km
      bool changed = false, any = false;
      // bornes au zéro des cartes local (référence d'affichage par défaut) :
      // valeur rangée sous le NM − S_cd au pixel
      const bool toCd = d.datum != (int)Datum::Legacy && d.datum != (int)Datum::Free;
      double lonW = 0, lonE = 0, latS = 0, latN = 0, la = 0;
      if (toCd) TileBounds(d.level, t.first, t.second, lonW, lonE, latS, latN);
      for (int k = 0; k < DepthTile::kN; ++k) {
        if (toCd && (k & 255) == 0) {  // latitude de la ligne de pixels
          double lo0;
          PixelToLonLat(d.level, t.first * 256.0 + 0.5, t.second * 256.0 + (k >> 8) + 0.5, lo0, la);
        }
        int32_t& v = tile.v[k];
        if (v == DepthTile::kEmpty) continue;
        int64_t c = v;
        if (toCd) {
          const double S = cdS.at(lonW + ((k & 255) + 0.5) * (lonE - lonW) / 256.0, la);
          if (!std::isnan(S)) c -= std::llround(S * 1000.0);
        }
        if (c < lo || c > hi) { v = DepthTile::kEmpty; ++gone; changed = true; continue; }
        any = true; ++count;
        zlo = std::min(zlo, v); zhi = std::max(zhi, v);
      }
      DbCell* c = cellFor(d.level, t.first, t.second, false, err);
      if (!any) {
        if (c) {
          sqlite3_stmt* q = nullptr;
          sqlite3_prepare_v2(c->db, "DELETE FROM src_tiles WHERE src=? AND z=? AND x=? AND y=?", -1,
                             &q, nullptr);
          sqlite3_bind_int64(q, 1, d.id);
          sqlite3_bind_int(q, 2, d.level);
          sqlite3_bind_int(q, 3, t.first);
          sqlite3_bind_int(q, 4, t.second);
          sqlite3_step(q);
          sqlite3_finalize(q);
        }
        continue;
      }
      // réécrite aussi quand des valeurs aberrantes ont été écartées à la lecture
      if (!writeSrc(d.id, d.level, t.first, t.second, tile, err)) return false;
      (void)changed;
      kept.insert(t);
      if ((k & 31) == 0) prog(0.5f * k / std::max<size_t>(1, native.size()), pd::tr("tuiles natives"));
    }
    std::map<TK, DepthTile> none;
    std::set<Key> touched;
    if (!buildPyramid(d.id, d.level, kept, none, false, touched, err,
                      [&](float f) { prog(0.5f + 0.5f * f, pd::tr("pyramide")); }, cancel))
      return false;
    keys.insert(touched.begin(), touched.end());
    if (count) { d.count = count; d.zmin = zlo / 1000.f; d.zmax = zhi / 1000.f; }
    if (!upsertSource(d, err)) return false;
  }
  if (removed) *removed = gone;
  if (!remergeSet(keys, prio, err,
                  [&](float f, const std::string& m) { if (progress) progress(0.8f + 0.2f * f, m); },
                  cancel))
    return false;
  return commitAll(err);
}

// ================================================================ référence verticale
const DatumStore::Tile& DatumSampler::tileAt(double& lon, double lat, double& lonW, double& latS) {
  if (lon >= 180.0) lon -= 360.0;
  if (lon < -180.0) lon += 360.0;
  int tx, ty;
  DatumStore::TileOf(lon, lat, tx, ty);
  auto it = tiles_.find({tx, ty});
  if (it == tiles_.end()) {
    if (tiles_.size() > 256) tiles_.clear();
    DatumStore::Tile t;
    if (!st_.get(k_, tx, ty, t)) t = DatumStore::Tile();
    it = tiles_.emplace(std::make_pair(tx, ty), std::move(t)).first;
  }
  DatumStore::TileBox(tx, ty, lonW, latS);
  return it->second;
}

bool DatumSampler::linked(double lon, double lat) {
  double lonW, latS;
  const DatumStore::Tile& t = tileAt(lon, lat, lonW, latS);
  if (!t.ok()) return false;
  if (!(t.origin & kOrigNone)) return true;
  // origine gardée pour la tuile entière : un nœud non défini se reconnaît à son écart exactement nul
  const double fx = std::min<double>(kDatumTileNodes, std::max(0.0, (lon - lonW) * kDatumPerDeg));
  const double fy = std::min<double>(kDatumTileNodes, std::max(0.0, (lat - latS) * kDatumPerDeg));
  const int i = std::min(kDatumTileNodes - 1, (int)fx), j = std::min(kDatumTileNodes - 1, (int)fy);
  for (int dj = 0; dj <= 1; ++dj)
    for (int di = 0; di <= 1; ++di)
      if (t.v[(size_t)(j + dj) * kDatumTileN + i + di] == 0.f) return false;
  return true;
}

std::string DatumSampler::modelAt(double lon, double lat) {
  double lonW, latS;
  return tileAt(lon, lat, lonW, latS).model;
}

double DatumSampler::at(double lon, double lat, int* origin) {
  double lonW, latS;
  const DatumStore::Tile& t = tileAt(lon, lat, lonW, latS);
  if (!t.ok()) return NAN;
  if (origin) *origin |= t.origin;
  const double fx = std::min<double>(kDatumTileNodes, std::max(0.0, (lon - lonW) * kDatumPerDeg));
  const double fy = std::min<double>(kDatumTileNodes, std::max(0.0, (lat - latS) * kDatumPerDeg));
  const int i = std::min(kDatumTileNodes - 1, (int)fx), j = std::min(kDatumTileNodes - 1, (int)fy);
  const double ax = fx - i, ay = fy - j;
  double sum = 0, w = 0;
  for (int dj = 0; dj <= 1; ++dj)
    for (int di = 0; di <= 1; ++di) {
      const float v = t.v[(size_t)(j + dj) * kDatumTileN + i + di];
      if (std::isnan(v)) continue;
      const double ww = (di ? ax : 1 - ax) * (dj ? ay : 1 - ay);
      sum += ww * v;
      w += ww;
    }
  return w > 1e-9 ? sum / w : NAN;
}

// Sondes mesurées « en eau » (sous le niveau moyen ou le plan d'eau) de la
// tuile, et parmi elles celles que le masque `m` désigne
static void WetIn(const DepthTile& t, const std::vector<uint8_t>& m, long long& wet, long long& in) {
  for (int k = 0; k < DepthTile::kN; ++k) {
    const int32_t v = t.v[k];
    if (v == DepthTile::kEmpty || v <= 0 || t.isInterp(k)) continue;
    ++wet;
    in += m[k] != 0;
  }
}

bool BathyDb::landVote(int z, const std::vector<std::pair<int, int>>& keys,
                       const std::function<const DepthTile*(const std::pair<int, int>&)>& get,
                       std::string& err, const std::atomic<bool>* cancel) {
  landUnknown_ = false;
  customWater_ = false;
  if (!land_ || !land_->isOpen()) return true;
  long long wet = 0, onLand = 0, wetC = 0, inC = 0;
  std::vector<uint8_t> m;
  for (const auto& k : keys) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    const DepthTile* t = get(k);
    if (!t) continue;
    if (land_->hasBase()) {
      if (!land_->tile(z, k.first, k.second, m, err)) return false;
      WetIn(*t, m, wet, onLand);
    }
    if (land_->hasCustomPolygons()) {
      if (!land_->customTile(z, k.first, k.second, m, err)) return false;
      WetIn(*t, m, wetC, inC);
    }
  }
  landUnknown_ = wet > 0 && onLand * 2 > wet;
  customWater_ = wetC > 0 && inC * 2 > wetC;  // sondes dans les polygones : ils tracent l'eau
  return true;
}

bool BathyDb::landTile(int z, int x, int y, const DepthTile* t, std::vector<uint8_t>& land,
                       std::string& err) {
  land.assign(DepthTile::kN, 0);
  if (!land_ || !land_->isOpen()) return true;
  if (land_->hasBase() && !(customWater_ && land_->hasCustomPolygons())) {
    if (!land_->tile(z, x, y, land, err)) return false;
    // Plan d'eau inconnu du fond de carte (petit lac, retenue, rivière :
    // rangés en terre par OSM et GSHHG) : la plupart des sondes mesurées de la
    // tuile tombent sur la « terre ». Fond ignoré ; tuile avec peu de sondes
    // mesurées : décision prise sur toute la source (landVote).
    long long wet = 0, onLand = 0;
    if (t) WetIn(*t, land, wet, onLand);
    if (wet >= kLandVoteMin ? onLand * 2 > wet : landUnknown_) std::fill(land.begin(), land.end(), 0);
  }
  if (land_->hasCustomPolygons()) {
    std::vector<uint8_t> in;
    if (!land_->customTile(z, x, y, in, err)) return false;
    for (int k = 0; k < DepthTile::kN; ++k)
      if (customWater_) land[k] = !in[k];  // polygones de l'eau (lac et ses îles)
      else if (in[k]) land[k] = 1;         // polygones de terre (îles, côte)
  }
  return true;
}

bool BathyDb::maskLand(int z, int x, int y, DepthTile& t, long long& removed, std::string& err) {
  removed = 0;
  if (!land_ || !land_->isOpen() || t.interp.empty()) return true;
  bool any = false;
  for (int k = 0; k < DepthTile::kN && !any; ++k) any = t.interp[k] && t.v[k] != DepthTile::kEmpty;
  if (!any) return true;
  std::vector<uint8_t> land;
  if (!landTile(z, x, y, &t, land, err)) return false;
  for (int k = 0; k < DepthTile::kN; ++k)
    if (land[k] && t.isInterp(k) && t.v[k] != DepthTile::kEmpty) {
      t.v[k] = DepthTile::kEmpty;
      t.setInterp(k, false);
      ++removed;
    }
  return true;
}

bool BathyDb::applyLandMask(const std::vector<int64_t>& ids, DbPriority prio, std::string& err,
                            const DbProgress& progress, const std::atomic<bool>* cancel,
                            long long* removed) {
  if (removed) *removed = 0;
  if (!land_ || !land_->isOpen()) { err = pd::tr("Trait de côte non choisi"); return false; }
  // sources dont une tuile native a des pixels interpolés sur la terre
  if (!flushWrites(err)) return false;
  std::vector<int64_t> todo;
  std::vector<DbCell*> cells = allCells(err);
  for (size_t n = 0; n < ids.size(); ++n) {
    const DbSource* d = source(ids[n]);
    if (!d) continue;
    if (progress) progress(0.f, pd::tr("Trait de côte : recherche des zones interpolées"));
    std::set<Key> keys;
    SourceKeys(cells, d->id, keys);
    std::vector<std::pair<int, int>> native;
    for (const Key& k : keys)
      if (std::get<0>(k) == d->level) native.emplace_back(std::get<1>(k), std::get<2>(k));
    DepthTile vt;
    if (!landVote(d->level, native,
                  [&](const std::pair<int, int>& k) -> const DepthTile* {
                    return readSrc(d->id, d->level, k.first, k.second, vt) ? &vt : nullptr;
                  },
                  err, cancel))
      return false;
    landUnknownOf_[d->id] = {landUnknown_, customWater_};
    bool hit = false;
    for (const Key& k : keys) {
      if (std::get<0>(k) != d->level) continue;
      if (cancel && *cancel) { err = "Annulé"; return false; }
      DepthTile t;
      if (!readSrc(d->id, d->level, std::get<1>(k), std::get<2>(k), t)) continue;
      long long g = 0;
      if (!maskLand(d->level, std::get<1>(k), std::get<2>(k), t, g, err)) return false;
      if (g) { hit = true; break; }
    }
    if (hit) todo.push_back(d->id);
  }
  if (todo.empty()) return true;
  long long total = 0;
  auto fn = [&](const DbSource& src, int z, int x, int y, DepthTile& t, std::string& e) {
    landUnknown_ = landUnknownOf_[src.id].first;
    customWater_ = landUnknownOf_[src.id].second;
    long long g = 0;
    if (!maskLand(z, x, y, t, g, e)) return false;
    total += g;
    return true;
  };
  if (!transformSources(todo, fn, prio, err, progress, cancel, pd::tr("Trait de côte"))) return false;
  if (removed) *removed = total;
  return true;
}

bool BathyDb::needsMigration() const {
  for (const DbSource& d : sources_)
    if (d.datum == (int)Datum::Legacy) return true;
  return false;
}

// Tuiles de surface (0,25°) couvrant l'emprise
static std::vector<std::pair<int, int>> DatumTilesFor(double lonMin, double lonMax, double latMin,
                                                      double latMax) {
  std::vector<std::pair<int, int>> v;
  if (lonMin > lonMax || latMin > latMax) return v;
  lonMin = std::max(-180.0, lonMin); lonMax = std::min(179.999999, lonMax);
  latMin = std::max(-89.9, latMin); latMax = std::min(89.9, latMax);
  int tx0, ty0, tx1, ty1;
  DatumStore::TileOf(lonMin, latMin, tx0, ty0);
  DatumStore::TileOf(lonMax, latMax, tx1, ty1);
  for (int ty = ty0; ty <= ty1; ++ty)
    for (int tx = tx0; tx <= tx1; ++tx) v.push_back({tx, ty});
  return v;
}

// Calcule les tuiles `want` de la surface k (par blocs de 2° au plus) et
// les range dans `out` (sans écrire)
static bool ComputeDatumTiles(DatumProvider& prov, Datum k, const std::vector<std::pair<int, int>>& want,
                              std::map<std::pair<int, int>, DatumStore::Tile>& out, std::string& err,
                              const std::atomic<bool>* cancel) {
  const int B = 8;  // tuiles de 0,25° par bloc
  std::map<std::pair<int, int>, std::vector<std::pair<int, int>>> blocks;
  for (const auto& t : want) {
    const int bx = t.first >= 0 ? t.first / B : -((-t.first + B - 1) / B);
    const int by = t.second >= 0 ? t.second / B : -((-t.second + B - 1) / B);
    blocks[{bx, by}].push_back(t);
  }
  const std::string model = k == Datum::Ell ? prov.mssModel() : std::string();
  for (const auto& bk : blocks) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    int tx0 = INT32_MAX, ty0 = INT32_MAX, tx1 = INT32_MIN, ty1 = INT32_MIN;
    for (const auto& t : bk.second) {
      tx0 = std::min(tx0, t.first); tx1 = std::max(tx1, t.first);
      ty0 = std::min(ty0, t.second); ty1 = std::max(ty1, t.second);
    }
    double lonW, latS, lonE, latN;
    DatumStore::TileBox(tx0, ty0, lonW, latS);
    DatumStore::TileBox(tx1 + 1, ty1 + 1, lonE, latN);
    Grid2D g;
    std::vector<uint8_t> org;
    if (!prov.compute(k, lonW, lonE, latS, latN, g, org, err, cancel)) return false;
    for (const auto& t : bk.second) {
      double tw, ts;
      DatumStore::TileBox(t.first, t.second, tw, ts);
      const int i0 = (int)std::lround((tw - g.lonW) * kDatumPerDeg);
      const int jN = (int)std::lround((g.latN - ts) * kDatumPerDeg);  // ligne du bord sud
      DatumStore::Tile T;
      T.v.assign((size_t)kDatumTileN * kDatumTileN, NAN);
      T.model = model;
      bool any = false;
      for (int r = 0; r < kDatumTileN; ++r)      // r = 0 : sud
        for (int q = 0; q < kDatumTileN; ++q) {
          const int i = i0 + q, j = jN - r;
          if (i < 0 || j < 0 || i >= g.nx || j >= g.ny) continue;
          const size_t s = (size_t)j * g.nx + i;
          T.v[(size_t)r * kDatumTileN + q] = g.v[s];
          T.origin |= org[s];
          any = any || !std::isnan(g.v[s]);
        }
      if (any) out[t] = std::move(T);
    }
  }
  return true;
}

bool BathyDb::ensureDatum(Datum k, double lonMin, double lonMax, double latMin, double latMax,
                          std::string& err, const std::atomic<bool>* cancel) {
  if (!DatumHasSurface(k)) return true;
  std::vector<std::pair<int, int>> want;
  for (const auto& t : DatumTilesFor(lonMin, lonMax, latMin, latMax))
    if (!datum_.has(k, t.first, t.second)) want.push_back(t);
  if (want.empty()) return true;
  if (!provider_ || !provider_->available(k)) {
    if (k == Datum::Cd) {  // sans référence : écart nul, « non défini »
      DatumStore::Tile T;
      T.v.assign((size_t)kDatumTileN * kDatumTileN, 0.f);
      T.origin = kOrigNone;
      if (!datum_.begin(err)) return false;
      for (const auto& t : want)
        if (!datum_.put(k, t.first, t.second, T, err)) { datum_.rollback(); return false; }
      return datum_.commit(err);
    }
    err = k == Datum::Lat ? pd::tr("Profondeurs au LAT : l'atlas de marée FES2022 (.pdtide) est nécessaire "
                                   "(réglages de la marée)")
                          : pd::tr("Hauteurs ellipsoïdales hors France : la surface moyenne océanique "
                                   "(MSS, .pdgrid) est nécessaire");
    return false;
  }
  std::map<std::pair<int, int>, DatumStore::Tile> got;
  if (!ComputeDatumTiles(*provider_, k, want, got, err, cancel)) return false;
  if (!datum_.begin(err)) return false;
  for (auto& kv : got)
    if (!datum_.put(k, kv.first.first, kv.first.second, kv.second, err)) { datum_.rollback(); return false; }
  return datum_.commit(err);
}

bool BathyDb::syncDatum(std::string& err, int* adopted, int* copied) {
  if (adopted) *adopted = 0;
  if (copied) *copied = 0;
  if (!flushWrites(err)) return false;
  std::vector<DbCell*> cells = allCells(err);
  struct Range { DbCell* c; int tx0, tx1, ty0, ty1; };
  auto metaOf = [](DbCell* c) {
    std::string v;
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(c->db, "SELECT value FROM meta WHERE key='datum_stamp'", -1, &q, nullptr);
    if (q && sqlite3_step(q) == SQLITE_ROW)
      if (const unsigned char* t = sqlite3_column_text(q, 0)) v = (const char*)t;
    sqlite3_finalize(q);
    return v;
  };
  auto rangeOf = [&](DbCell* c, Range& r) {
    double lonW, latS;
    bool lg;
    if (!ParseCellFileName(fs::u8path(c->path).filename().u8string(), lonW, latS, lg, ext())) return false;
    const double deg = lg ? 1.0 : cellDeg_;
    r.c = c;
    DatumStore::TileOf(lonW + 1e-9, latS + 1e-9, r.tx0, r.ty0);
    DatumStore::TileOf(lonW + deg - 1e-9, latS + deg - 1e-9, r.tx1, r.ty1);
    return true;
  };
  std::string st = datum_.stamp();
  std::vector<Range> todo;
  for (DbCell* c : cells) {
    Range r;
    if ((st.empty() || metaOf(c) != st) && rangeOf(c, r)) todo.push_back(r);
  }
  if (todo.empty()) return true;
  const size_t N = (size_t)kDatumTileN * kDatumTileN;
  // 1) surfaces des .pdb absentes du fichier du dossier (base copiée d'ailleurs)
  int nAdopt = 0;
  for (const Range& r : todo) {
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(r.c->db, "SELECT kind, tx, ty, origin, model, data FROM datum_surf", -1, &q, nullptr);
    while (q && sqlite3_step(q) == SQLITE_ROW) {
      const int k = sqlite3_column_int(q, 0), tx = sqlite3_column_int(q, 1), ty = sqlite3_column_int(q, 2);
      const void* b = sqlite3_column_blob(q, 5);
      if (k < 0 || k >= kDatumSurfaces || !b || (size_t)sqlite3_column_bytes(q, 5) != N * sizeof(float) ||
          datum_.has((Datum)k, tx, ty))
        continue;
      DatumStore::Tile T;
      T.origin = sqlite3_column_int(q, 3);
      const unsigned char* m = sqlite3_column_text(q, 4);
      T.model = m ? (const char*)m : "";
      T.v.resize(N);
      std::memcpy(T.v.data(), b, N * sizeof(float));
      if (!nAdopt && !datum_.begin(err)) { sqlite3_finalize(q); return false; }
      if (!datum_.put((Datum)k, tx, ty, T, err)) { sqlite3_finalize(q); datum_.rollback(); return false; }
      ++nAdopt;
    }
    sqlite3_finalize(q);
  }
  if (nAdopt) {
    if (!datum_.commit(err)) return false;
    st = datum_.stamp();
    todo.clear();  // nouvelle révision : toutes les copies à vérifier
    for (DbCell* c : cells) {
      Range r;
      if (rangeOf(c, r)) todo.push_back(r);
    }
  }
  if (adopted) *adopted = nAdopt;
  if (st.empty()) return true;  // aucune surface dans le dossier
  // 2) copie dans chaque .pdb des surfaces de son emprise
  int nCopy = 0;
  for (const Range& r : todo) {
    if (!r.c->begin(err)) return false;
    sqlite3_stmt* get = nullptr;
    sqlite3_stmt* put = nullptr;
    sqlite3_prepare_v2(r.c->db, "SELECT origin, model, data FROM datum_surf WHERE kind=? AND tx=? AND ty=?", -1,
                       &get, nullptr);
    sqlite3_prepare_v2(r.c->db, "INSERT OR REPLACE INTO datum_surf VALUES(?,?,?,?,?,?)", -1, &put, nullptr);
    bool ok = get && put;
    for (int k = 0; k < kDatumSurfaces && ok; ++k)
      for (int ty = r.ty0; ty <= r.ty1 && ok; ++ty)
        for (int tx = r.tx0; tx <= r.tx1 && ok; ++tx) {
          DatumStore::Tile T;
          if (!datum_.get((Datum)k, tx, ty, T)) continue;
          sqlite3_reset(get);
          sqlite3_bind_int(get, 1, k);
          sqlite3_bind_int(get, 2, tx);
          sqlite3_bind_int(get, 3, ty);
          bool same = false;
          if (sqlite3_step(get) == SQLITE_ROW) {
            const void* b = sqlite3_column_blob(get, 2);
            const unsigned char* m = sqlite3_column_text(get, 1);
            same = sqlite3_column_int(get, 0) == T.origin && T.model == (m ? (const char*)m : "") && b &&
                   (size_t)sqlite3_column_bytes(get, 2) == N * sizeof(float) &&
                   std::memcmp(b, T.v.data(), N * sizeof(float)) == 0;
          }
          sqlite3_reset(get);
          if (same) continue;
          sqlite3_reset(put);
          sqlite3_bind_int(put, 1, k);
          sqlite3_bind_int(put, 2, tx);
          sqlite3_bind_int(put, 3, ty);
          sqlite3_bind_int(put, 4, T.origin);
          sqlite3_bind_text(put, 5, T.model.c_str(), -1, SQLITE_TRANSIENT);
          sqlite3_bind_blob(put, 6, T.v.data(), (int)(N * sizeof(float)), SQLITE_TRANSIENT);
          ok = sqlite3_step(put) == SQLITE_DONE;
          ++nCopy;
        }
    sqlite3_finalize(get);
    sqlite3_finalize(put);
    if (ok) {
      const std::string sql = "INSERT OR REPLACE INTO meta VALUES('datum_stamp', '" + st + "')";
      ok = r.c->exec(sql.c_str(), err);
    } else {
      err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(r.c->db) + " (" + r.c->path + ")";
    }
    if (!ok) { r.c->rollback(); return false; }
    if (!r.c->commit(err)) return false;
  }
  if (copied) *copied = nCopy;
  return true;
}

bool BathyDb::ensureDatumForSources(Datum k, std::string& err, const DbProgress& progress,
                                    const std::atomic<bool>* cancel) {
  for (size_t n = 0; n < sources_.size(); ++n) {
    const DbSource& d = sources_[n];
    if (progress) progress((float)n / sources_.size(), pd::tr("Surfaces de référence : ") + DatumName(k));
    if (!ensureDatum(k, d.lonMin - 0.01, d.lonMax + 0.01, d.latMin - 0.01, d.latMax + 0.01, err, cancel))
      return false;
  }
  return true;
}

bool BathyDb::transformSources(const std::vector<int64_t>& ids, const TileFn& fn, DbPriority prio,
                               std::string& err, const DbProgress& progress,
                               const std::atomic<bool>* cancel, const std::string& title) {
  using TK = std::pair<int, int>;
  std::set<Key> keys;
  std::vector<DbCell*> cells = allCells(err);
  for (size_t n = 0; n < ids.size(); ++n) {
    auto sit = std::find_if(sources_.begin(), sources_.end(),
                            [&](const DbSource& d) { return d.id == ids[n]; });
    if (sit == sources_.end()) continue;
    DbSource& d = *sit;
    const std::string label = title + " " + std::to_string(n + 1) + "/" + std::to_string(ids.size());
    auto prog = [&](float f, const std::string& what) {
      if (progress) progress(0.85f * (n + f) / ids.size(), label + " : " + what);
    };
    if (!flushWrites(err)) return false;
    std::set<Key> old;
    SourceKeys(cells, d.id, old);
    keys.insert(old.begin(), old.end());
    std::vector<TK> native;
    for (const Key& k : old)
      if (std::get<0>(k) == d.level) native.push_back({std::get<1>(k), std::get<2>(k)});
    for (DbCell* c : cells) {  // niveaux inférieurs : reconstruits depuis le niveau natif
      if (!c->begin(err)) return false;
      sqlite3_stmt* q = nullptr;
      sqlite3_prepare_v2(c->db, "DELETE FROM src_tiles WHERE src=? AND z<?", -1, &q, nullptr);
      sqlite3_bind_int64(q, 1, d.id);
      sqlite3_bind_int(q, 2, d.level);
      sqlite3_step(q);
      sqlite3_finalize(q);
    }
    std::set<TK> kept;
    long long count = 0;
    int32_t zlo = INT32_MAX, zhi = INT32_MIN;
    for (size_t k = 0; k < native.size(); ++k) {
      if (cancel && *cancel) { err = "Annulé"; return false; }
      const TK& t = native[k];
      DepthTile tile;
      if (!readSrc(d.id, d.level, t.first, t.second, tile)) continue;
      if (!fn(d, d.level, t.first, t.second, tile, err)) return false;
      bool any = false;
      for (int32_t& v : tile.v) {
        if (v == DepthTile::kEmpty) continue;
        any = true; ++count;
        zlo = std::min(zlo, v); zhi = std::max(zhi, v);
      }
      if (!any) continue;
      if (!writeSrc(d.id, d.level, t.first, t.second, tile, err)) return false;
      kept.insert(t);
      if ((k & 31) == 0) prog(0.6f * k / std::max<size_t>(1, native.size()), pd::tr("tuiles natives"));
    }
    std::map<TK, DepthTile> none;
    std::set<Key> touched;
    if (!buildPyramid(d.id, d.level, kept, none, false, touched, err,
                      [&](float f) { prog(0.6f + 0.4f * f, pd::tr("pyramide")); }, cancel))
      return false;
    keys.insert(touched.begin(), touched.end());
    if (count) { d.count = count; d.zmin = zlo / 1000.f; d.zmax = zhi / 1000.f; }
    if (!upsertSource(d, err)) return false;
  }
  if (!remergeSet(keys, prio, err,
                  [&](float f, const std::string& m) { if (progress) progress(0.85f + 0.15f * f, m); },
                  cancel))
    return false;
  return commitAll(err);
}

// Ajoute `delta(lon, lat)` (m, arrondi au mm) à chaque pixel de la tuile
template <class F> static void ShiftTile(int z, int x, int y, DepthTile& t, F delta) {
  double lonW, lonE, latS, latN;
  TileBounds(z, x, y, lonW, lonE, latS, latN);
  const double dl = (lonE - lonW) / 256.0;
  for (int j = 0; j < 256; ++j) {
    double lo, la;
    PixelToLonLat(z, x * 256.0 + 0.5, y * 256.0 + j + 0.5, lo, la);
    for (int i = 0; i < 256; ++i) {
      int32_t& v = t.v[j * 256 + i];
      if (v == DepthTile::kEmpty) continue;
      const double d = delta(lonW + (i + 0.5) * dl, la);
      if (std::isnan(d)) continue;
      v = (int32_t)std::max<int64_t>(-DepthTile::kMaxAbs,
                                     std::min<int64_t>(DepthTile::kMaxAbs, v + std::llround(d * 1000.0)));
    }
  }
}

bool BathyDb::migrate(const std::string& backupDir, DbPriority prio, std::string& err,
                      const DbProgress& progress, const std::atomic<bool>* cancel) {
  std::vector<int64_t> ids;
  for (const DbSource& d : sources_)
    if (d.datum == (int)Datum::Legacy) ids.push_back(d.id);
  if (ids.empty()) return true;
  if (!flushWrites(err)) return false;
  // 1) copie de sauvegarde des fichiers de la base (journal vidé d'abord)
  if (!backupDir.empty()) {
    std::error_code ec;
    fs::create_directories(fs::u8path(backupDir), ec);
    std::vector<DbCell*> cells = allCells(err);
    size_t n = 0;
    for (DbCell* c : cells) {
      if (cancel && *cancel) { err = "Annulé"; return false; }
      if (progress) progress(0.1f * n++ / std::max<size_t>(1, cells.size()), pd::tr("Copie de sauvegarde"));
      sqlite3_wal_checkpoint_v2(c->db, nullptr, SQLITE_CHECKPOINT_TRUNCATE, nullptr, nullptr);
      const fs::path src = fs::u8path(c->path);
      fs::copy_file(src, fs::u8path(backupDir) / src.filename(), fs::copy_options::skip_existing, ec);
      if (ec) { err = pd::tr("Copie de sauvegarde impossible : ") + ec.message(); return false; }
    }
  }
  // 2) surfaces du zéro des cartes sur l'emprise de chaque source
  for (size_t n = 0; n < ids.size(); ++n) {
    const DbSource* d = source(ids[n]);
    if (progress) progress(0.1f + 0.1f * n / ids.size(), pd::tr("Surfaces de référence"));
    if (!ensureDatum(Datum::Cd, d->lonMin - 0.01, d->lonMax + 0.01, d->latMin - 0.01, d->latMax + 0.01,
                     err, cancel))
      return false;
  }
  // 3) profondeurs au niveau moyen : + S_cd au pixel
  DatumSampler S(datum_, Datum::Cd);
  for (DbSource& d : sources_)
    if (d.datum == (int)Datum::Legacy) d.datum = (int)Datum::Cd;  // inscrit avec la source
  auto fn = [&](const DbSource&, int z, int x, int y, DepthTile& t, std::string&) {
    ShiftTile(z, x, y, t, [&](double lo, double la) { return S.at(lo, la); });
    return true;
  };
  const bool ok = transformSources(
      ids, fn, prio, err,
      [&](float f, const std::string& m) { if (progress) progress(0.2f + 0.8f * f, m); }, cancel,
      pd::tr("Migration"));
  if (!ok) {
    for (DbSource& d : sources_)
      if (std::find(ids.begin(), ids.end(), d.id) != ids.end()) d.datum = (int)Datum::Legacy;
  }
  return ok;
}

bool BathyDb::updateDatum(DbPriority prio, std::string& err, const DbProgress& progress,
                          const std::atomic<bool>* cancel, int* changed) {
  if (changed) *changed = 0;
  if (!provider_) { err = pd::tr("Références verticales non configurées"); return false; }
  // anciennes et nouvelles surfaces, pour chaque référence utilisée
  struct Change { std::map<std::pair<int, int>, DatumStore::Tile> oldT, newT; };
  Change ch[kDatumSurfaces];
  for (int k = 0; k < kDatumSurfaces; ++k) {
    const Datum K = (Datum)k;
    if (progress) progress(0.25f * k / kDatumSurfaces, pd::tr("Surfaces de référence : ") + DatumName(K));
    std::vector<std::pair<int, int>> want = datum_.tiles(K);
    if (want.empty() || !provider_->available(K)) continue;
    std::map<std::pair<int, int>, DatumStore::Tile> got;
    if (!ComputeDatumTiles(*provider_, K, want, got, err, cancel)) return false;
    for (auto& kv : got) {
      DatumStore::Tile o;
      if (!datum_.get(K, kv.first.first, kv.first.second, o)) continue;
      bool diff = o.origin != kv.second.origin;
      for (size_t q = 0; q < o.v.size() && !diff; ++q) {
        const float a = o.v[q], b = kv.second.v[q];
        diff = std::isnan(a) != std::isnan(b) || (!std::isnan(a) && std::fabs(a - b) > 0.0005f);
      }
      if (!diff) continue;
      ch[k].oldT[kv.first] = std::move(o);
      ch[k].newT[kv.first] = std::move(kv.second);
    }
  }
  // sources touchées par une surface modifiée
  std::vector<int64_t> ids;
  for (const DbSource& d : sources_) {
    if (!DatumHasSurface((Datum)d.datum)) continue;
    const auto& c = ch[d.datum];
    if (c.newT.empty()) continue;
    for (const auto& t : DatumTilesFor(d.lonMin, d.lonMax, d.latMin, d.latMax))
      if (c.newT.count(t)) { ids.push_back(d.id); break; }
  }
  auto sampleT = [](const std::map<std::pair<int, int>, DatumStore::Tile>& m, double lon, double lat) -> double {
    int tx, ty;
    DatumStore::TileOf(lon, lat, tx, ty);
    auto it = m.find({tx, ty});
    if (it == m.end()) return NAN;
    double lonW, latS;
    DatumStore::TileBox(tx, ty, lonW, latS);
    const double fx = std::min<double>(kDatumTileNodes, std::max(0.0, (lon - lonW) * kDatumPerDeg));
    const double fy = std::min<double>(kDatumTileNodes, std::max(0.0, (lat - latS) * kDatumPerDeg));
    const int i = std::min(kDatumTileNodes - 1, (int)fx), j = std::min(kDatumTileNodes - 1, (int)fy);
    const double ax = fx - i, ay = fy - j;
    double s = 0, w = 0;
    for (int dj = 0; dj <= 1; ++dj)
      for (int di = 0; di <= 1; ++di) {
        const float v = it->second.v[(size_t)(j + dj) * kDatumTileN + i + di];
        if (std::isnan(v)) continue;
        const double ww = (di ? ax : 1 - ax) * (dj ? ay : 1 - ay);
        s += ww * v; w += ww;
      }
    return w > 1e-9 ? s / w : NAN;
  };
  if (!ids.empty()) {
    auto fn = [&](const DbSource& d, int z, int x, int y, DepthTile& t, std::string&) {
      const Change& c = ch[d.datum];
      ShiftTile(z, x, y, t, [&](double lo, double la) {
        if (lo >= 180.0) lo -= 360.0;
        const double a = sampleT(c.oldT, lo, la), b = sampleT(c.newT, lo, la);
        return (std::isnan(a) || std::isnan(b)) ? 0.0 : b - a;
      });
      return true;
    };
    if (!transformSources(ids, fn, prio, err,
                          [&](float f, const std::string& m) { if (progress) progress(0.25f + 0.7f * f, m); },
                          cancel, pd::tr("Mise à jour")))
      return false;
  }
  // nouvelles surfaces rangées une fois les sources corrigées
  if (!datum_.begin(err)) return false;
  for (int k = 0; k < kDatumSurfaces; ++k)
    for (auto& kv : ch[k].newT)
      if (!datum_.put((Datum)k, kv.first.first, kv.first.second, kv.second, err)) { datum_.rollback(); return false; }
  if (!datum_.commit(err)) return false;
  if (changed) *changed = (int)ids.size();
  return true;
}

bool BathyDb::removeSources(const std::vector<int64_t>& ids, DbPriority prio, std::string& err,
                            const DbProgress& progress) {
  if (!flushWrites(err)) return false;
  std::vector<DbSource> gone;
  for (int64_t id : ids)
    if (const DbSource* sp = source(id)) gone.push_back(*sp);
  if (gone.empty()) { err = pd::tr("Source inconnue"); return false; }
  std::set<Key> keys;
  auto cells = allCells(err);
  for (const DbSource& s : gone) {
    SourceKeys(cells, s.id, keys);
    for (DbCell* c : cells) {
      if (!c->begin(err)) return false;
      char sql[240];
      std::snprintf(sql, sizeof sql,
                    "DELETE FROM src_tiles WHERE src=%lld; DELETE FROM sources WHERE id=%lld; "
                    "DELETE FROM rejected WHERE src=%lld; DELETE FROM survey_cards WHERE src=%lld;",
                    (long long)s.id, (long long)s.id, (long long)s.id, (long long)s.id);
      if (!c->exec(sql, err)) return false;
    }
    sources_.erase(std::remove_if(sources_.begin(), sources_.end(),
                                  [&](const DbSource& d) { return d.id == s.id; }),
                   sources_.end());
  }
  for (const DbSource& s : gone) affectedByBox(s, keys);
  if (!remergeSet(keys, prio, err, progress, nullptr)) return false;
  if (!commitAll(err)) return false;
  // journal vidé (les pages libérées sont réutilisées par les imports suivants)
  for (DbCell* c : allCells(err)) c->exec("PRAGMA wal_checkpoint(TRUNCATE);", err);
  pruneEmptyCells();
  // fiche effacée avec le levé (Q86 a)
  bool carded = false;
  if (kind_ == DbKind::Depth && cardsErr_.empty())
    for (const DbSource& s : gone) carded = cards_.erase(s.id) > 0 || carded;
  return !carded || saveCards(err);
}

// Fichiers de cellule sans aucune source (dernière source retirée) : fermés
// et supprimés. Un fichier encore ouvert ailleurs (Windows) reste ; il sera
// supprimé au prochain retrait. Appelé seulement par l'opération en cours
// sur la base (jamais pendant un import, où une cellule neuve est vide un temps).
int BathyDb::pruneEmptyCells() {
  std::string err;
  allCells(err);
  int n = 0;
  for (auto it = cells_.begin(); it != cells_.end();) {
    DbCell* c = it->second.get();
    int count = -1;
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(c->db, "SELECT COUNT(*) FROM sources", -1, &q, nullptr);
    if (q && sqlite3_step(q) == SQLITE_ROW) count = sqlite3_column_int(q, 0);
    sqlite3_finalize(q);
    q = nullptr;
    if (count == 0 && kind_ == DbKind::Imagery) {  // fichier sans image mais avec des contacts : gardé (T19e)
      count = -1;
      if (sqlite3_prepare_v2(c->db, "SELECT COUNT(*) FROM contacts", -1, &q, nullptr) == SQLITE_OK &&
          sqlite3_step(q) == SQLITE_ROW)
        count = sqlite3_column_int(q, 0);
      sqlite3_finalize(q);
    }
    if (count != 0 || c->inTx) { ++it; continue; }
    const std::string path = c->path;
    it = cells_.erase(it);  // fermeture du fichier
    std::error_code ec;
    fs::remove(fs::u8path(path + "-wal"), ec);
    fs::remove(fs::u8path(path + "-shm"), ec);
    if (fs::remove(fs::u8path(path), ec)) ++n;
  }
  return n;
}

// ------------------------------------------------------------- contacts du sonar latéral (T19e)
namespace {
// Contour : [lat, lon] en doubles IEEE 754 petit-boutiens, écrits et lus octet par octet ; illisible : vide
std::string OutlineBlob(const std::vector<std::array<double, 2>>& o) {
  std::string b;
  for (const auto& p : o)
    for (double v : p) {
      uint64_t u = 0;
      std::memcpy(&u, &v, 8);
      for (int k = 0; k < 8; ++k) b.push_back(static_cast<char>((u >> (8 * k)) & 0xFF));
    }
  return b;
}
std::vector<std::array<double, 2>> OutlineOfBlob(const unsigned char* b, size_t n) {
  std::vector<std::array<double, 2>> o;
  if (!b || n % 16 != 0 || n / 16 < 3 || n / 16 > 64) return o;
  for (size_t i = 0; i < n; i += 16) {
    std::array<double, 2> p{{0, 0}};
    for (int j = 0; j < 2; ++j) {
      uint64_t u = 0;
      for (int k = 0; k < 8; ++k) u |= static_cast<uint64_t>(b[i + 8 * j + k]) << (8 * k);
      std::memcpy(&p[j], &u, 8);
    }
    if (!(std::fabs(p[0]) <= 90) || !(std::fabs(p[1]) <= 180)) return {};
    o.push_back(p);
  }
  return o;
}
}  // namespace

bool BathyDb::contacts(std::vector<DbContact>& out, std::string& err) {
  out.clear();
  if (kind_ != DbKind::Imagery) return true;
  for (DbCell* c : allCells(err)) {
    sqlite3_stmt* q = nullptr;
    if (sqlite3_prepare_v2(c->db,
                           "SELECT uuid,session,product,t,lat,lon,kind,name,note,length,width,height,simulated,gone,"
                           "thumb,west,south,east,north,outline FROM contacts",
                           -1, &q, nullptr) != SQLITE_OK) {
      err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(c->db) + " (" + c->path + ")";
      return false;
    }
    int rc;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
      const auto txt = [&](int i) {
        const unsigned char* t = sqlite3_column_text(q, i);
        return t ? std::string((const char*)t, (size_t)sqlite3_column_bytes(q, i)) : std::string();
      };
      const auto num = [&](int i) {
        return sqlite3_column_type(q, i) == SQLITE_NULL ? std::numeric_limits<double>::quiet_NaN()
                                                        : sqlite3_column_double(q, i);
      };
      DbContact d;
      d.uuid = txt(0);
      d.session = txt(1);
      d.product = txt(2);
      d.t = sqlite3_column_int64(q, 3);
      d.lat = num(4);
      d.lon = num(5);
      d.kind = txt(6);
      d.name = txt(7);
      d.note = txt(8);
      d.lengthM = num(9);
      d.widthM = num(10);
      d.heightM = num(11);
      d.simulated = sqlite3_column_int(q, 12) != 0;
      d.gone = sqlite3_column_int(q, 13) != 0;
      if (const void* b = sqlite3_column_blob(q, 14)) d.thumb.assign((const char*)b, (size_t)sqlite3_column_bytes(q, 14));
      for (int k = 0; k < 4; ++k) d.box[k] = sqlite3_column_double(q, 15 + k);
      d.outline = OutlineOfBlob(static_cast<const unsigned char*>(sqlite3_column_blob(q, 19)),
                                static_cast<size_t>(sqlite3_column_bytes(q, 19)));
      if (std::isfinite(d.lat) && std::isfinite(d.lon)) out.push_back(std::move(d));
    }
    sqlite3_finalize(q);
    if (rc != SQLITE_DONE) {
      err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(c->db) + " (" + c->path + ")";
      return false;
    }
  }
  std::sort(out.begin(), out.end(), [](const DbContact& a, const DbContact& b) {
    return a.t != b.t ? a.t < b.t : a.uuid < b.uuid;
  });
  return true;
}

// Contact rangé dans le fichier de sa cellule, retiré des autres (transaction ouverte, validée par commitAll)
bool BathyDb::writeContact(const std::string& uuid, const DbContact* c, std::string& err) {
  const std::string home = c ? CellFileName(c->lon, c->lat, cellDeg_, ext()) : std::string();
  if (c && !cellByName(home, true, err)) return false;
  for (auto& kv : cells_) {
    DbCell* o = kv.second.get();
    if (!o->begin(err)) return false;
    const bool in = c && kv.first == home;
    sqlite3_stmt* w = nullptr;
    sqlite3_prepare_v2(o->db,
                       in ? "INSERT OR REPLACE INTO contacts(uuid,session,product,t,lat,lon,kind,name,note,length,width,"
                            "height,simulated,gone,thumb,west,south,east,north,outline) "
                            "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"
                          : "DELETE FROM contacts WHERE uuid=?",
                       -1, &w, nullptr);
    const auto txt = [&](int i, const std::string& s) {
      sqlite3_bind_text(w, i, s.data(), (int)s.size(), SQLITE_TRANSIENT);
    };
    const auto num = [&](int i, double v) {
      if (std::isfinite(v)) sqlite3_bind_double(w, i, v);
      else sqlite3_bind_null(w, i);
    };
    txt(1, uuid);
    if (in) {
      txt(2, c->session);
      txt(3, c->product);
      sqlite3_bind_int64(w, 4, c->t);
      num(5, c->lat);
      num(6, c->lon);
      txt(7, c->kind);
      txt(8, c->name);
      txt(9, c->note);
      num(10, c->lengthM);
      num(11, c->widthM);
      num(12, c->heightM);
      sqlite3_bind_int(w, 13, c->simulated ? 1 : 0);
      sqlite3_bind_int(w, 14, c->gone ? 1 : 0);
      if (c->thumb.empty()) sqlite3_bind_null(w, 15);
      else sqlite3_bind_blob(w, 15, c->thumb.data(), (int)c->thumb.size(), SQLITE_TRANSIENT);
      for (int k = 0; k < 4; ++k) num(16 + k, c->box[k]);
      const std::string ob = OutlineBlob(c->outline);
      if (ob.empty()) sqlite3_bind_null(w, 20);
      else sqlite3_bind_blob(w, 20, ob.data(), (int)ob.size(), SQLITE_TRANSIENT);
    }
    const int rc = w ? sqlite3_step(w) : SQLITE_ERROR;
    if (rc != SQLITE_DONE) err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(o->db) + " (" + o->path + ")";
    sqlite3_finalize(w);
    if (rc != SQLITE_DONE) return false;
  }
  return true;
}

bool BathyDb::applyContacts(const std::vector<ContactUpdate>& updates, const ContactChoices& choices, std::string& err,
                            std::vector<DbContact>* all) {
  std::vector<DbContact> list;
  if (kind_ != DbKind::Imagery || !contacts(list, err)) return false;
  std::vector<std::string> touched;
  for (const ContactUpdate& u : updates) ApplyContactUpdate(list, u, choices, &touched);
  std::sort(touched.begin(), touched.end());
  touched.erase(std::unique(touched.begin(), touched.end()), touched.end());
  bool ok = true;
  for (const std::string& id : touched) {
    const DbContact* c = nullptr;
    for (const DbContact& x : list)
      if (x.uuid == id) c = &x;
    if (!(ok = writeContact(id, c, err))) break;
  }
  ok = ok && commitAll(err);
  if (!ok) {
    rollbackAll();
    return false;
  }
  if (all) all->swap(list);
  return true;
}

bool BathyDb::setVisible(const std::vector<int64_t>& ids, bool visible, DbPriority prio,
                         std::string& err, const DbProgress& progress) {
  auto cells = allCells(err);
  std::set<Key> keys;
  for (int64_t id : ids) {
    DbSource* sp = nullptr;
    for (auto& s : sources_)
      if (s.id == id) sp = &s;
    if (!sp || sp->visible == visible) continue;
    sp->visible = visible;
    for (DbCell* c : cells) {
      if (!c->begin(err)) return false;
      char sql[128];
      std::snprintf(sql, sizeof sql, "UPDATE sources SET visible=%d WHERE id=%lld;", visible ? 1 : 0,
                    (long long)id);
      if (!c->exec(sql, err)) return false;
    }
    SourceKeys(cells, id, keys);
    affectedByBox(*sp, keys);
  }
  if (!remergeSet(keys, prio, err, progress, nullptr)) return false;
  return commitAll(err);
}

bool BathyDb::setGroup(const std::vector<int64_t>& ids, const std::string& group, std::string& err) {
  auto cells = allCells(err);
  for (int64_t id : ids) {
    for (auto& s : sources_)
      if (s.id == id) s.group = group;
    for (DbCell* c : cells) {
      if (!c->begin(err)) return false;
      sqlite3_stmt* q = nullptr;
      sqlite3_prepare_v2(c->db, "UPDATE sources SET grp=? WHERE id=?", -1, &q, nullptr);
      sqlite3_bind_text(q, 1, group.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_int64(q, 2, id);
      const int rc = sqlite3_step(q);
      sqlite3_finalize(q);
      if (rc != SQLITE_DONE) { err = std::string(pd::tr("Base : ")) + sqlite3_errmsg(c->db); return false; }
    }
  }
  return commitAll(err);
}

bool BathyDb::setParams(const std::vector<int64_t>& ids, const std::string& params,
                        std::string& err) {
  if (!flushWrites(err)) return false;
  for (DbCell* c : allCells(err)) {
    if (!c->begin(err)) return false;
    for (int64_t id : ids) {
      sqlite3_stmt* q = nullptr;
      sqlite3_prepare_v2(c->db, "UPDATE sources SET params=? WHERE id=?", -1, &q, nullptr);
      sqlite3_bind_text(q, 1, params.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_int64(q, 2, id);
      sqlite3_step(q);
      sqlite3_finalize(q);
    }
  }
  for (auto& d : sources_)
    if (std::find(ids.begin(), ids.end(), d.id) != ids.end()) d.params = params;
  return commitAll(err);
}

bool BathyDb::setDescription(int64_t id, const std::string& name, const std::string& path,
                             const std::string& group, const std::string& params, const std::string& info,
                             std::string& err) {
  for (auto& d : sources_) {
    if (d.id != id) continue;
    DbSource m = d;
    m.name = name;
    m.path = path;
    m.group = group;
    m.params = params;
    m.info = info;
    if (!flushWrites(err) || !upsertSource(m, err)) return false;
    d = m;
    return commitAll(err);
  }
  err = "source inconnue";
  return false;
}

// Date du levé (AAAA-MM-JJ) : métadonnée ; la fusion n'est refaite, sur les
// seules tuiles des sources concernées, que si la règle de priorité utilise la date
bool BathyDb::setDates(const std::vector<int64_t>& ids, const std::string& date, DbPriority prio,
                       std::string& err, const DbProgress& progress) {
  if (!flushWrites(err)) return false;
  std::vector<DbCell*> cells = allCells(err);
  std::set<Key> keys;
  for (int64_t id : ids) {
    for (DbCell* c : cells) {
      sqlite3_stmt* q = nullptr;
      sqlite3_prepare_v2(c->db, "UPDATE sources SET date=? WHERE id=?", -1, &q, nullptr);
      sqlite3_bind_text(q, 1, date.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_int64(q, 2, id);
      if (!c->begin(err)) { sqlite3_finalize(q); return false; }
      sqlite3_step(q);
      sqlite3_finalize(q);
    }
    for (auto& d : sources_)
      if (d.id == id) d.date = date;
    if (prio == DbPriority::ResolutionDate || prio == DbPriority::Newest) SourceKeys(cells, id, keys);
  }
  if (!keys.empty() && !remergeSet(keys, prio, err, progress, nullptr)) return false;
  return commitAll(err);
}

bool BathyDb::setRanks(const std::vector<int64_t>& order, DbPriority prio, std::string& err,
                       const DbProgress& progress) {
  auto cells = allCells(err);
  for (size_t r = 0; r < order.size(); ++r) {
    for (auto& s : sources_)
      if (s.id == order[r]) s.rank = (int)r;
    for (DbCell* c : cells) {
      if (!c->begin(err)) return false;
      char sql[128];
      std::snprintf(sql, sizeof sql, "UPDATE sources SET rank=%d WHERE id=%lld;", (int)r, (long long)order[r]);
      if (!c->exec(sql, err)) return false;
    }
  }
  std::sort(sources_.begin(), sources_.end(),
            [](const DbSource& a, const DbSource& b) { return a.rank < b.rank; });
  if (!commitAll(err)) return false;
  return prio == DbPriority::Manual ? remergeAll(prio, err, progress) : true;
}

bool BathyDb::remergeAll(DbPriority prio, std::string& err, const DbProgress& progress,
                         const std::atomic<bool>* cancel) {
  if (!flushWrites(err)) return false;
  std::set<Key> keys;
  for (DbCell* c : allCells(err))
    for (const char* sql : {"SELECT DISTINCT z,x,y FROM src_tiles", "SELECT z,x,y FROM merged"}) {
      sqlite3_stmt* q = nullptr;
      sqlite3_prepare_v2(c->db, sql, -1, &q, nullptr);
      while (sqlite3_step(q) == SQLITE_ROW)
        keys.insert(Key(sqlite3_column_int(q, 0), sqlite3_column_int(q, 1), sqlite3_column_int(q, 2)));
      sqlite3_finalize(q);
    }
  if (!remergeSet(keys, prio, err, progress, cancel)) return false;
  return commitAll(err);
}

// ------------------------------------------------------------- lecture
int BathyDb::maxMergedLevel(double lonMin, double lonMax, double latMin, double latMax) {
  std::string err;
  if (pendingMerged_) flushWrites(flushErr_);
  int best = 0;
  for (DbCell* c : allCells(err)) {
    // fichiers voisins de l'emprise seulement (les tuiles grossières, rangées
    // au fichier de leur centre, peuvent déborder : marge de 1°)
    const std::string n = fs::u8path(c->path).filename().u8string();
    double lon0, lat0;
    bool lg;
    if (ParseCellFileName(n, lon0, lat0, lg, ext())) {
      const double d = lg ? 1.0 : cellDeg_;
      if (lat0 > latMax + 1 || lat0 + d < latMin - 1 || lon0 > lonMax + 1 || lon0 + d < lonMin - 1) continue;
    }
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(c->db, "SELECT MAX(z) FROM merged", -1, &q, nullptr);
    if (sqlite3_step(q) == SQLITE_ROW) best = std::max(best, sqlite3_column_int(q, 0));
    sqlite3_finalize(q);
  }
  return best;
}

double ViewQuad::area() const {
  double a = 0;
  for (int k = 0; k < 4; ++k) {
    const int n = (k + 1) & 3;
    a += x[k] * y[n] - x[n] * y[k];
  }
  return 0.5 * std::fabs(a);
}

bool ViewQuad::contains(double px, double py) const {
  int pos = 0, neg = 0;
  for (int k = 0; k < 4; ++k) {
    const int n = (k + 1) & 3;
    const double c = (x[n] - x[k]) * (py - y[k]) - (y[n] - y[k]) * (px - x[k]);
    if (c > 0) ++pos;
    else if (c < 0) ++neg;
  }
  return !(pos && neg);
}

bool ViewQuad::row(double py, double& x0, double& x1) const {
  x0 = 1e300; x1 = -1e300;
  for (int k = 0; k < 4; ++k) {
    const int n = (k + 1) & 3;
    const double ya = y[k], yb = y[n];
    if ((py < ya && py < yb) || (py > ya && py > yb)) continue;
    if (ya == yb) { x0 = std::min({x0, x[k], x[n]}); x1 = std::max({x1, x[k], x[n]}); continue; }
    const double xi = x[k] + (x[n] - x[k]) * (py - ya) / (yb - ya);
    x0 = std::min(x0, xi); x1 = std::max(x1, xi);
  }
  return x0 <= x1;
}

bool BathyDb::buildView(double lonMin, double lonMax, double latMin, double latMax, int z,
                        size_t maxCells, PointCloud& out, double& dlon, double& dlat, int& usedLevel,
                        std::string& err, const std::atomic<bool>* cancel,
                        std::vector<int64_t>* srcIds, std::vector<uint8_t>* interp,
                        bool skipInterp, Datum display, int* originMask, const ViewQuad* quad) {
  out.clear();
  if (originMask) *originMask = 0;
  if (srcIds) srcIds->clear();
  if (interp) interp->clear();
  const int zmax = maxMergedLevel(lonMin, lonMax, latMin, latMax);
  if (zmax < kDbMinLevel) { err = pd::tr("Base vide dans cette zone"); return false; }
  int zz = std::max(kDbMinLevel, std::min(z, zmax));
  const double midLat = 0.5 * (latMin + latMax);
  const double cosL = std::max(0.05, std::cos(midLat * M_PI / 180.0));
  for (;;) {
    dlon = 360.0 / std::ldexp((double)kTileSize, zz);
    dlat = dlon * cosL;
    // pixels carrés en (lon, y Mercator) : aire du quadrilatère / dlon²
    const double cells = quad ? quad->area() / (dlon * dlon)
                              : (lonMax - lonMin) / dlon * (latMax - latMin) / dlat;
    if (cells <= (double)maxCells || zz == kDbMinLevel) break;
    --zz;
  }
  usedLevel = zz;
  double latAnchor = 0;
  {  // vue très large : cellules plus grandes que les pixels du niveau le plus grossier
    const double cells = quad ? quad->area() / (dlon * dlon)
                              : (lonMax - lonMin) / dlon * (latMax - latMin) / dlat;
    if (cells > (double)maxCells) {
      const double f = std::ceil(std::sqrt(cells / (double)maxCells));
      dlon *= f;
      dlat *= f;
    }
  }
  // Cellules alignées sur les pixels de la base (pas de saut d'une vue à
  // l'autre) : colonnes = colonnes de pixels du niveau zz ; lignes calées sur
  // la rangée de pixels Mercator du centre de la vue, avec la hauteur exacte de
  // cette rangée. Sinon toute la vue était décalée en latitude d'une même
  // fraction de cellule (jusqu'à une demi-cellule : sondes et couleurs à côté
  // de la route quand la vue est au pas des données).
  {
    const double pix = 360.0 / std::ldexp((double)kTileSize, zz);
    const double f = dlon / pix;  // 1, ou plus pour une vue très large
    double gxm, gym, lonT, latT, latB;
    LonLatToPixel(zz, 0.0, midLat, gxm, gym);
    PixelToLonLat(zz, 0.0, std::floor(gym), lonT, latT);
    PixelToLonLat(zz, 0.0, std::floor(gym) + 1.0, lonT, latB);
    dlat = (latT - latB) * f;
    latAnchor = latT;
  }
  const double lon0 = std::floor(lonMin / dlon) * dlon;
  const double lat1 = latAnchor + std::ceil((latMax - latAnchor) / dlat) * dlat;
  const int nx = (int)std::ceil((lonMax - lon0) / dlon), ny = (int)std::ceil((lat1 - latMin) / dlat);
  std::vector<long long> gxs(nx), gys(ny);
  for (int i = 0; i < nx; ++i) {
    double gx, gy;
    LonLatToPixel(zz, lon0 + (i + 0.5) * dlon, midLat, gx, gy);
    gxs[i] = (long long)std::floor(gx);
  }
  for (int j = 0; j < ny; ++j) {
    double gx, gy;
    LonLatToPixel(zz, lon0, lat1 - (j + 0.5) * dlat, gx, gy);
    gys[j] = (long long)std::floor(gy);
  }
  // tuiles fusionnées ; là où le niveau demandé n'existe pas (zone couverte
  // seulement par des sources plus grossières), on remonte la pyramide
  std::map<std::tuple<int, long long, long long>, DepthTile> tiles;
  auto tileOf = [&](int L, long long tx, long long ty) -> const DepthTile* {
    const auto key = std::make_tuple(L, tx, ty);
    auto it = tiles.find(key);
    if (it == tiles.end()) {
      DepthTile t;
      if (!readMerged(L, (int)tx, (int)ty, t)) t = DepthTile();
      it = tiles.emplace(key, std::move(t)).first;
    }
    return it->second.allocated() ? &it->second : nullptr;
  };
  // Niveau propre de chaque source (celui de ses sondes et de sa surface
  // interpolée) : au-dessus, ses pixels ne sont que des agrégats de pyramide.
  std::unordered_map<int64_t, int> srcLevel, srcDatum;
  for (const DbSource& m : sources_) { srcLevel[m.id] = m.level; srcDatum[m.id] = m.datum; }
  // Référence d'affichage : profondeur = valeur rangée (sous le NM) − S
  const bool shift = kind_ == DbKind::Depth && DatumHasSurface(display);
  std::map<int64_t, std::pair<double, double>> norm;  // imagerie : source -> (vlo, 1 / (vhi - vlo))
  if (kind_ == DbKind::Imagery)
    for (const DbSource& s : sources_)
      if (s.vhi > s.vlo) norm[s.id] = {s.vlo, 1.0 / (s.vhi - s.vlo)};
  std::set<int64_t> classSrc;  // sources de classes de fond
  if (kind_ == DbKind::Imagery)
    for (const DbSource& s : sources_)
      if (IsClassesSource(s)) classSrc.insert(s.id);
  DatumSampler dS(datum_, display);
  // Valeur d'un pixel : celle du niveau de la vue ; sinon (tuile absente ou
  // pixel vide) celle d'une source plus grossière, à son propre niveau ou
  // répétée à un niveau intermédiaire. On ne remonte jamais aux agrégats d'une source plus fine : la
  // surface d'une source et son emprise sont les mêmes à toutes les échelles.
  auto pixel = [&](long long gx, long long gy, int32_t& v, int64_t& src, bool& ip, bool& fill) -> bool {
    for (int d = 0; zz - d >= kDbMinLevel && d <= 10; ++d) {
      const long long px = gx >> d, py = gy >> d;
      const DepthTile* t = tileOf(zz - d, px >> 8, py >> 8);
      if (!t) continue;
      const int k = (int)((py & 255) * 256 + (px & 255));
      if (t->v[k] == DepthTile::kEmpty) continue;
      const int64_t s = t->sourceAt(k);
      if (d > 0) {
        auto it = srcLevel.find(s);
        // agrégat d'une source plus fine ; une source plus grossière que ce niveau y est répétée telle quelle : la prendre ici,
        // car à son propre niveau la source plus fine voisine peut l'emporter (sinon : trous au bord du levé fin)
        if (it == srcLevel.end() || it->second > zz - d) continue;
      }
      v = t->v[k];
      src = s;
      ip = t->isInterp(k);
      fill = t->isFill(k);
      return true;
    }
    return false;
  };
  out.reserve((size_t)nx * ny / 4);
  for (int j = 0; j < ny; ++j) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    const double lat = lat1 - (j + 0.5) * dlat;
    int i0 = 0, i1 = nx - 1;
    if (quad) {  // colonnes de cette ligne dans l'écran (tourné)
      double xa, xb;
      if (!quad->row(std::log(std::tan(M_PI / 4 + lat * M_PI / 360.0)) * 180.0 / M_PI, xa, xb)) continue;
      i0 = std::max(0, (int)std::floor((xa - lon0) / dlon - 0.5));
      i1 = std::min(nx - 1, (int)std::ceil((xb - lon0) / dlon - 0.5));
    }
    for (int i = i0; i <= i1; ++i) {
      int32_t v;
      int64_t src;
      bool ip = false, fill = false;
      const double lon = lon0 + (i + 0.5) * dlon;
      if (hiddenAt(lon, lat)) continue;  // fichier .pdb masqué
      if (!pixel(gxs[i], gys[j], v, src, ip, fill)) continue;
      if (ip && skipInterp) continue;    // zones interpolées masquées
      if (shift) {
        auto it = srcDatum.find(src);
        const int sd = it == srcDatum.end() ? (int)Datum::Msl : it->second;
        if (sd != (int)Datum::Legacy && sd != (int)Datum::Free) {
          int o = 0;
          const double S = dS.at(lon, lat, &o);
          if (std::isnan(S)) o = kOrigNone;
          else v = (int32_t)(v - std::llround(S * 1000.0));
          if (originMask) *originMask |= o;
        }
      }
      if (kind_ == DbKind::Imagery) {  // valeur ramenée à 0 – 1 (étirement de sa source)
        auto it = norm.find(src);
        const float f = it == norm.end() ? v / 1000.f : (float)((v / 1000.0 - it->second.first) * it->second.second);
        out.add(lon, lat, classSrc.count(src) ? ClassViewValue(v / 1000) : std::max(-4.f, std::min(5.f, f)));
      } else {
        out.add(lon, lat, v / 1000.f);
      }
      if (srcIds) srcIds->push_back(src);
      if (interp) interp->push_back(ip ? 1 : fill ? 2 : 0);  // 2 : comblé entre les nœuds d'une grille
    }
    if (tiles.size() > 600) tiles.clear();  // mémoire bornée (vues très larges)
  }
  if (out.empty()) { err = pd::tr("Aucune donnée de la base dans cette zone"); return false; }
  out.computeBounds();
  return true;
}

bool BathyDb::readDisplayed(int z, int x, int y, DepthTile& t, TileCache& parents) {
  DepthTile m;
  const bool have = readMerged(z, x, y, m) && m.allocated();
  t.reset();
  t.src.assign((size_t)DepthTile::kN, 0);
  std::map<int64_t, int> slot;
  const auto put = [&](int k, const DepthTile& from, int q) {
    const int64_t id = from.sourceAt(q);
    auto it = slot.find(id);
    if (it == slot.end()) {
      if (t.srcIds.size() >= 255) return;
      it = slot.emplace(id, (int)t.srcIds.size()).first;
      t.srcIds.push_back(id);
    }
    t.v[(size_t)k] = from.v[(size_t)q];
    t.src[(size_t)k] = (uint8_t)it->second;
    if (const uint8_t f = from.flags(q)) t.setFlags(k, f);
  };
  std::vector<int> empty;
  for (int k = 0; k < DepthTile::kN; ++k) {
    if (have && m.v[(size_t)k] != DepthTile::kEmpty) put(k, m, k);
    else empty.push_back(k);
  }
  for (int d = 1; z - d >= kDbMinLevel && !empty.empty(); ++d) {
    const auto key = std::make_tuple(z - d, x >> d, y >> d);
    auto it = parents.find(key);
    if (it == parents.end()) {
      if (parents.size() >= 48) parents.clear();  // mémoire bornée
      DepthTile p;
      if (!readMerged(z - d, x >> d, y >> d, p)) p = DepthTile();
      it = parents.emplace(key, std::move(p)).first;
    }
    const DepthTile& p = it->second;
    if (!p.allocated()) continue;
    std::set<int64_t> own;  // sources à leur niveau propre ou répétées ; les plus fines n'y sont que des agrégats
    for (const DbSource& s : sources_)
      if (s.level <= z - d) own.insert(s.id);
    if (own.empty()) continue;
    size_t n = 0;
    for (const int k : empty) {
      const long long gx = x * 256LL + (k & 255), gy = y * 256LL + (k >> 8);
      const int q = (int)(((gy >> d) & 255) * 256 + ((gx >> d) & 255));
      if (p.v[(size_t)q] != DepthTile::kEmpty && own.count(p.sourceAt(q))) put(k, p, q);
      else empty[n++] = k;
    }
    empty.resize(n);
  }
  if (!hidden_.empty())
    for (int k = 0; k < DepthTile::kN; ++k) {
      if (t.v[(size_t)k] == DepthTile::kEmpty) continue;
      double lon, lat;
      PixelToLonLat(z, x * 256.0 + (k & 255) + 0.5, y * 256.0 + (k >> 8) + 0.5, lon, lat);
      if (hiddenAt(lon, lat)) t.v[(size_t)k] = DepthTile::kEmpty;
    }
  return !t.srcIds.empty();
}

int64_t BathyDb::sourceAt(double lon, double lat, int z) {
  if (hiddenAt(lon, lat)) return 0;
  for (int zz = z; zz >= kDbMinLevel; --zz) {
    double gx, gy;
    LonLatToPixel(zz, lon, lat, gx, gy);
    const long long ix = (long long)std::floor(gx), iy = (long long)std::floor(gy);
    DepthTile t;
    if (!readMerged(zz, (int)(ix >> 8), (int)(iy >> 8), t)) continue;  // niveau absent ici
    const int k = (int)((iy & 255) * 256 + (ix & 255));
    return t.v[k] == DepthTile::kEmpty ? 0 : t.sourceAt(k);
  }
  return 0;
}

}  // namespace pd
