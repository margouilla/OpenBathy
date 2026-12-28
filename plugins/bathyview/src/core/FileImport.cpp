// OpenBathy - BathyView : import d'un fichier dans la base, mémoire bornée (tâche T17)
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

#include "FileImport.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <new>
#include <vector>

#include "GeoTiff.h"
#include "Lang.h"
#include "SoundingEdits.h"
#include "SpikeFilter.h"
#include "SurveyShape.h"
#include "Tracks.h"
#include "Triangulate.h"
#include "WaterLevel.h"
#include "bathycore/util/FileOpen.h"

namespace pd {

namespace {

std::string LowerExt(const std::string& path) {
  std::string e = bathycore::util::U8Path(path).extension().u8string();
  std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  return e;
}

// Lecture entière suivie de l'import : nuage (12 o par sonde, marge de croissance et hauteurs d'eau) et tuiles du
// niveau natif gardées en mémoire (~180 Mo au plus, BathyDb::importCloudImpl)
constexpr double kWholeBytesPerPoint = 16.0;
constexpr uint64_t kWholeFixedBytes = 200ull << 20;
constexpr size_t kSampleBytes = 1u << 20;  // début du fichier lu pour mesurer les octets par sonde

// Octets du fichier par sonde, mesurés sur le premier Mio : par ligne (texte), par valeur (ESRI ASCII, après
// l'entête). 0 si illisible.
double MeasureBytesPerPoint(const std::string& path, bool asc) {
  std::FILE* f = bathycore::util::OpenUtf8(path, "rb");
  if (!f) return 0;
  std::vector<char> b(kSampleBytes);
  const size_t n = std::fread(b.data(), 1, b.size(), f);
  std::fclose(f);
  if (!n) return 0;
  size_t start = 0, end = n;
  if (n == b.size())  // dernière ligne coupée : écartée
    while (end > 0 && b[end - 1] != '\n') --end;
  if (end == 0) return (double)n;  // une seule ligne plus longue que l'échantillon
  if (asc) {  // entête : lignes commençant par une lettre
    while (start < end && std::isalpha((unsigned char)b[start])) {
      while (start < end && b[start] != '\n') ++start;
      ++start;
    }
    size_t tokens = 0;
    bool in = false;
    for (size_t i = start; i < end; ++i) {
      const bool sep = b[i] == ' ' || b[i] == '\t' || b[i] == '\r' || b[i] == '\n' || b[i] == ',';
      if (!sep && !in) ++tokens;
      in = !sep;
    }
    return tokens ? (double)(end - start) / (double)tokens : 0;
  }
  const size_t lines = (size_t)std::count(b.begin(), b.begin() + (std::ptrdiff_t)end, '\n');
  return lines ? (double)end / (double)lines : 0;
}

}  // namespace

bool ImportStreamed(const LayerParams& p, uint64_t fileBytes, const ImportReadLimits& lim) {
  return BathyLayer::IsStreamable(p) && fileBytes > lim.streamBytes;
}

LoadEstimate EstimateLoad(const LayerParams& p, const ImportReadLimits& lim) {
  LoadEstimate e;
  const int64_t size = bathycore::util::FileSize(p.path);
  if (size < 0) return e;
  e.fileBytes = (uint64_t)size;
  e.streamed = ImportStreamed(p, e.fileBytes, lim);
  const std::string ext = LowerExt(p.path);
  if (IsGeoTiffFile(p.path)) {  // pixels de l'entête (image compressée : la taille ne dit rien)
    GeoTiff t;
    std::string err;
    if (!t.open(p.path, err)) return e;
    e.points = (uint64_t)t.info().width * (uint64_t)t.info().height;
    e.bytesPerPoint = e.points ? (double)e.fileBytes / (double)e.points : 0;
  } else if (ext == ".sl2" || ext == ".sl3" || ext == ".hbj" || ext == ".bag" || ext == ".nc" ||
             ext == ".grd" || ext == ".pdpc" || (ext != ".gpx" && IsTrackFile(p.path))) {
    return e;  // binaires : une sonde par enregistrement de taille variable, pas d'estimation
  } else {     // texte : octets par ligne (par valeur pour l'ESRI ASCII)
    e.bytesPerPoint = MeasureBytesPerPoint(p.path, ext == ".asc");
    if (e.bytesPerPoint <= 0) return e;
    e.points = (uint64_t)((double)e.fileBytes / e.bytesPerPoint) + 1;
  }
  e.known = true;
  e.memBytes = (uint64_t)((double)e.points * kWholeBytesPerPoint) + kWholeFixedBytes;
  return e;
}

uint64_t WholeLoadLimitBytes() {
  // 32 bits : 2 Go d'adresses pour OpenCPN, ses cartes et les plugins ; un bloc contigu de plus de quelques
  // centaines de Mo manque souvent. 64 bits : limite de prudence.
  return sizeof(void*) == 4 ? (600ull << 20) : (4ull << 30);
}

std::string FormatBytes(uint64_t b) {
  char s[64];
  if (b >= (1ull << 30)) std::snprintf(s, sizeof s, tr("%.2f Go"), (double)b / (double)(1ull << 30));
  else std::snprintf(s, sizeof s, tr("%.0f Mo"), std::max(1.0, (double)b / (double)(1ull << 20)));
  return s;
}

std::string WholeLoadLine(const std::string& name, const LoadEstimate& e) {
  char s[512];
  std::snprintf(s, sizeof s,
                tr("%s : %s, environ %.1f millions de sondes, environ %s de mémoire pour le lire en entier "
                   "(limite %s)"),
                name.c_str(), FormatBytes(e.fileBytes).c_str(), (double)e.points / 1e6, FormatBytes(e.memBytes).c_str(),
                FormatBytes(WholeLoadLimitBytes()).c_str());
  return s;
}

bool ImportFileToDb(BathyDb& db, LayerParams p, const std::string& group, DbPriority prio,
                    const ImportReadLimits& lim, const std::function<void(const std::string&)>& step,
                    const DbProgress& sub, const std::atomic<bool>* cancel, FileImportResult& r, std::string& err) {
  r = FileImportResult();
  p.cloudOnly = true;
  p.stop = cancel;
  // fauchée 3D : les sondes voisines du fichier sont en travers, l'essai le long de la route n'a pas de sens
  if (p.load.swath && IsTrackFile(p.path) && HasSwath3D(p.path)) p.spike.along = false;
  const std::string name = bathycore::util::U8Path(p.path).filename().u8string();
  try {
    if (step) step(tr(" : lecture"));
    // très gros fichier texte : lecture et import par blocs (mémoire bornée)
    const int64_t fsize = bathycore::util::FileSize(p.path);
    const bool streamed = fsize >= 0 && ImportStreamed(p, (uint64_t)fsize, lim);
    r.streamed = streamed;
    BathyLayer L(p);
    PointCloud sample;  // premier bloc (analyse du levé) en lecture par blocs
    if (streamed) {
      std::string se;
      const bool sok = L.streamXYZ(lim.blockN, [&](PointCloud& b) {
        sample = b;
        return false;  // premier bloc seulement
      }, se);
      if (cancel && *cancel) { err = "Annulé"; return false; }
      if (!sok || sample.empty()) {
        err = se.empty() ? std::string(tr("lecture impossible")) : se;
        return false;
      }
    } else {
      L.loadSync();
      if (cancel && *cancel) { err = "Annulé"; return false; }
      if (L.state() != BathyLayer::Ready || L.cloud.empty()) {
        err = L.error().empty() ? std::string(tr("lecture impossible")) : L.error();
        return false;
      }
    }
    const PointCloud& cloud = streamed ? sample : L.cloud;
    // nature du levé (grille / nuage), résolution et distance D
    if (step) step(tr(" : analyse du levé"));
    // trace : toujours un nuage de sondes, sauf « grille » choisie ; ses positions arrondies (au mètre chez Lowrance)
    // ressemblent à un réseau régulier
    const int nature = p.nature == 0 && IsTrackFile(p.path) ? 2 : p.nature;
    const SurveyShape shape = AnalyzeSurvey(cloud, (Instrument)p.instrument, nature);
    const bool gridded = shape.isGrid();
    DbSource m;
    m.name = name;
    m.path = p.path;
    m.info = shape.describe();
    m.info += cloud.posInfo;  // traces : décalage sonde / antenne
    if (p.interpD > 0 && !gridded && p.interpolate) m.info += tr(" ; D imposée");
    m.interpD = (!gridded && p.interpolate) ? (p.interpD > 0 ? p.interpD : shape.maxEdge) : 0;
    // méthode : automatique = voisin naturel pour un levé en lignes (pas de
    // traînées de longs triangles entre les lignes), sinon TIN
    m.interpMethod = p.interpMethod > 0 ? p.interpMethod - 1
                                        : (int)(shape.lines ? InterpMethod::NaturalNeighbour : InterpMethod::Tin);
    // pas de la surface : celui de l'analyse (D automatique), jamais
    // déduit d'une distance max imposée (une grande D rendait la
    // surface grossière) ; la base garde au moins D / 128 (coût borné)
    m.res = m.interpD <= 0 ? shape.storeRes : shape.interpRes;
    if (gridded) { m.gridStepX = shape.dx; m.gridStepY = shape.dy; }
    if (p.storeRes > 0) m.res = p.storeRes;  // résolution imposée à l'import
    // date du levé : imposée, sinon première date de la colonne
    // date du fichier, sinon nom du fichier ou date du fichier
    m.date = p.surveyDate;
    // (dates avant 1970 comprises : pas de gmtime, NULL sous Windows)
    if (m.date.empty() && cloud.tMin != 0) m.date = FormatTime(cloud.tMin).substr(0, 10);
    if (m.date.empty()) m.date = GuessSurveyDate(p.path);
    m.params = p.importPrefs;
    if (p.load.antAuto) {  // décalage sonde / antenne estimé sur ce fichier
      char b[160];
      std::snprintf(b, sizeof b, "antEstOk=%d\nantEstFwd=%.9g\nantEstStbd=%.9g\n", cloud.antEstOk ? 1 : 0,
                    cloud.antEstFwd, cloud.antEstStbd);
      if (!m.params.empty() && m.params.back() != '\n') m.params += '\n';
      m.params += b;
      r.antSet = true;
      r.antOk = cloud.antEstOk;
      r.antFwd = cloud.antEstFwd;
      r.antStbd = cloud.antEstStbd;
    }
    r.crsUsed = L.crsUsed();
    m.crs = L.crsUsed().empty() ? "WGS84" : L.crsUsed();
    m.datum = p.datum;
    m.vref = p.vref.active() ? (p.vref.label.empty() ? "converti" : p.vref.label) : DatumName((Datum)p.datum);
    m.group = !p.group.empty() ? p.group : (group.empty() ? GuessSourceGroup(p.path) : group);
    if (!p.sourceName.empty()) m.name = p.sourceName;  // journal de HydroBridge (T07b)
    if (!p.sourceInfo.empty()) m.info = p.sourceInfo + " ; " + m.info;
    if (!p.sourceParams.empty()) {
      if (!m.params.empty() && m.params.back() != '\n') m.params += '\n';
      m.params += p.sourceParams;
    }
    if (p.tideMiss) *p.tideMiss += cloud.waterMiss;
    // éditions manuelles de la base visant cette source (surcouche, T20) : réappliquées à chaque import
    SoundingEditSet editSet;
    std::string ee;
    if (!editSet.load(db.folder(), ee)) { err = ee; return false; }
    const std::vector<SoundingEdit> edits = editSet.forSource(m.name);
    // filtre des sondes aberrantes : nuages seulement (une grille n'est pas levée le long de routes)
    const bool filter = p.spike.on && !gridded && (p.spike.along || p.spike.cross);
    const double midLat = 0.5 * (cloud.latMin + cloud.latMax);
    std::unique_ptr<SpikeFilter> sf;
    if (filter) {
      // latitude arrondie au degré : mêmes distances en lecture entière et par blocs (premier bloc)
      sf = std::make_unique<SpikeFilter>(p.spike, std::round(midLat), shape.nn50, shape.gap95);
      m.info += tr(" ; filtre des sondes aberrantes : ") + sf->describe();
    }
    if (streamed) {
      sample = PointCloud();  // libéré avant la lecture complète
      if (sf && p.spike.cross) {  // surface entre routes : une lecture de plus du fichier
        if (step) step(tr(" : recherche des sondes aberrantes"));
        std::string se;
        BathyLayer L3(p);
        L3.streamXYZ(lim.blockN, [&](PointCloud& b) {
          sf->survey(b);
          return !(cancel && *cancel);
        }, se);
        if (cancel && *cancel) { err = "Annulé"; return false; }
        if (!se.empty()) { err = se; return false; }
        sf->endSurvey();
      }
      BathyDb::CloudFeed feed = [&](const BathyDb::CloudSink& sink, std::string& fe) {
        BathyLayer L2(p);
        if (!sf) return L2.streamXYZ(lim.blockN, [&](PointCloud& b) { return sink(b, L2.progress()); }, fe);
        PointCloud out;  // sondes décidées par le filtre (retard d'une demi-fenêtre), avec leur drapeau
        bool more = true;
        const bool ok = L2.streamXYZ(lim.blockN, [&](PointCloud& b) {
          out = PointCloud();
          sf->classify(b, out);
          more = out.empty() || sink(out, L2.progress());
          return more;
        }, fe);
        if (!ok || !more) return ok;
        out = PointCloud();
        sf->endClassify(out);
        if (!out.empty()) sink(out, 1.f);  // erreur : rendue par `err` de l'import
        return true;
      };
      return db.importCloudStream(feed, midLat, m, gridded, prio, err, sub, cancel, &r.newId, &edits);
    }
    if (sf) {
      if (step) step(tr(" : recherche des sondes aberrantes"));
      sf->run(L.cloud);
    }
    return db.importCloud(L.cloud, m, gridded, prio, err, sub, cancel, &r.newId, &edits);
  } catch (const std::bad_alloc&) {  // analyse du levé (rien n'est encore écrit ; la base annule elle-même)
    err = MemImportMessage();
    return false;
  }
}

}  // namespace pd
