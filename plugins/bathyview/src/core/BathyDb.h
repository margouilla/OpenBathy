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

// Base de bathymétrie : les sources importées et leur fusion, dans des
// fichiers SQLite découpés automatiquement par carré de 1° (« PD_N48W005.pdb »),
// rangés dans un même dossier.
//
// Chaque fichier contient :
//   sources    : métadonnées de chaque source (répétées dans chaque fichier touché)
//   src_tiles  : sondes de chaque source, pixel par pixel (plus faible sonde du
//                pixel, valeur exacte), à son niveau natif puis en pyramide
//   contacts   : contacts du sonar latéral (T19e ; fichiers d'imagerie `.pdi` seulement), dans la cellule du point
//   merged     : surface fusionnée (une valeur par pixel, celle de la source
//                prioritaire, et le numéro de cette source), tous niveaux
// Une tuile (z, x, y) est rangée dans le fichier du carré qui contient son centre.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "Contacts.h"
#include "Datum.h"
#include "LandMask.h"
#include "PointCloud.h"
#include "SoundingEdits.h"
#include "SurveyCard.h"
#include "TileCodec.h"

struct sqlite3;

namespace pd {

// Fichier .pdb d'une cellule géographique du dossier de base
struct DbCellInfo {
  std::string name;
  double lonW = 0, latS = 0, deg = 1;  // coin sud-ouest et taille (°)
  long long bytes = 0;
  int sources = 0;
};
constexpr double kDefaultCellDeg = 0.25;  // découpage des nouvelles bases (15')
// ext : « .pdb » (bathymétrie) ou « .pdi » (imagerie, réflectivité du fond)
std::string CellFileName(double lon, double lat, double deg, const char* ext = ".pdb");
bool ParseCellFileName(const std::string& name, double& lonW, double& latS, bool& legacy,
                       const char* ext = ".pdb");

// Nature d'une base : profondeurs (.pdb) ou imagerie (.pdi : réflectivité du
// fond, rétrodiffusion en dB ou niveaux de gris ; valeurs d'origine gardées,
// pyramide par moyenne, pas de référence verticale)
enum class DbKind { Depth, Imagery };

enum class DbPriority { ResolutionDate = 0, Shoalest = 1, Newest = 2, Manual = 3 };

struct DbSource {
  int64_t id = 0;
  std::string name, path, date;  // date AAAA-MM-JJ
  int level = 0;                 // niveau natif
  double res = 0;                // résolution du levé (m)
  int rank = 0;                  // rang manuel (0 = en tête)
  bool visible = true;
  std::string crs, vref;         // système d'origine, référence verticale appliquée
  float zmin = 0, zmax = 0;      // m
  long long count = 0;           // pixels au niveau natif
  double lonMin = 0, lonMax = 0, latMin = 0, latMax = 0;
  std::string imported;          // date d'import
  std::string group;             // classe (Litto3D, PFE…)
  std::string params;            // réglages d'import (relecture avec d'autres paramètres)
  std::string info;              // analyse du levé à l'import (nature, espacement, D)
  // Référence verticale d'origine (Datum) : les valeurs rangées sont sous le
  // niveau moyen (profondeur_NM = profondeur_origine + S_origine), sauf
  // Legacy (base antérieure, au zéro des cartes) et Free (non rattachée)
  int datum = (int)Datum::Cd;
  // Import seulement (non enregistré) : distance maximale d'interpolation D (m)
  // entre les sondes d'un nuage, 0 = pas de surface interpolée ; en retour,
  // nombre de pixels interpolés au niveau natif
  double interpD = 0;
  // Import seulement : pas d'une grille (m, est-ouest et nord-sud), 0 = inconnu ;
  // les pixels vides entre deux nœuds sont comblés par le nœud le plus proche
  double gridStepX = 0, gridStepY = 0;
  int interpMethod = 0;          // InterpMethod : 0 TIN, 1 voisin naturel, 2 IDW
  long long interpCount = 0;
  // Imagerie : unité des valeurs (« dB », « niveau »…) et étirement d'affichage
  // (valeurs ramenées à 0 – 1 entre vlo et vhi, 2 % et 98 % des valeurs à l'import)
  std::string vunit;
  double vlo = 0, vhi = 0;
  // Valeurs techniques de l'import (« clé=valeur » par ligne : pdInterpD, pdInterpMethod, pdMidLat, pdGridded ;
  // T20), pour qu'une édition recalcule la zone touchée comme le ferait un réimport ; vide avant T20
  std::string tech;
  // Sondes rejetées rangées dans la base (table `rejected`, T20), lues avec les sources : par le filtre (le long
  // des routes et entre routes) et par les éditions manuelles
  long long rejectedFilter = 0, rejectedEdit = 0;
  // Fiche d'identité (T25), lue avec les sources ; jamais écrite avec elles : setCards seulement
  SurveyCard card;
};

// Imagerie « classes de fond » (T19i, A-VALIDER Q73) : « kind=classes » dans `params`. Valeurs rangées : n° de classe,
// 255 indéterminé ; jamais moyennées ni interpolées. Dans une vue, l'imagerie ordinaire est bornée à [−4 ; 5] et une
// classe vaut ClassViewValue(n) ; ClassOfViewValue la rend (0 : imagerie ordinaire).
bool IsClassesSource(const DbSource& d);
constexpr float kClassView0 = 6.f, kClassViewStep = 0.2f;
constexpr float ClassViewValue(int n) { return kClassView0 + kClassViewStep * static_cast<float>(n < 1 || n > 6 ? 7 : n); }
constexpr int ClassOfViewValue(float v) {  // 1 à 6, 255
  if (!(v > kClassView0)) return 0;
  const int n = static_cast<int>((v - kClassView0) / kClassViewStep + 0.5f);
  return n < 1 ? 0 : n > 6 ? 255 : n;
}

using DbProgress = std::function<void(float, const std::string&)>;

// Sonde rejetée (filtre des sondes aberrantes ou édition manuelle, T20), rangée à part dans la base (table
// `rejected` des .pdb) : jamais perdue, affichable et rétablie par une édition. `z` : profondeur à la référence
// d'origine de la source (m, positive vers le bas), comme dans le fichier ; `why` : SoundingFlag (SpikeFilter.h).
// Une sonde rejetée par une édition sur une source déjà rangée est la valeur de son pixel (plus faible sonde) au
// centre du pixel.
struct RejectedSounding {
  int64_t src = 0;
  double lon = 0, lat = 0;
  float z = 0;
  uint8_t why = 0;
};

// Bilan d'une édition manuelle appliquée à la base
struct EditResult {
  int sources = 0;            // sources touchées
  long long rejected = 0;     // pixels mesurés rejetés
  long long restored = 0;     // sondes rejetées rétablies
  int gridded = 0;            // sources maillées visées, laissées telles quelles (édition des nuages seulement)
};

class DbCell;  // un fichier SQLite
struct LivePixel;  // LiveGrid.h

// Tuile d'imagerie reçue de HydroBridge (messages `tiles`, T14e) : 256 × 256 niveaux 8 bits au niveau natif de la
// source (ligne j, colonne i : px[j * 256 + i]), 0 = sans donnée
struct ImageryTile {
  int x = 0, y = 0;
  std::vector<uint8_t> px;
};

// Quadrilatère convexe en (lon, y Mercator en degrés), sommets dans l'ordre
struct ViewQuad {
  double x[4], y[4];
  double area() const;                                   // aire (degrés²)
  bool contains(double x, double y) const;               // point intérieur
  bool row(double y, double& x0, double& x1) const;      // segment intérieur à y
};

class BathyDb {
 public:
  BathyDb();
  ~BathyDb();
  BathyDb(const BathyDb&) = delete;
  BathyDb& operator=(const BathyDb&) = delete;

  // Ouvre (ou crée) le dossier de la base et lit la liste des sources
  // `newDeg` : taille des cellules si le dossier ne contient pas encore de base
  bool open(const std::string& folder, std::string& err, double newDeg = 0, DbKind kind = DbKind::Depth);
  DbKind kind() const { return kind_; }
  const char* ext() const { return kind_ == DbKind::Imagery ? ".pdi" : ".pdb"; }
  double cellDeg() const { return cellDeg_; }
  std::vector<DbCellInfo> cellInfo();
  // Fichiers .pdb masqués : leur emprise est exclue de la vue et des sondes
  void setHiddenCells(const std::set<std::string>& names);
  bool hiddenAt(double lon, double lat) const;
  // Redécoupe le dossier en cellules de `deg` degrés (copie des tuiles dans
  // un sous-dossier, puis remplacement des anciens fichiers)
  bool resplit(double deg, std::string& err, const DbProgress& progress = nullptr,
               const std::atomic<bool>* cancel = nullptr);
  const std::string& folder() const { return folder_; }
  const std::vector<DbSource>& sources() const { return sources_; }
  const DbSource* source(int64_t id) const;
  bool reloadSources(std::string& err);
  // Bases créées avant le filtre des valeurs de remplissage (±12 km) : zmin /
  // zmax aberrants, recalculés sur les tuiles natives (long : hors interface)
  bool needsRepair() const;
  bool repairStats(std::string& err);

  // Import d'un nuage déjà converti (lon/lat WGS84, profondeur ZH positive).
  // `gridded` : levé maillé (les trous isolés dus au rééchantillonnage sont comblés).
  // `pc.flag` (facultatif) : verdict du filtre des sondes aberrantes ; `edits` (facultatif) : éditions manuelles de
  // cette source, appliquées après le filtre (SoundingEdits.h). Sondes rejetées rangées à part (table `rejected`),
  // nombre ajouté à l'analyse de la source (meta.info).
  bool importCloud(const PointCloud& pc, DbSource meta, bool gridded, DbPriority prio,
                   std::string& err, const DbProgress& progress = nullptr,
                   const std::atomic<bool>* cancel = nullptr, int64_t* newId = nullptr,
                   const std::vector<SoundingEdit>* edits = nullptr);
  // Import par blocs (très gros fichiers) : `feed` appelle `sink(bloc, part lue
  // 0..1)` pour chaque bloc de sondes converties ; `midLat` : latitude moyenne
  // estimée (niveau de stockage). Tuiles écrites au fil de l'eau.
  using CloudSink = std::function<bool(const PointCloud&, float)>;
  using CloudFeed = std::function<bool(const CloudSink&, std::string&)>;
  bool importCloudStream(const CloudFeed& feed, double midLat, DbSource meta, bool gridded,
                         DbPriority prio, std::string& err, const DbProgress& progress = nullptr,
                         const std::atomic<bool>* cancel = nullptr, int64_t* newId = nullptr,
                         const std::vector<SoundingEdit>* edits = nullptr);
  // ---- sondes rejetées et éditions manuelles (T20)
  // Applique une édition aux sources qu'elle vise (nuages seulement) : rejet = pixels mesurés dont le centre est dans
  // le polygone retirés et rangés comme sondes rejetées ; rétablissement = sondes rejetées dont le centre du pixel
  // est dans le polygone remises (plus faible sonde du pixel). Surface interpolée, pyramide, statistiques et fusion
  // recalculées sur la zone touchée seulement : la source devient celle que donnerait son réimport avec cette
  // édition. L'édition n'est pas enregistrée ici (SoundingEditSet). Échec : rien de gardé.
  bool applyEdit(const SoundingEdit& e, DbPriority prio, std::string& err, const DbProgress& progress = nullptr,
                 const std::atomic<bool>* cancel = nullptr, EditResult* res = nullptr);
  // Sondes rejetées dans une emprise (toutes sources, ou `src` seule si non nul), au plus `maxN`
  bool rejectedIn(double lonMin, double lonMax, double latMin, double latMax, std::vector<RejectedSounding>& out,
                  std::string& err, int64_t src = 0, size_t maxN = 500000);
  long long rejectedCount(int64_t src);
  // Source « Direct » d'une session de HydroBridge (LiveGrid.h) : au premier appel (meta.id == 0) la source est
  // créée (meta.level = niveau de la grille, meta.datum = Cd ou Free) ; les cases `px` (profondeur moyenne à la
  // référence d'origine, m) remplacent ensuite les pixels de ses tuiles natives ; pyramide, statistiques et fusion
  // des seules tuiles touchées. `meta` reçoit la source à jour ; `skipped` : cases hors de la surface de référence.
  bool updateLiveSource(DbSource& meta, const std::vector<LivePixel>& px, DbPriority prio, std::string& err,
                        const std::atomic<bool>* cancel = nullptr, long long* skipped = nullptr);
  // Imagerie reçue de HydroBridge (T14e, base d'imagerie) : au premier appel (meta.id == 0) la source est créée
  // (meta.level, res, gridStepX/Y, vunit, vlo, vhi, emprise des points : ceux de la mosaïque) ; les tuiles `tiles`
  // remplacent ensuite ses tuiles natives (valeur rangée : niveau), trous entre deux nœuds de la grille comblés
  // autour d'elles, statistiques, pyramide et fusion : la source est celle que donnerait l'import du GeoTIFF de la
  // mosaïque (sans fond détecté). `midLat` : latitude du milieu de la mosaïque. Échec : rien de ce passage gardé.
  bool updateLiveImagery(DbSource& meta, double midLat, const std::vector<ImageryTile>& tiles, DbPriority prio,
                         std::string& err, const std::atomic<bool>* cancel = nullptr);
  bool removeSource(int64_t id, DbPriority prio, std::string& err,
                    const DbProgress& progress = nullptr) {
    return removeSources({id}, prio, err, progress);
  }
  bool setVisible(int64_t id, bool visible, DbPriority prio, std::string& err,
                  const DbProgress& progress = nullptr) {
    return setVisible(std::vector<int64_t>{id}, visible, prio, err, progress);
  }
  // Opérations groupées : une seule refusion des tuiles concernées
  bool removeSources(const std::vector<int64_t>& ids, DbPriority prio, std::string& err,
                     const DbProgress& progress = nullptr);
  // ---- fiches des levés (T25, SurveyCard.h ; base de profondeurs seulement). Aucune tuile lue ni écrite
  bool setCards(const std::vector<int64_t>& ids, const SurveyCardChange& ch, std::string& err);
  // Après un import : la source `newId` reçoit la fiche de celles qu'elle remplace (`old`, pas encore retirées) ; les
  // fiches sans source du même fichier sont oubliées (un levé retiré puis réimporté a une fiche vide, Q86 a)
  bool replaceCards(int64_t newId, const std::vector<int64_t>& old, std::string& err);
  // Fichier des fiches et copies des `.pdb` (sans auteur ni remarque) remis d'accord ; n'écrit que ce qui diffère
  bool syncCards(std::string& err);
  // Fichier des fiches illisible ou d'une version inconnue : message ; il n'est alors jamais réécrit
  const std::string& cardsError() const { return cardsErr_; }
  // supprime les fichiers de cellule sans source (après un retrait) ; nombre supprimé
  int pruneEmptyCells();

  // Contacts du sonar latéral (T19e, base d'imagerie) : tous ceux de la base, dans l'ordre de leur heure
  bool contacts(std::vector<DbContact>& out, std::string& err);
  // Messages de HydroBridge appliqués dans leur ordre (ApplyContactUpdate) ; tout ou rien par fichier ; `all`
  // (facultatif) : contacts de la base après l'opération
  bool applyContacts(const std::vector<ContactUpdate>& updates, const ContactChoices& choices, std::string& err,
                     std::vector<DbContact>* all = nullptr);
  bool setVisible(const std::vector<int64_t>& ids, bool visible, DbPriority prio,
                  std::string& err, const DbProgress& progress = nullptr);
  bool setGroup(const std::vector<int64_t>& ids, const std::string& group, std::string& err);
  bool setDates(const std::vector<int64_t>& ids, const std::string& date, DbPriority prio,
                std::string& err, const DbProgress& progress = nullptr);
  // réglages d'import déclarés (sources importées avant leur enregistrement)
  bool setParams(const std::vector<int64_t>& ids, const std::string& params, std::string& err);
  // Nom, chemin, classe, réglages et information d'une source (conversion d'une source du direct, T14e)
  bool setDescription(int64_t id, const std::string& name, const std::string& path, const std::string& group,
                      const std::string& params, const std::string& info, std::string& err);
  // Rangs manuels (ordre de la liste) ; refusionne si la règle est « manuelle »
  bool setRanks(const std::vector<int64_t>& order, DbPriority prio, std::string& err,
                const DbProgress& progress = nullptr);
  // Retire les sondes hors de [zMin, zMax] (m, zéro des cartes local, positif vers le bas) et les
  // valeurs de remplissage des sources, reconstruit leurs pyramides et refusionne
  bool cleanSources(const std::vector<int64_t>& ids, float zMin, float zMax, DbPriority prio,
                    std::string& err, const DbProgress& progress = nullptr,
                    const std::atomic<bool>* cancel = nullptr, long long* removed = nullptr);
  bool remergeAll(DbPriority prio, std::string& err, const DbProgress& progress = nullptr,
                  const std::atomic<bool>* cancel = nullptr);

  // ---- référence verticale (voir Datum.h)
  // Calcul des surfaces manquantes (import, mise à jour, migration)
  void setDatumProvider(DatumProvider* p) { provider_ = p; }
  DatumStore& datumStore() { return datum_; }
  // Sources d'une base antérieure (profondeurs au zéro des cartes) à migrer
  bool needsMigration() const;
  // Surfaces k sur l'emprise : calcule celles qui manquent (fournisseur requis)
  bool ensureDatum(Datum k, double lonMin, double lonMax, double latMin, double latMax,
                   std::string& err, const std::atomic<bool>* cancel = nullptr);
  // Copies des surfaces dans les .pdb (table datum_surf) : les surfaces d'un
  // .pdb absentes de PersonalDepth_datum.sqlite y sont ajoutées (`adopted`),
  // puis chaque .pdb reçoit celles de son emprise (`copied`). Rapide quand
  // rien n'a changé (révision du fichier notée dans chaque .pdb).
  bool syncDatum(std::string& err, int* adopted = nullptr, int* copied = nullptr);
  // Surfaces k sur l'emprise de toutes les sources (référence d'affichage)
  bool ensureDatumForSources(Datum k, std::string& err, const DbProgress& progress = nullptr,
                             const std::atomic<bool>* cancel = nullptr);
  // Migration d'une base antérieure : copie des fichiers dans `backupDir`
  // (vide : pas de copie), surfaces du zéro des cartes, puis profondeurs
  // ramenées au niveau moyen (pyramides et fusion reconstruites)
  bool migrate(const std::string& backupDir, DbPriority prio, std::string& err,
               const DbProgress& progress = nullptr, const std::atomic<bool>* cancel = nullptr);
  // Surfaces recalculées avec les références actuelles (fournisseur) ; les
  // sources concernées sont corrigées de l'écart ; `changed` : sources corrigées
  bool updateDatum(DbPriority prio, std::string& err, const DbProgress& progress = nullptr,
                   const std::atomic<bool>* cancel = nullptr, int* changed = nullptr);

  // ---- masque terre (trait de côte) : pas de surface interpolée sur la terre
  void setLandMask(LandMask* m) { land_ = m; }
  // Import des sources non rattachées (lacs) : le trait de côte sert
  // d'isobathe 0 à l'interpolation (aucune sonde ajoutée)
  void setShoreConstraint(bool on) { shore_ = on; }
  // Retire des sources `ids` les pixels interpolés situés sur la terre
  // (sondes mesurées gardées) ; `removed` : pixels retirés
  bool applyLandMask(const std::vector<int64_t>& ids, DbPriority prio, std::string& err,
                     const DbProgress& progress = nullptr, const std::atomic<bool>* cancel = nullptr,
                     long long* removed = nullptr);

  // Lecture d'une source seule, à son niveau natif (valeurs rangées ; T22, core/SurveyExport.h)
  bool sourceTiles(int64_t id, std::set<std::pair<int, int>>& keys, std::string& err);
  bool readSourceTile(int64_t id, int x, int y, DepthTile& t);  // false : tuile absente ou illisible

  // Lecture de la surface fusionnée (valeurs rangées, sous le niveau moyen)
  bool readMerged(int z, int x, int y, DepthTile& t);
  // Tuile de la surface telle que la carte la montre au niveau z : fusion de ce niveau, puis, dans ses vides, sources plus
  // grossières (même règle que buildView). Fichiers masqués exclus. `parents` : tuiles grossières gardées
  // d'un appel à l'autre. false : rien
  using TileCache = std::map<std::tuple<int, int, int>, DepthTile>;
  bool readDisplayed(int z, int x, int y, DepthTile& t, TileCache& parents);
  int maxMergedLevel(double lonMin, double lonMax, double latMin, double latMax);
  // quad : écran tourné (route ou cap en haut) ; seules les cellules dans ce
  // quadrilatère sont produites et comptées dans maxCells (l'emprise reste
  // le rectangle qui l'englobe) : la rotation ne fait plus baisser le niveau
  // Cellules régulières lon/lat (centres) couvrant l'emprise, au niveau z
  // (ou moins si absent) : profondeurs fusionnées, pour l'affichage
  // interp : cellule interpolée (1) ou mesurée (0) ; skipInterp : cellules
  // interpolées omises (zones interpolées masquées)
  bool buildView(double lonMin, double lonMax, double latMin, double latMax, int z,
                 size_t maxCells, PointCloud& out, double& dlon, double& dlat, int& usedLevel,
                 std::string& err, const std::atomic<bool>* cancel = nullptr,
                 std::vector<int64_t>* srcIds = nullptr, std::vector<uint8_t>* interp = nullptr,
                 bool skipInterp = false, Datum display = Datum::Msl, int* originMask = nullptr,
                 const ViewQuad* quad = nullptr);
  // Source retenue au point (fusion), 0 si aucune
  int64_t sourceAt(double lon, double lat, int z);
  // Annule les écritures pas encore validées (échec ou exception au milieu d'une opération) et relit les sources
  void rollbackAll();

 private:
  bool writeContact(const std::string& uuid, const DbContact* c, std::string& err);  // c nul : retiré
  DbCell* cellFor(int z, int x, int y, bool create, std::string& err);
  DbCell* cellByName(const std::string& name, bool create, std::string& err);
  std::vector<DbCell*> allCells(std::string& err);
  bool readSrc(int64_t id, int z, int x, int y, DepthTile& t);
  bool writeSrc(int64_t id, int z, int x, int y, const DepthTile& t, std::string& err);
  bool remergeTile(int z, int x, int y, DbPriority prio, std::string& err);
  bool remergeSet(const std::set<std::tuple<int, int, int>>& keys, DbPriority prio,
                  std::string& err, const DbProgress& progress, const std::atomic<bool>* cancel);
  void affectedByBox(const DbSource& s, std::set<std::tuple<int, int, int>>& keys);
  bool upsertSource(const DbSource& s, std::string& err);
  bool buildPyramid(int64_t id, int zs, std::set<std::pair<int, int>> child,
                    std::map<std::pair<int, int>, DepthTile>& level, bool keepAll,
                    std::set<std::tuple<int, int, int>>& touched, std::string& err,
                    const std::function<void(float)>& progress,
                    const std::atomic<bool>* cancel = nullptr, bool siblings = false);
  bool commitAll(std::string& err);

  // écritures de tuiles en attente (encodage parallèle par lots)
  struct PendingWrite {
    bool merged;
    int64_t id;
    int z, x, y;
    DepthTile t;
  };
  static constexpr size_t kWriteBatch = 64;
  std::vector<PendingWrite> pending_;
  size_t pendingSrc_ = 0, pendingMerged_ = 0;
  std::string flushErr_;
  bool flushWrites(std::string& err);
  bool writeMerged(int z, int x, int y, DepthTile&& t, std::string& err);
  bool isClasses(int64_t id) const;
  int64_t classesId_ = 0;  // source de classes en cours d'écriture (pas encore dans sources_)
  bool updateLiveImageryImpl(DbSource& meta, double midLat, const std::vector<ImageryTile>& tiles,
                             DbPriority prio, std::string& err, const std::atomic<bool>* cancel);
  // Tuiles natives d'une source (toutes les cellules)
  bool nativeKeys(int64_t id, int zs, std::set<std::pair<int, int>>& keys, std::string& err);
  bool updateLiveImpl(DbSource& meta, const std::vector<LivePixel>& px, DbPriority prio, std::string& err,
                      const std::atomic<bool>* cancel, long long* skipped);
  bool importCloudImpl(const PointCloud* whole, const CloudFeed* feed, double midLat, DbSource meta,
                       bool gridded, DbPriority prio, std::string& err, const DbProgress& progress,
                       const std::atomic<bool>* cancel, int64_t* newId, const std::vector<SoundingEdit>* edits);
  bool interpolateTiles(const DbSource& meta, double midLat, int zl, std::set<std::pair<int, int>>& keys,
                        const std::vector<std::pair<int, int>>* only,
                        const std::function<const DepthTile*(const std::pair<int, int>&)>& get,
                        const std::function<bool(const std::pair<int, int>&, DepthTile&)>& put, float p0, float p1,
                        const DbProgress& progress, const std::atomic<bool>* cancel, long long& nInterp,
                        std::string& err);
  bool applyEditImpl(const SoundingEdit& e, DbPriority prio, std::string& err, const DbProgress& progress,
                     const std::atomic<bool>* cancel, EditResult& res);
  // sondes rejetées rangées dans le fichier de la cellule de chaque point
  bool writeRejected(const std::vector<RejectedSounding>& r, std::string& err);
  bool deleteSrc(int64_t id, int z, int x, int y, std::string& err);
  // Applique `fn` à chaque tuile native des sources `ids` (renvoie false :
  // erreur), puis reconstruit pyramides, statistiques et fusion
  using TileFn = std::function<bool(const DbSource&, int z, int x, int y, DepthTile&, std::string&)>;
  bool transformSources(const std::vector<int64_t>& ids, const TileFn& fn, DbPriority prio,
                        std::string& err, const DbProgress& progress,
                        const std::atomic<bool>* cancel, const std::string& title);
  bool cleanSourcesImpl(const std::vector<int64_t>& ids, float zMin, float zMax, DbPriority prio,
                        std::string& err, const DbProgress& progress,
                        const std::atomic<bool>* cancel, long long* removed);
  void attachCards(const std::vector<DbCell*>& cells);  // fiches → sources_
  bool saveCards(std::string& err);                     // sources_ → fichier des fiches
  SurveyCardMap cards_;       // fichier des fiches, sources absentes de la base comprises
  std::string cardsErr_;
  bool cardsDirty_ = false;   // fiche reprise d'un .pdb ou rattachée par son chemin : fichier à réécrire
  std::string folder_;
  DbKind kind_ = DbKind::Depth;
  double cellDeg_ = kDefaultCellDeg;
  std::set<std::pair<int, int>> hidden_;
  std::vector<DbSource> sources_;
  std::map<std::string, std::unique_ptr<DbCell>> cells_;
  DatumStore datum_;
  DatumProvider* provider_ = nullptr;
  LandMask* land_ = nullptr;
  bool shore_ = false;
  // pixels interpolés de la tuile (z, x, y) situés sur la terre : retirés
  bool maskLand(int z, int x, int y, DepthTile& t, long long& removed, std::string& err);
  // Vote sur les tuiles natives `keys` d'une source : plus de la moitié des
  // sondes mesurées en eau sur la « terre » -> plan d'eau inconnu du trait de
  // côte (landUnknown_), masque non appliqué aux tuiles pauvres en sondes
  bool landVote(int z, const std::vector<std::pair<int, int>>& keys,
                const std::function<const DepthTile*(const std::pair<int, int>&)>& get,
                std::string& err, const std::atomic<bool>* cancel);
  static constexpr long long kLandVoteMin = 16;  // sondes mesurées pour un vote par tuile
  bool landUnknown_ = false;  // fond OSMSHP / GSHHG : plan d'eau inconnu
  bool customWater_ = false;  // traits personnels : les polygones tracent l'eau
  std::map<int64_t, std::pair<bool, bool>> landUnknownOf_;
  // terre de la tuile pour la source en cours (fond, traits personnels, votes)
  bool landTile(int z, int x, int y, const DepthTile* t, std::vector<uint8_t>& land, std::string& err);
};

// Échantillonnage rapide d'une surface S_k (tuiles copiées localement)
class DatumSampler {
 public:
  DatumSampler(DatumStore& st, Datum k) : st_(st), k_(k) {}
  double at(double lon, double lat, int* origin = nullptr);  // m, NaN si absente
  // Vrai lien au point : surface présente et aucun des nœuds voisins « non défini » (écart nul de kOrigNone)
  bool linked(double lon, double lat);
  // modèle de la surface moyenne employée par la tuile du point (Ell ; vide sinon)
  std::string modelAt(double lon, double lat);
 private:
  const DatumStore::Tile& tileAt(double& lon, double lat, double& lonW, double& latS);
  DatumStore& st_;
  Datum k_;
  std::map<std::pair<int, int>, DatumStore::Tile> tiles_;
};

// Résolution d'un nuage (m) ; gridded = levé maillé détecté
double EstimateResolution(const PointCloud& pc, bool& gridded);
// Date du levé : AAAAMMJJ dans le nom du fichier, sinon date du fichier
std::string GuessSurveyDate(const std::string& path);
// date AAAAMMJJ du nom du fichier (« AAAA-MM-JJ »), sinon vide
std::string SurveyDateFromName(const std::string& path);
// Classe proposée : premier mot du nom de fichier qui n'est pas un nombre
// (LITTO3D_FRA_… -> LITTO3D, 20210325-31_PFE-G3_… -> PFE)
std::string GuessSourceGroup(const std::string& path);

}  // namespace pd
