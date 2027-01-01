// OpenBathy - BathyView : lecture et export d'un levé de la base (T22, A-VALIDER Q83)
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

// Un levé (une source de la base) relu à son niveau natif, tuile par tuile, dans la référence verticale demandée :
//   - valeurs rangées sous le niveau moyen (profondeur_NM = profondeur_origine + S_origine, voir Datum.h) ;
//   - référence du levé : S_origine est retirée, y compris l'écart nul des zones « non défini » : toujours possible ;
//   - autre référence : le lien doit être connu à chaque case, pour les deux références ; sinon refus.
// SurveyReader ne connaît pas le format de sortie ; ExportSurveyGeoTiff l'écrit en GeoTIFF (Web Mercator, réels de
// 32 bits, une tuile en mémoire à la fois), ExportSurveyXyz en texte, un point par case (T23, A-VALIDER Q84). Le fichier ne contient jamais de chemin ni de réglage d'import.
#pragma once
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "BathyDb.h"

namespace pd {

enum class SurveyFormat { GeoTiff, Xyz };
enum class SurveyCoords { Wgs84, WebMercator, Utm };  // XYZ seulement ; le GeoTIFF est en Web Mercator

struct SurveyExportOptions {
  int64_t id = 0;
  SurveyFormat format = SurveyFormat::GeoTiff;
  SurveyCoords coords = SurveyCoords::Wgs84;
  bool merged = false;          // surface fusionnée (T24) ; `id` et `ownDatum` sont alors sans effet
  int level = 0;                // surface fusionnée : niveau des cases (kDbMinLevel..kDbMaxLevel)
  bool origin = true;           // surface fusionnée : numéro du levé de chaque case, et liste des levés
  DbPriority priority = DbPriority::ResolutionDate;  // règle en vigueur, écrite dans le fichier
  bool box = false;  // zone seulement : cases dont le centre est dans l'emprise (longitudes à 360° près)
  double lonMin = 0, lonMax = 0, latMin = 0, latMax = 0;
  bool ownDatum = true;         // référence du levé, sinon `datum`
  Datum datum = Datum::Msl;     // Cd, Lat, Ell ou Msl
  bool elevation = true;        // altitudes (fond négatif), sinon profondeurs positives vers le bas
  bool interpolated = false;    // cases interpolées incluses, marquées dans une deuxième bande
  bool personal = false;        // auteur et remarque des fiches (peuvent contenir des données personnelles ; T25)
  std::string national;         // noms des zéros nationaux employés (NationalNames)
  std::string version;          // version de BathyView, écrite dans le fichier
};

struct SurveyExportResult {
  long long cells = 0;          // cases écrites
  long long interpolated = 0;   // cases interpolées de la zone (écrites ou non selon l'option)
  double lo = 0, hi = 0;        // valeurs extrêmes écrites (m, dans le sens choisi)
  int width = 0, height = 0;
  // surface fusionnée
  long long noLink = 0;         // cases laissées vides, sans lien avec la référence demandée
  long long lakes = 0;          // cases laissées vides, lacs
  std::map<int64_t, long long> bySource;  // cases écrites par levé
};

// Référence du levé telle qu'elle peut être exportée (une base ancienne est au zéro des cartes)
Datum SurveyOwnDatum(const DbSource& d);
// Petite liste de références. Pas de std::vector<Datum> : GCC 12 exporte du plugin le code des modèles de la bibliothèque
// standard instanciés sur une énumération, malgré les symboles cachés (essai bathyview_exports)
struct DatumList {
  Datum v[4] = {};
  size_t n = 0;
  void add(Datum d) { if (n < 4) v[n++] = d; }
  bool has(Datum d) const {
    for (size_t i = 0; i < n; i++)
      if (v[i] == d) return true;
    return false;
  }
  size_t size() const { return n; }
  bool empty() const { return n == 0; }
  Datum operator[](size_t i) const { return v[i]; }
};
// Autres références possibles : aucune pour un lac ou une base ancienne non migrée
DatumList SurveyOtherDatums(const DbSource& d);

// Taille annoncée avant l'export, d'après l'emprise de la source : majorant sans compression ; false si la zone ne
// touche pas le levé
bool EstimateSurveyExport(const DbSource& d, const SurveyExportOptions& o, long long& width, long long& height,
                          long long& bytes);

// XYZ : nombre de points et octets, majorants ; false si la zone ne touche pas le levé
bool EstimateSurveyXyz(const DbSource& d, const SurveyExportOptions& o, long long& points, long long& bytes);

// Code EPSG du fuseau UTM WGS84 du milieu du levé (326zz au nord, 327zz au sud) ; 0 si le levé s'étend à plus de 10° du
// méridien central ou hors de 80° S – 84° N : l'UTM n'est alors pas proposé
int SurveyUtmEpsg(const DbSource& d);

// ---- surface fusionnée (T24, A-VALIDER Q85)
// Levés qui peuvent y contribuer : visibles, rattachés à un niveau de la mer (pas les lacs), dans la zone ; numérotés 1, 2…
// dans le fichier, dans cet ordre
std::vector<DbSource> MergedCandidates(const std::vector<DbSource>& all, const SurveyExportOptions& o);
// Emprise commune (bornée à la zone) au niveau demandé, sous la forme d'une source : pour SurveyUtmEpsg
DbSource MergedArea(const std::vector<DbSource>& candidates, const SurveyExportOptions& o);
// Majorants ; `tooBig` : image au-delà de la limite de l'écriture GeoTIFF (XYZ : tuiles à lire). false : aucun levé
bool EstimateMerged(const std::vector<DbSource>& candidates, const SurveyExportOptions& o, long long& width,
                    long long& height, long long& cells, long long& bytes, bool& tooBig);

// Cases à écrire, tuile par tuile, sans rien savoir du format de sortie
class CellReader {
 public:
  virtual ~CellReader() = default;
  using Keys = std::vector<std::pair<int, int>>;
  const Keys& tiles() const { return keys_; }  // (x, y), triées, sans double
  const DbSource& area() const { return src_; }  // le levé, ou l'emprise de la surface fusionnée
  int level() const { return src_.level; }
  // Tuile (x, y) de tiles() : t.v en mm, positive vers le bas, dans la référence demandée ; cases hors de la zone et
  // cases interpolées non demandées vides. Cases laissées de côté comptées dans `r`
  virtual bool read(int x, int y, DepthTile& t, SurveyExportResult& r, std::string& err) = 0;
  // Surfaces employées par les tuiles lues, en anglais (« BathyElli v2.1 (Shom) »…) ; vide : aucune conversion
  std::string surfaces() const;
  bool usesFes() const { return (origins_ & kOrigFes) != 0; }

 protected:
  bool inBox(double lon, double lat) const;
  // z (mm) sous le niveau moyen → référence `to`, pour un levé de référence `own` ; false : lien absent
  bool convert(Datum own, Datum to, double lon, double lat, bool noteModel, int64_t& z);
  DatumSampler* sampler(Datum d);  // nul : pas de surface (niveau moyen, lac)
  BathyDb* db_ = nullptr;
  SurveyExportOptions opt_;
  DbSource src_;
  Keys keys_;

 private:
  std::map<int, std::unique_ptr<DatumSampler>> samplers_;
  int origins_ = 0;
  std::set<std::string> models_;
};

class SurveyReader : public CellReader {
 public:
  // `db` doit rester ouverte ; false et `err` (traduit) sinon
  bool open(BathyDb& db, const SurveyExportOptions& o, std::string& err, const std::atomic<bool>* cancel = nullptr);
  bool read(int x, int y, DepthTile& t, SurveyExportResult& r, std::string& err) override;

 private:
  bool change_ = false;  // autre référence que celle du levé
};

// Surface fusionnée : mêmes cases que la carte (BathyDb::readDisplayed). Case sans lien avec la référence, ou d'un lac : vide
// et comptée
class MergedReader : public CellReader {
 public:
  bool open(BathyDb& db, const SurveyExportOptions& o, std::string& err, const std::atomic<bool>* cancel = nullptr);
  bool read(int x, int y, DepthTile& t, SurveyExportResult& r, std::string& err) override;
  void countLakes(SurveyExportResult& r, const std::atomic<bool>* cancel);  // cases de lac des tuiles jamais lues
  const std::vector<DbSource>& candidates() const { return cand_; }
  const std::string& datumError() const { return datumErr_; }  // surface de référence impossible à calculer

 private:
  std::vector<DbSource> cand_;
  std::map<int64_t, int> datumOf_;
  BathyDb::TileCache parents_;
  std::string datumErr_;
  Keys lakes_;
};

// Description du fichier, en anglais (balise ImageDescription)
std::string SurveyDescription(const DbSource& d, const SurveyExportOptions& o);
// Nom de fichier proposé, sans extension : nom du levé sans son extension ni caractère interdit
std::string SurveyFileName(const DbSource& d);
// Plusieurs levés dans un dossier : même nom, _SIMULATION s'il le faut, « (2) »… pour les noms déjà pris (majuscules et
// minuscules confondues, comme sous Windows et macOS) ; sans extension
std::vector<std::string> SurveyFileNames(const std::vector<DbSource>& sources);

// Échec ou annulation (`err` = « Annulé ») : aucun fichier laissé, un fichier existant reste intact
// Un levé ou la surface fusionnée (o.merged)
bool ExportSurveyGeoTiff(BathyDb& db, const SurveyExportOptions& o, const std::string& path, SurveyExportResult& r,
                         std::string& err, const DbProgress& progress = nullptr,
                         const std::atomic<bool>* cancel = nullptr);
// Texte : lignes « # » (description, nombre annoncé sur la première), puis « x y z » par case, et 0 (mesurée) ou
// 1 (interpolée) si les cases interpolées sont incluses. Point décimal quelle que soit la langue du système
bool ExportSurveyXyz(BathyDb& db, const SurveyExportOptions& o, const std::string& path, SurveyExportResult& r,
                     std::string& err, const DbProgress& progress = nullptr, const std::atomic<bool>* cancel = nullptr);
// Selon o.format
bool ExportSurvey(BathyDb& db, const SurveyExportOptions& o, const std::string& path, SurveyExportResult& r,
                  std::string& err, const DbProgress& progress = nullptr, const std::atomic<bool>* cancel = nullptr);

}  // namespace pd
