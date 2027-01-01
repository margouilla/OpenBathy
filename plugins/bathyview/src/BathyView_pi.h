// BathyView_pi - personal bathymetry plugin for OpenCPN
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

// BathyView_pi — bathymétrie personnelle dynamique pour OpenCPN
// (équivalent fonctionnel du module PBG de TimeZero)
#pragma once
#include <wx/wx.h>
#include <wx/timer.h>

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

#include "ocpn_plugin.h"
#include "bathycore/c2/Client.h"
#include "core/TideGauge.h"
#include "core/SurveyExport.h"
#include "core/BathyDb.h"
#include "core/BathyLayer.h"
#include "core/ColorRamp.h"
#include "core/BottomLayers.h"
#include "core/HbjCloud.h"
#include "core/LiveGrid.h"
#include "core/TideFES.h"
#include "core/TideField.h"

#ifndef OVERLAY_CHARTS  // absent des en-têtes API 1.18, présent dans les plus récents
#define OVERLAY_CHARTS 256
#endif
#ifndef OVERLAY_OVER_UI
#define OVERLAY_OVER_UI 128
#endif

#define PLUGIN_VERSION_MAJOR 0
#define PLUGIN_VERSION_MINOR 1
#define PLUGIN_VERSION_PATCH 0

class BathyDialog;
class ContactDialog;
class SoundingEditDialog;
class DataDialog;
class TideChartDialog;
class GaugeManager;
class BathyRenderer;

// Réglages d'affichage : tout ceci est appliqué à chaud, sans recalcul des grilles
// Référence verticale choisie à l'import (DisplaySettings::vrefMode)
constexpr int kVrefModes = 9;
inline pd::Datum VrefModeDatum(int m) {
  static const pd::Datum d[kVrefModes] = {pd::Datum::Cd,  pd::Datum::Msl, pd::Datum::Lat, pd::Datum::Ell,
                                          pd::Datum::Cd,  pd::Datum::Cd,  pd::Datum::Cd,  pd::Datum::Free,
                                          pd::Datum::Ell};
  return m >= 0 && m < kVrefModes ? d[m] : pd::Datum::Cd;
}
// ancienne numérotation (0 ZH, 1 IGN69, 2 ellipsoïde, 3 surfaces, 4 grille d'écart)
inline int OldVrefMode(int old) {
  static const int m[5] = {0, 4, 3, 5, 6};
  return old >= 0 && old < 5 ? m[old] : 0;
}
// Référence d'affichage (DisplaySettings::dispDatum)
inline pd::Datum DisplayDatumOf(int d) {
  static const pd::Datum k[4] = {pd::Datum::Cd, pd::Datum::Lat, pd::Datum::Msl, pd::Datum::Ell};
  return d >= 0 && d < 4 ? k[d] : pd::Datum::Cd;
}

constexpr int kTideNone = 3;                // DisplaySettings::tideSource : sans marée (lac, rivière ; A-VALIDER Q79 b)
constexpr double kTideStationFarKm = 30.0;  // station OpenCPN éloignée : signalée, et jamais utilisée pour le direct

struct DisplaySettings {
  pd::ColorRamp ramp = pd::ColorRamp::Preset("TimeZero PBG (bleus)");
  int opacity = 85;           // %
  bool hillshade = true;
  float shadeStrength = 0.6f; // 0..1
  float exaggeration = 3.f;   // nécessite un recalcul de l'ombrage (rapide)
  int shadeSmooth = 1;        // adoucissement du relief (cellules), idem
  bool soundings = true;
  int decimals = 1;
  int spacingPx = 34;         // densité des sondes chiffrées
  int fontSize = 9;
  bool smooth = true;         // profondeur et ombrage interpolés entre cellules
  bool legend = true;         // lecture au curseur
  bool perfLog = false;       // journal des temps d'affichage (opencpn.ini : PerfLog=1)
  bool banner = true;         // bandeau de palette sur la carte
  bool bannerBathy = true, bannerImg = false;  // sections du bandeau (selon les couches affichées)
  bool bannerChart = true;    // ligne isobathes / sondes du bandeau (profondeurs chargées)
  bool interpShow = true;     // zones interpolées de la base affichées
  bool rampDimmed = false;     // palette déjà assombrie (imagerie, ImgSettings) ; jamais enregistré
  bool interpDistinct = true; // … et éclaircies (distinguées des zones mesurées)
  bool rejectedShow = false;  // couche « Sondes rejetées » (T20, A-VALIDER Q64 d) : masquée par défaut
  bool contactsShow = true;       // contacts du sonar latéral (T19e, A-VALIDER Q69 l)
  bool contactsRejected = false;  // … et ceux que l'utilisateur a rejetés
  int bannerPos = 0;          // 0 bas centré, 1 haut centré, 2 bas gauche, 3 libre
  float bannerFx = 0.5f, bannerFy = 0.85f;  // position libre : centre (fraction du canevas)
  bool bannerLock = false;    // bandeau non déplaçable à la souris
  float legendFx = -1.f, legendFy = -1.f;  // légende des classes de fond : centre (fraction) ; < 0 : place d'origine
  bool shown = true;          // affichage du plugin (bascule par l'icône de la barre d'outils)
  int toolbarMode = 0;        // icône de la barre d'outils : 0 ouvre le panneau, 1 affiche / masque
  int panelTab = 0;           // onglet ouvert du panneau principal
  // direct de HydroBridge (contrat C2 ; A-VALIDER Q14, Q15)
  bool liveOn = true;                 // recevoir le direct (sans service joignable : rien ne change)
  std::string liveHost = "localhost";
  int livePort = 10120;
  bool liveShow = true;               // sondes du direct affichées
  std::string liveClientId;           // identifiant anonyme de l'installation (UUID), tiré une fois
  // source « Direct » rangée dans la base (T07a, A-VALIDER Q29)
  bool liveDoubtful = false;          // sondes « douteuses » mises en grille (les rejetées jamais)
  int liveStep = 5;                   // pas de la grille du direct (m) : 2, 5 ou 10, pour les nouvelles sessions
  std::string liveSession;            // dernière session reçue (reprise complète après un redémarrage)
  bool bannerVertical = false;  // rampe verticale (sinon horizontale)
  unsigned version = 1;       // incrémenté à chaque changement de couleurs
  // Isobathes (calculées à la volée depuis la grille, mises en cache)
  bool contours = true;
  int contourMode = 0;        // 0 = intervalle régulier, 1 = seuils de la palette
  float contourStep = 1.f;    // m
  float contourMajor = 5.f;   // isobathe maîtresse tous les ... m (0 = aucune)
  bool contourLabels = true;
  bool contourSmooth = true;
  uint32_t contourColor = pd::RGBA(25, 45, 95);
  unsigned contourVersion = 1;  // incrémenté à chaque changement de réglage
  // Dernier système de coordonnées choisi pour l'import
  std::string crsCode = "EPSG:4326";  // code du catalogue, ou "CUSTOM"
  int crsZone = 31;
  bool crsSouth = false;
  std::string crsCustom;
  bool readPrj = true;
  // Référence verticale proposée à l'import
  // 0 zéro des cartes, 1 niveau moyen, 2 LAT, 3 ellipsoïde, 4 IGN69/IGN78C France,
  // 5 surfaces, 6 grille d'écart, 7 non rattachée,
  // 8 NZVD2016 de Nouvelle-Zélande (voir VrefModeDatum)
  int vrefMode = 0;
  // Lecture des fichiers à l'import
  int importOrder = 0;              // LoadOptions::Order
  int importSign = 0;               // LoadOptions::ZSign
  float importOffset = 0.f;         // décalage vertical (m)
  // traces de sondeur : position de la sonde par rapport à l'antenne GPS
  bool importAntAuto = true;        // estimée (sonar latéral, sinon profondeurs)
  float importAntFwd = 0.f, importAntStbd = 0.f;  // saisi : sans estimation, ou à défaut (m)
  bool importAntEstOk = false;      // dernier décalage estimé (affiché)
  float importAntEstFwd = 0.f, importAntEstStbd = 0.f;
  // sondes 3D des .sl3 (T21, A-VALIDER Q80) : décochées à chaque nouvel import ; montage gardé
  bool importSwath = false;
  float importSwathAngle = 45.f, importSwathMount = 0.f;  // degrés
  bool importSwathSwap = false;
  bool importZFeet = false;         // unité verticale des fichiers importés : pieds (sinon m)
  std::string importFormat;         // format personnalisé des fichiers texte (TextFormat), "" = X Y Z
  float importRes = 0.f;            // résolution de stockage imposée (m), 0 = automatique
  int importInstrument = 0;         // type de levé (pd::Instrument)
  int importNature = 0;             // 0 automatique, 1 grille, 2 nuage de points
  bool importInterp = true;         // surface interpolée entre les sondes (nuages)
  float importInterpD = 0.f;        // distance maximale d'interpolation imposée (m), 0 = auto
  int importInterpMethod = 0;       // 0 auto (voisin naturel si levé en lignes, sinon TIN), 1 TIN, 2 voisin naturel, 3 IDW
  bool importWaterOn = false;       // correction par hauteurs d'eau observées
  std::string importWater;          // fichier ou dossier des hauteurs d'eau
  int importWaterSign = 0;          // 0 sonde - hauteur, 1 sonde + hauteur
  std::string importWaterFormat;    // format des fichiers de hauteurs (TextFormat), "" = automatique
  bool importWaterFeet = false;     // hauteurs en pieds
  bool importCache = true;          // cache binaire .pdpc
  bool importNodataOn = false;      // NODATA supplémentaires (Z brut du fichier)
  std::string importNodata = "-9999 9999 -99999 99999";
  bool importBoundsOn = false;      // bornes d'import (profondeur ZH finale)
  float boundMin = -200.f, boundMax = 200.f;  // communes à l'import et à « Nettoyer »
  // Filtre des sondes aberrantes à l'import (T20) : arrêté par défaut, l'utilisateur l'active dans la fenêtre
  // d'import, jamais pour une grille (A-VALIDER Q64 a et b ; fenêtre non montrée) ; gardé avec les réglages de
  // chaque source (réimport)
  bool importSpikeOn = false;
  float importSpikeRel = 0.10f;     // part de la profondeur
  float importSpikeAbs = 0.5f;      // m
  bool importSpikeCross = true;     // essai entre routes (une lecture de plus d'un gros fichier)
  int importSpikeWindow = 31;       // sondes de la fenêtre le long de la route
  std::string vrefFranceDir;        // dossier des fichiers BathyElli v2.1 + RAF20
  std::string paletteDir;           // palettes de l'utilisateur (fichiers .cpt)
  std::string vrefZh, vrefGeoid, vrefDirect;  // fichiers (mode 2 et 3) ; ';' entre fichiers ZH
  bool vrefInvert = false;
  // Marée (stations OpenCPN) : profondeur affichée = profondeur ZH + hauteur d'eau
  int tideMode = 0;                 // 0 aucune, 1 maintenant, 2 date choisie
  long long tideTime = 0;           // date choisie (secondes UTC)
  int tideShiftMin = 0;             // décalage du curseur horaire (minutes)
  int tideSource = 0;               // 0 stations OpenCPN, 1 FES2022 maillé, 2 marégraphe (observé), 3 sans marée
  std::string tideGaugeProvider = "refmar";  // réseau du marégraphe (core/TideGauge.h)
  std::string tideGaugeId;          // marégraphe choisi (vide : le plus proche)
  bool tideGaugeAuto = true;        // le plus proche de la zone
  std::string tideAtlas;            // fichier .pdtide (tools/pdtide_convert.py)
  std::string tideZ0Files;          // grille(s) « NM au-dessus du ZH » (';'), facultatif
  bool tideUseBathyElli = true;     // Z0 = BathyElli NM/ell − ZH/ell (dossier France)
  // Référence verticale de l'affichage (sans marée) : 0 zéro des cartes local,
  // 1 LAT, 2 niveau moyen, 3 ellipsoïde WGS84 ; avec la marée : hauteur d'eau
  int dispDatum = 0;
  std::string mssGrid;              // surface moyenne océanique .pdgrid (MSS, hors France)
  std::string nationalDir;          // « Fichiers des pays » : zéros des cartes officiels (VDatum…)
  // Trait de côte (fonds OSMSHP / GSHHG d'OpenCPN) : pas d'interpolation sur la terre
  std::string landMask;             // dossier (ou fichier .shp / poly-*-1.dat)
  bool landMaskOn = true;
  std::string shoreFiles;           // traits de côte personnels .kml .kmz .shp .gpkg (';')
  bool shoreZero = true;            // non rattachées : rivage = isobathe 0 de l'interpolation
  // Palette automatique : seuils recalculés d'après les profondeurs présentes
  bool autoPalette = false;
  int autoSource = 0;               // 0 toutes les données (base + couches), 1 zone affichée
  int autoCount = 10;               // nombre de seuils
  bool autoNice = true;             // valeurs rondes (1-2-2,5-5)
  std::string autoBase;             // couleurs de référence (rampe sérialisée)
  bool autoBaseFresh = false;       // (non sauvegardé) autoBase = couleurs affichées
  bool autoMinOn = false, autoMaxOn = false;  // bornes imposées (m)
  float autoMin = 0.f, autoMax = 50.f;
  // Base de bathymétrie (sources fusionnées)
  std::string dbFolder;             // dossier des fichiers PD_*.pdb
  int dbPriority = 0;               // pd::DbPriority
  std::set<std::string> dbHidden;   // fichiers .pdb masqués à l'affichage
  // Couches affichées : bathymétrie (base + fichiers) et imagerie (base .pdi)
  bool bathyShow = true;
  bool imgShow = true;
  // Imagerie du fond (réflectivité) : rendu en niveaux de gris (ou cuivre),
  // réglé sur l'étirement 0 – 1 propre à chaque source
  int imgOpacity = 100;             // %
  bool imgOnTop = false;            // imagerie au-dessus de la bathymétrie
  int imgPalette = 0;               // 0 gris, 1 cuivre, 2 bleu nuit
  bool imgInvert = false;           // fort = sombre
  int imgMin = 0, imgMax = 100;     // bornes du contraste (% de l'étirement)
  bool imgAuto = false;             // contraste automatique (2 % – 98 % des valeurs)
  int imgAutoSource = 1;            // 1 : zone affichée, 0 : toutes les images (étirement d'import)
  float imgGamma = 1.f;             // > 1 : tons moyens éclaircis
  bool imgSmooth = true;            // interpolation entre pixels
  int imgBgMode = 0;                // import : fond 0 automatique, 1 aucun, 2 valeur
  double imgBgValue = 255;
  double imgSonarPixel = 0;         // mosaïques de sonar latéral (.sl2/.sl3) : pas (m), 0 = automatique
  bool imgSonarEqualize = true;     // égalisation selon la distance au sol
  bool imgSonarOffsetAuto = true;   // décalage sonde / antenne GPS estimé (allers-retours)
  double imgSonarOffsetFwd = 0, imgSonarOffsetStbd = 0;  // saisi : sonde vers l'avant / tribord (m)
  bool imgSonarOffsetEstOk = false;  // dernier décalage estimé (affiché)
  double imgSonarOffsetEstFwd = 0, imgSonarOffsetEstStbd = 0;
  unsigned imgVersion = 1;          // incrémenté à chaque changement du rendu
  // --- calculés (non sauvegardés)
  // Unités d'affichage d'OpenCPN (Options › Affichage › Unités) : les valeurs
  // restent en mètres partout, multipliées par ces facteurs à l'affichage.
  // Les brasses ne sont pas gérées : affichées en pieds.
  float depthK = 1.f;               // mètres -> unité de profondeur affichée
  wxString depthUnit = "m";
  float heightK = 1.f;              // mètres -> unité de hauteur (marée)
  wxString heightUnit = "m";
  float tideH = 0.f;                // hauteur d'eau appliquée à l'affichage (m)
  bool tideOk = false;
  wxString tideInfo;                // texte du panneau
  wxString tideLegend;              // bandeau : « Marée +5.30 m »
  wxString tideWhen;                // bandeau : date et heure courtes
  std::shared_ptr<const pd::TideField> tide;  // hauteur d'eau au-dessus du ZH (affichage)
};

// Niveaux d'isobathes effectifs (avec l'isobathe de sécurité si active)
std::vector<float> ContourLevels(const DisplaySettings& s, float zMin, float zMax);
// Palette de l'imagerie (gris, cuivre, sépia) sur la valeur étirée 0 – 1
pd::ColorRamp ImageryRamp(const DisplaySettings& s);

// Réglages d'import d'une source (système, référence verticale, lecture…)
// sérialisés « clé=valeur » et gardés dans la base, pour relire le fichier
// d'origine avec d'autres paramètres
// Point de marée tracé dans la courbe de marée
struct TideChartPoint {
  wxString name;
  double lon = 0, lat = 0;
  int kind = 0;      // 0 source du moment, 1 mesures du marégraphe, 2 prédiction d'une station OpenCPN
  int station = -1;  // kind 2 : station OpenCPN
  double unitK = 1;  // kind 2 : unité de la station -> mètres
};

std::string SerializeImportPrefs(const DisplaySettings& s);
bool ApplyImportPrefs(const std::string& text, DisplaySettings& s);

class BathyView_pi : public opencpn_plugin_118 {
 public:
  explicit BathyView_pi(void* ppimgr);
  ~BathyView_pi() override;

  int Init() override;
  bool DeInit() override;
  int GetAPIVersionMajor() override { return 1; }
  int GetAPIVersionMinor() override { return 18; }
  int GetPlugInVersionMajor() override { return PLUGIN_VERSION_MAJOR; }
  int GetPlugInVersionMinor() override { return PLUGIN_VERSION_MINOR; }
  int GetPlugInVersionPatch() override { return PLUGIN_VERSION_PATCH; }
  wxBitmap* GetPlugInBitmap() override { return &m_icon; }
  wxString GetCommonName() override { return "BathyView"; }
  wxString GetShortDescription() override;
  wxString GetLongDescription() override;

  int GetToolbarToolCount() override { return 1; }
  void OnToolbarToolCallback(int id) override;
  void ShowPreferencesDialog(wxWindow* parent) override;
  void SetCursorLatLon(double lat, double lon) override;
  void SetColorScheme(PI_ColorScheme cs) override;  // jour, crépuscule, nuit (A-VALIDER Q76)

  using opencpn_plugin_118::RenderOverlayMultiCanvas;
  using opencpn_plugin_118::RenderGLOverlayMultiCanvas;
  bool RenderOverlayMultiCanvas(wxDC& dc, PlugIn_ViewPort* vp, int canvasIndex,
                                int priority) override;
  bool RenderGLOverlayMultiCanvas(wxGLContext* ctx, PlugIn_ViewPort* vp,
                                  int canvasIndex, int priority) override;

  // --- API interne pour le dialogue
  // Direct de HydroBridge : (re)démarre ou arrête le client selon les réglages ; état ; effacement
  void ApplyLiveSettings();
  const bathycore::c2::ClientView& LiveView() const { return m_liveView; }
  size_t LiveCount() const { return m_livePts.size(); }
  int64_t LiveFirstTime() const { return m_livePts.empty() ? 0 : m_liveFirstUs; }
  void ClearLive();
  // ligne « Source » de l'onglet Direct ; `warn` : source sans marée ou erreur (écrite en orange)
  wxString LiveSourceText(bool& warn) const;
  std::vector<pd::LayerPtr>& Layers() { return m_layers; }
  // Base de bathymétrie
  const std::vector<pd::DbSource>& DbSources() const { return m_dbSources; }
  bool DbBusy() const { return m_dbBusy && !m_dbJobQuiet; }  // mise en grille du direct : pas d'attente
  wxString DbStatus();
  void DbOpen();                                         // (re)lit la liste des sources
  const std::vector<pd::DbCellInfo>& DbCells() const { return m_dbCells; }
  double DbCellDeg() const { return m_dbCellDeg; }
  // `replace[i]` : sources remplacées par le fichier i (réimport), vide sinon
  void DbImport(const std::vector<pd::LayerParams>& files, const std::string& group,
                const std::vector<std::vector<int64_t>>& replace = {});
  // Source « Direct » convertible en source normale (T07b, A-VALIDER Q32 a) : session terminée, aucune conversion
  // ou import de journal en cours ; `why` : raison sinon
  bool LiveConvertible(const pd::DbSource& d, wxString* why = nullptr) const;
  void ConvertLiveSource(int64_t id, wxWindow* parent);
  int64_t LastLiveSourceId() const;  // source « Direct » de la dernière session (0 : aucune)
  bool HbjBusy() const { return !m_hbjTasks.empty(); }
  float DbProgressValue() const { return m_dbBusy ? m_dbProgress.load() : -1.f; }
  // Base d'imagerie (fichiers PD_*.pdi du même dossier)
  const std::vector<pd::DbSource>& ImgSources() const { return m_imgSources; }
  struct ImgReplace { int64_t id = 0; std::string date, group; };  // réimport : image remplacée
  void ImgImport(const std::vector<std::string>& files, const std::string& group,
                 const std::vector<ImgReplace>& replace = {});
  bool ImgReimport(const std::vector<int64_t>& ids, std::string& missing);  // réglages d'import actuels
  void ImgRemove(const std::vector<int64_t>& ids);
  void ImgSetVisible(const std::vector<int64_t>& ids, bool visible);
  void ImgZoomTo(const std::vector<int64_t>& ids);
  void ImageryChanged();           // rendu de l'imagerie (palette, contraste, opacité…)
  void UpdateImgAuto(bool force);  // contraste automatique de l'imagerie
  void LayersShownChanged();       // interrupteurs bathymétrie / imagerie

  void DbStop() { m_dbCancel = true; }
  // Courbe de marée : points utilisés (station OpenCPN, ou 9 points FES sur
  // l'emprise des données), hauteurs au-dessus du ZH (m), instant choisi
  std::vector<TideChartPoint> TideChartPoints(wxString& source, wxString& why);
  void TideChartSeries(const std::vector<TideChartPoint>& pts, const std::vector<time_t>& t,
                       std::vector<std::vector<double>>& h);
  time_t TideChartTime() const;
  int TideChartDataVersion() const;  // change quand de nouvelles mesures arrivent
  wxString TideDatasetLabel(const wxString& station);  // jeu de marées OpenCPN de la station
  // Facteur vers le mètre des hauteurs d'une station OpenCPN (GetTideHeight
  // rend l'unité de la station : pieds pour la plupart des stations NOAA)
  double TideStationToMetres(const wxString& station, double lat, double lon);
  std::vector<wxString> TideDataFiles();  // fichiers de marées actifs d'OpenCPN
  void ShowTideChart();
  GaugeManager& Gauges();            // marégraphes en ligne (listes, mesures)
  const pd::GaugeStation& CurrentGauge() const { return m_gauge; }  // marégraphe de la marée
  bool TideChartDownloading() const;  // mesures du marégraphe en cours de téléchargement
  // date du levé (AAAA-MM-JJ) et/ou classe, sans relire les fichiers (vide = inchangé) ;
  // params : réglages d'import déclarés pour les sources qui n'en ont pas encore
  // Édition manuelle des sondes (T20) : l'édition est ajoutée à la surcouche de la base (BathyView_edits.json),
  // puis appliquée à la zone ; échec : retirée de la surcouche (A-VALIDER Q64 e)
  void DbEditSoundings(const pd::SoundingEdit& e);
  // Retrait d'une édition (après confirmation) : retirée de la surcouche, puis les sources concernées sont
  // réimportées depuis leurs fichiers d'origine (seul retour exact en arrière)
  void DbRemoveSoundingEdit(const std::string& uuid, wxWindow* parent);
  void ShowSoundingEdits(DataDialog* data);  // fenêtre « Éditer les sondes » (non modale)
  void EditDialogGone(SoundingEditDialog* d);  // fenêtre supprimée (avec Gestion des données)
  // Tracé d'une zone sur la carte : 0 aucune, 1 tracé en cours, 2 zone fermée
  int EditDrawState() const { return m_editState; }
  const std::vector<wxRealPoint>& EditPolygon() const { return m_editPoly; }  // x = longitude, y = latitude
  void StartEditDraw();
  void CancelEditDraw();
  void RejectedShowChanged();  // couche « Sondes rejetées » affichée / masquée
  // Contacts du sonar latéral (T19e, A-VALIDER Q69) : reçus de HydroBridge, montrés tout de suite, rangés dans la base
  // d'imagerie en tâche de fond ; choix de l'utilisateur dans BathyView_contacts.json
  const std::vector<pd::DbContact>& Contacts() const { return m_contacts; }
  const pd::ContactChoices& ContactChoicesRef() const { return m_contactChoices; }
  bool ContactsEditable() const { return m_contactChoicesOk && !m_set.dbFolder.empty(); }
  std::string ContactsError() const { return m_contactErr; }
  const std::string& SelectedContact() const { return m_contactSel; }
  void SetContactState(const std::string& uuid, pd::ContactState s, wxWindow* parent);
  void DropContact(const std::string& uuid, wxWindow* parent);  // supprimé dans HydroBridge : « Retirer »
  void CenterOnContact(const std::string& uuid);
  void ShowContacts(const std::string& select = std::string());  // fenêtre « Contacts » (non modale)
  void SelectContact(const std::string& uuid);                   // mis en évidence sur la carte
  void ContactsShowChanged();
  bool KeyboardEventHook(wxKeyEvent& event) override;  // Échap : tracé annulé
  void DbEditMeta(const std::vector<int64_t>& ids, const std::string& date, const std::string& group,
                  const std::string& params = std::string());                    // arrêt de l'opération en cours
  // Fiches des levés (T25) ; false : base occupée, rien n'est lancé
  bool DbSetCards(const std::vector<int64_t>& ids, const pd::SurveyCardChange& ch);
  void DbSetCellsVisible(const std::vector<std::string>& names, bool visible);
  void DbZoomToCells(const std::vector<std::string>& names);
  void DbResplit(double deg);
  void DbRemove(const std::vector<int64_t>& ids);
  void DbClean(const std::vector<int64_t>& ids, float zMin, float zMax);
  void DbSetVisible(const std::vector<int64_t>& ids, bool visible);
  void DbExport(const std::vector<std::pair<pd::SurveyExportOptions, std::string>>& files);  // GeoTIFF ou XYZ (T22 à T24) ; bilan affiché à la fin
  bool ViewBox(double box[4]) const;  // zone affichée (lon min, max, lat min, max) ; false : pas encore de carte
  void DbMove(const std::vector<int64_t>& ids, int delta);   // rang manuel (bloc)
  void DbSetGroup(const std::vector<int64_t>& ids, const std::string& group);
  void DbZoomTo(const std::vector<int64_t>& ids);
  void DbSetPriority(int prio);
  // Référence verticale (voir core/Datum.h) : profondeurs rangées sous le
  // niveau moyen, affichées au zéro des cartes local, au LAT, au NM ou à
  // l'ellipsoïde (avec la marée : zéro des cartes + hauteur d'eau)
  pd::DatumConfig DatumCfg() const;      // fichiers de référence configurés
  void NationalChanged();                // dossier des fichiers des pays modifié
  bool DbNeedsMigration() const;
  void DbMigrate(bool ask);              // base antérieure : migration (copie de sauvegarde)
  void DbUpdateDatum();                  // surfaces recalculées, sources corrigées
  void DatumChanged();                   // référence d'affichage ou fichier MSS modifiés
  pd::Datum ViewDatum() const;           // référence de la vue (marée : zéro des cartes)
  wxString DatumInfo() const;            // résumé pour le panneau
  wxString DatumShort() const;           // « ZH », « LAT », « NM », « ell » (curseur)
  // Trait de côte : fichier utilisé (vide si aucun ou désactivé)
  std::string LandMaskFile(std::string* name = nullptr) const;
  // Trait de côte de l'import : fond (OSMSHP / GSHHG) et traits personnels
  struct LandCfg {
    std::string base;
    std::vector<std::string> custom;
    bool shore = false;
    bool any() const { return !base.empty() || !custom.empty(); }
  };
  LandCfg LandConfig() const;
  static std::vector<std::string> ShoreFileList(const std::string& s);
  static void OpenLand(const LandCfg& c, pd::LandMask& m, std::string& errors);
  void DbApplyLandMask();                // retire l'interpolation sur la terre (toutes les sources)
  // Isobathes peu profonde / de sécurité / profonde des cartes vectorielles
  // d'OpenCPN (Options › Cartes › Cartes vectorielles), en mètres
  void EncContours(float& shallow, float& safety, float& deep);
  void AutoPaletteChanged();                             // réglages de la palette automatique
  void SetAutoPalette(bool on);                          // bascule A / M (panneau ou bandeau)
  void ApplyPreset(const std::string& name);             // préréglage ou "file:<chemin .cpt>"
  struct PaletteEntry { wxString label; std::string key; };
  std::vector<PaletteEntry> PaletteList() const;         // ENC (S-52) + palettes du dossier
  // Palettes intégrées écrites en .cpt dans le dossier de palettes : une fois
  // par dossier (fichier témoin), ou toutes réécrites si `restore`
  bool WriteBuiltinPalettes(bool restore, wxString* err = nullptr);
  static wxString DefaultPaletteDir();
  // Bandeau de palette : clics sur la carte
  bool MouseEventHook(wxMouseEvent& event) override;
  wxString AutoPaletteInfo() const;  // résumé, dans la langue et l'unité du moment
  DisplaySettings& Settings() { return m_set; }
  void AddLayer(const pd::LayerParams& p);
  void RemoveLayer(size_t i);
  void ZoomToLayer(size_t i);
  void ColorsChanged();            // palette, seuils, opacité, ombrage…
  void ExaggerationChanged();
  void InterpDisplayChanged();  // zones interpolées : affichées / éclaircies      // recalcul de l'ombrage
  void ViewChanged();              // affichage des sondes, légende…
  void OnDialogClose();
  void OnTick();                   // suivi des chargements
  void UpdateLive();               // direct : nouvelles sondes, état de la connexion
  void LiveStoreTick();            // direct : réduction par la marée et mise en grille périodique (T07a)
  bool LiveVisible() const;        // quelque chose du direct à dessiner (sondes, bandeaux)
  bool SimSourceShown() const;     // source simulée de la base affichée à l'écran (bandeau SIMULATION)
  void RenderLive(wxDC* dc, PlugIn_ViewPort* vp);  // dc nul : OpenGL
  // Curseur partagé avec l'échogramme de HydroBridge (T16, A-VALIDER Q53) : menu du clic droit, demande, réponse
  void UpdateCursorMenu(bool rebuild);  // entrée « Échogramme : ping le plus proche » (créée, visible si connecté)
  void AskCursorAt(double lat, double lon);
  void CursorTick(const bathycore::c2::ClientView& v);  // réponse reçue : bandeau en cas d'erreur
  void AskContactAt(double lat, double lon);  // « Contact ici dans HydroBridge… » (T19k)
  void ContactAtTick(const bathycore::c2::ClientView& v);  // réponse : bandeau, navigateur si aucune page n'est ouverte
  void ShowCursorNote(const std::string& text);            // bandeau de 5 s
  bool CursorShown() const;  // marqueur du curseur à dessiner
  void SaveConfig();
  void TideChanged();              // réglage de marée modifié dans le panneau
  void UpdateTide(bool findStation);
  bool TideZone(double box[4], std::string* sig) const;  // zone de la marée (sources à l'écran)
  void CheckTideZone();
  std::string m_tideZoneSig;
  static wxString DefaultReferenceDir();
  // Données externes (catalogue, REFMAR) : dossier des références (créé au
  // besoin), téléchargement avec la fenêtre de progression d'OpenCPN (fichier
  // .part renommé à la fin), centre de la carte, base non vide
  wxString ExternalDir();
  bool Download(const wxString& url, const wxString& dest, const wxString& title, const wxString& message,
                wxWindow* parent, wxString& err, bool* aborted = nullptr);
  bool ViewCenter(double& lat, double& lon) const;
  bool HasDbSources() const { return !m_dbSources.empty(); }

  void ShowPanel(int tab = -1);                            // ouvre le panneau (onglet facultatif)
  void SetShown(bool on);                                  // affiche / masque tout le plugin
  void ToolbarModeChanged();
  void OnContextMenuItemCallback(int id) override;
 private:
  void LoadConfig();
  bool ShouldDraw(int priority);
  wxString CursorTextFor(int priority) const;
  std::vector<pd::LayerPtr> DrawLayers() const;          // vue de la base + couches fichiers
  // profondeurs nécessaires : couleurs, ou isobathes / sondes (toujours au-dessus)
  bool BathyNeeded() const { return m_set.shown && (m_set.bathyShow || m_set.contours || m_set.soundings); }
  void StartDbJob(const std::string& title,
                  std::function<bool(pd::BathyDb&, std::string&, const pd::DbProgress&)> job,
                  pd::DbKind kind = pd::DbKind::Depth);
  pd::DbKind m_dbJobKind = pd::DbKind::Depth;
  std::atomic<bool> m_dbJobQuiet{false};  // opération en cours : mise en grille du direct (silencieuse, courte)
  struct ExportJob {  // export en cours (T22) : bilan affiché par FinishDbJob
    struct Part {  // un fichier : un levé, ou la surface fusionnée
      pd::SurveyExportOptions opt;
      std::string path, datum, name, err;
      pd::SurveyExportResult res;
      bool ok = false;
    };
    std::vector<Part> parts;
    std::string err;
    bool ok = false;
    size_t written() const {
      size_t n = 0;
      for (const Part& p : parts) n += p.ok;
      return n;
    }
  };
  std::shared_ptr<ExportJob> m_exportJob;
  void ShowExportResult(const ExportJob& r);
  void FinishDbJob();                     // fin d'une opération : sources, vue, messages
  void WaitLiveJob();                     // attend la fin d'une mise en grille du direct (avant une opération)
  void FesTick();                         // marée maillée : fin de préparation de zone, marée de la minute
  std::vector<pd::LayerPtr> ImgLayers() const;           // vue de l'imagerie (vide si masquée)
  const DisplaySettings& ImgSettings();                  // réglages du rendu de l'imagerie
  DisplaySettings m_imgSet;
  unsigned m_imgSetVersion = 0;
  std::unique_ptr<BathyRenderer> m_imgRenderer;
  std::vector<pd::DbSource> m_imgSources, m_imgSourcesNew;
  unsigned m_imgEpoch = 1;
  wxString ImgCursorText();
  // classes de fond (T19i) : couches visibles dans la vue ; légende dessinée tant qu'il y en a une
  std::vector<const pd::DbSource*> SeabedSources() const;
  void RenderSeabedLegend(wxDC* dc, PlugIn_ViewPort* vp);
  bool SeabedLegendMouse(wxMouseEvent& e);  // survol (détails), déplacement ; vrai : évènement pris
  bool m_legendOpen = false, m_legendDown = false, m_legendDrag = false, m_legendUpDue = false;
  wxPoint m_legendDownPt, m_legendGrab;     // appui ; prise par rapport au centre de la légende
  bool m_imgSetClasses = false;
  int m_imgSetScheme = -1;  // mode jour / crépuscule / nuit de m_imgSet
  void UpdateDbView();
  void UpdateAutoPalette(bool force);
  void BannerClick(int part, wxWindow* win, wxPoint pos);
  int m_bannerDown = 0;  // partie du bandeau sous l'appui du bouton gauche
  bool m_bannerDrag = false;  // bandeau en cours de déplacement
  wxPoint m_bannerDownPt, m_bannerGrab;  // appui ; prise dans le bandeau
  void ChartTextChanged(bool contours);                    // isobathes / sondes (bandeau)
  void BannerChartMenu(wxWindow* win, wxPoint pos);        // icône isobathes / sondes du bandeau
  void BannerRange(bool isMin, wxWindow* win);
  void UpdateCursorText();
  bool UpdateUnits();  // unités d'affichage d'OpenCPN ; true si elles ont changé
  bool UpdateLanguage();  // langue d'OpenCPN (français / anglais) ; true si elle a changé
  int m_lang = -1;        // pd::kFrench, kEnglish, kRussian, kOther
  wxString m_langCode;    // code de la langue d'OpenCPN (2 lettres)

  wxBitmap m_icon;
  int m_toolId = -1;
  int m_ctxMenuId = -1;  // menu contextuel de la carte : « BathyView… »
  int m_ctxContactsId = -1;  // menu contextuel : « Contacts… » (T19e)
  int m_ctxCursorId = -1;  // menu contextuel : « Échogramme : ping le plus proche » (T16)
  int m_ctxHbContactId = -1;   // menu contextuel : « Contact ici dans HydroBridge… » (T19k)
  bool m_ctxCursorViz = true;  // visibilité appliquée (les deux entrées)
  int64_t m_cursorReq = -1;    // demande cursor_at en cours (-1 : aucune)
  double m_cursorRadiusM = 0;  // rayon de la demande en cours
  int64_t m_contactReq = -1;   // demande contact_at en cours (-1 : aucune)
  double m_contactLat = 0, m_contactLon = 0;
  int m_contactTries = 0;      // navigation en lecture chez HydroBridge : redemandé chaque seconde, 15 fois au plus
  wxLongLong m_contactRetryAt = 0;
  wxString m_cursorNote;       // bandeau d'une demande sans curseur (5 s)
  wxLongLong m_cursorNoteUntil = 0;
  double m_vpPpm = 0;          // pixels par mètre de la carte (dernière vue)
  BathyDialog* m_dlg = nullptr;
  TideChartDialog* m_chart = nullptr;
  double m_tideBox[4] = {0, 0, 0, 0};  // emprise des données (lon0 lon1 lat0 lat1)
  bool m_tideBoxOk = false;
  std::unique_ptr<BathyRenderer> m_renderer;
  // direct de HydroBridge : client (fil à lui), copie des sondes pour le dessin, dernier état
  std::unique_ptr<bathycore::c2::Client> m_live;
  std::vector<bathycore::c2::LiveSounding> m_livePts;
  uint64_t m_liveGen = 0, m_liveChanges = ~0ull;
  int64_t m_liveFirstUs = 0;
  bathycore::c2::ClientView m_liveView;
  bathycore::c2::LinkState m_liveLogged = bathycore::c2::LinkState::Stopped;  // dernier état écrit dans opencpn.log
  bool m_liveLost = false;  // connexion perdue après avoir été établie (bandeau « déconnecté »)
  // Source « Direct » de chaque session (T07a) : la dernière est la session en cours ; les précédentes restent
  // jusqu'à leur dernière mise en grille
  struct LiveSessionState {
    std::string session;
    bool simulated = false;
    int64_t startUs = 0;                              // première sonde (µs UTC)
    uint64_t taken = 0;                               // sondes du client déjà vues (copyReceived)
    uint64_t received = 0, gridded = 0, missed = 0;   // sondes retenues, mises en grille, perdues
    std::vector<bathycore::c2::LiveSounding> pending; // à réduire par la marée puis mettre en grille
    int tide = -1;                                    // -1 pas encore décidé, 0 sans marée, 1 zéro des cartes
    std::string tideLabel;                            // « FES2022 », « station Brest »…
    std::string tideWhy;                              // sans marée : raison (station trop éloignée), sinon vide
    int tideSource = 0;                               // source de marée de la session (Q79 b)
    pd::LiveTideSteps tideSteps;                      // hauteurs par minute
    int station = -1;                                 // station OpenCPN de la session
    double stationK = 1;
    pd::DbSource meta;                                // source (id 0 : pas encore créée)
    std::shared_ptr<pd::LiveGrid> grid;
    bool dirty = false;                               // cases à réécrire (passage précédent en échec)
    bool ended = false;
    wxLongLong firstMs = 0, lastPassMs = 0, lastTryMs = 0;
    std::string error;
    double box[4] = {1e9, -1e9, 1e9, -1e9};           // emprise des sondes (lon0 lon1 lat0 lat1)
    size_t waitingTide = 0;                           // sondes restées sans marée au dernier passage
  };
  std::deque<LiveSessionState> m_liveSessions;
  struct LiveJobResult {
    std::string session;
    bool done = false, ok = false;
    pd::DbSource meta;
    uint64_t gridded = 0;
    long long skipped = 0;
    std::string err;
  };
  std::shared_ptr<LiveJobResult> m_liveJob;
  // Imagerie du direct (T14e) : tuiles d'un produit de HydroBridge (mosaïque du sonar latéral) rangées dans la base
  // d'imagerie comme source « session » ; une par produit et par session
  using TileKey = std::pair<int64_t, int64_t>;
  struct LiveImageryState {
    std::string session, product, rev;
    bathycore::c2::StatusProduct info;           // description (status.products)
    std::map<TileKey, std::string> pending;      // tuiles reçues à ranger (compressées)
    bool finalSeen = false;                      // dernier lot reçu
    int64_t replaceId = 0;                       // source d'une version précédente du produit, à retirer
    pd::DbSource meta;                           // source (id 0 : pas encore créée)
    uint64_t stored = 0;                         // tuiles rangées
    std::string error;
    wxLongLong lastTryMs = 0;
  };
  std::vector<LiveImageryState> m_liveImg;
  std::vector<bathycore::c2::TileBatch> m_liveTileHold;  // lots arrivés avant la description de leur produit
  struct LiveImgJobResult {
    std::string session, product;
    bool done = false, ok = false, convert = false;
    pd::DbSource meta;
    std::map<TileKey, std::string> tiles;  // rendues à l'état en cas d'échec
    std::string err;
  };
  std::shared_ptr<LiveImgJobResult> m_liveImgJob;
  wxLongLong m_staleTryMs = 0;  // dernier retrait de classes de fond périmées
  void LiveImageryIntake(const bathycore::c2::ClientView& v);
  void LiveImageryTick();
  // Couches d'attributs de fond du direct (T14f, A-VALIDER Q46 c) : sondes reçues aux colonnes bi / e1 (journaux
  // d'écran servis par HydroBridge), une couche d'imagerie par flux et par attribut, recalculée en entier
  struct LiveBottomState {
    pd::BottomLayer layer;
    size_t stored = 0;         // sondes de la couche déjà rangées
    int64_t sourceId = 0;      // source rangée (0 : pas encore)
    bool removed = false;      // source supprimée par l'utilisateur : plus mise à jour
    bool converted = false;    // session convertie : source normale « HydroBridge »
    std::string error;
    wxLongLong lastAddMs = 0, lastTryMs = 0;
  };
  std::vector<LiveBottomState> m_liveBottom;
  struct LiveBottomJob {
    std::string session;
    int stream = 0, attr = 0;
    size_t samples = 0;
    bool done = false, ok = false, convert = false;
    int64_t id = 0;
    std::string err;
  };
  std::shared_ptr<LiveBottomJob> m_liveBottomJob;
  void LiveBottomIntake(const bathycore::c2::ClientView& v, const std::vector<bathycore::c2::LiveSounding>& add,
                        const std::string& session, bool simulated);
  void LiveBottomTick();
  void LiveDiagTick();  // journal d'OpenCPN : ce qui retient le rangement du direct (une ligne par minute au plus)
  wxLongLong m_liveDiagMs = 0, m_liveWaitMs = 0;  // dernière ligne ; début de l'attente sans passage fini
  // Journaux de HydroBridge (T07b) : une tâche à la fois — lecture (et réception de la session) dans le fil de la
  // base, marée sur le fil principal, puis import
  struct HbjRead {
    bool done = false;
    int fetch = -1;               // -1 pas de réception ; sinon bathycore::c2::SessionFetchStatus
    uint64_t got = 0, expected = 0;
    std::string fetchErr, err, path;
    pd::HbjInfo info;
  };
  struct HbjTask {
    pd::LayerParams p;            // chemin vide : session à redemander à HydroBridge
    std::string group;
    std::vector<int64_t> replace; // sources remplacées (Q32 f, g)
    int64_t liveId = 0;           // source « Direct » convertie
    std::string session;          // session attendue (conversion)
    bool confirmed = false;       // session simulée : conversion confirmée
    bool noFetch = false;         // HydroBridge déjà essayé
    int stage = 0;                // 0 lecture à lancer, 1 lecture, 2 marée, 3 import à lancer, 4 import,
                                  // 5 couches d'attributs de fond (T14f)
    std::shared_ptr<HbjRead> rd;
    int tide = -1;                // 0 sans marée, 1 zéro des cartes
    std::string tideLabel;
    int station = -1;
    double stationK = 1;
    std::shared_ptr<pd::LiveTideSteps> steps;
    wxLongLong tideSince = 0;
    std::shared_ptr<std::atomic<long long>> miss;
  };
  std::deque<std::shared_ptr<HbjTask>> m_hbjTasks;
  bool m_hbjInTick = false;
  void HbjTick();
  bool HbjChooseFile(HbjTask& t, const wxString& why);  // journal choisi par l'utilisateur
  wxWindow* HbjParent();
  bathycore::c2::ClientOptions LiveClientOptions() const;  // hôte, port et identifiants du client du direct
  bool SessionConverted(const std::string& session) const;  // session déjà convertie (source « HydroBridge »)
  void DbImportFiles(const std::vector<pd::LayerParams>& files, const std::string& group,
                     const std::vector<std::vector<int64_t>>& replace);
  // hauteurs de marée des minutes demandées (minute -> position) par la source `source` : 1 prête, 0 en préparation,
  // -1 indisponible, -2 station OpenCPN la plus proche trop éloignée (`label` : raison ; A-VALIDER Q79 b)
  int TideForMinutes(int source, const std::map<int64_t, std::pair<double, double>>& need, pd::LiveTideSteps& steps,
                     int& station, double& stationK, std::string& label);
  void LiveIntake(const bathycore::c2::ClientView& v);
  LiveSessionState* LiveSessionOf(const std::string& session);
  // hauteurs de marée des minutes utiles aux sondes en attente : 1 prête, 0 en préparation, -1 indisponible
  int LiveTide(LiveSessionState& L);
  bool LiveWantsTide() const;      // une session du direct attend la marée (zone et préparation de la marée)
  std::vector<pd::LayerPtr> m_layers;
  std::vector<int> m_lastState;
  DisplaySettings m_set;
  bool m_hostHasChartsPriority = false;
  double m_curLat = 0, m_curLon = 0, m_lastPpd = 1e5;
  wxString m_cursorText;
  class Ticker;
  std::unique_ptr<Ticker> m_timer;
  class CursorRefresh;
  std::unique_ptr<CursorRefresh> m_cursorRefresh;
  // appels différés (CallAfter) du plugin : supprimés avec lui à l'arrêt, au
  // lieu de rester dans la file d'OpenCPN après le déchargement du plugin
  std::unique_ptr<wxEvtHandler> m_events{new wxEvtHandler};
  wxLongLong m_lastCursorRefresh = 0;
  // Marée
  int m_tideStation = -1;
  wxString m_tideStationName;
  double m_tideStationDistKm = 0, m_tideStationLat = 0, m_tideStationLon = 0;
  double m_tideRefLat = 1e9, m_tideRefLon = 1e9;
  long long m_lastTideMinute = 0;
  // source « marégraphe » : station utilisée et ses mesures
  std::unique_ptr<GaugeManager> m_gauges;
  pd::GaugeStation m_gauge;
  double m_gaugeDistKm = 0;
  pd::GaugeSeries m_gaugeSeries;
  std::string m_gaugeSeriesKey;
  std::map<wxString, wxString> m_tideDatasetLabels;  // station OpenCPN -> jeu de marées
  std::map<wxString, double> m_tideStationUnits;      // station OpenCPN -> facteur vers le mètre
  double m_tideStationK = 1;                          // station courante
  unsigned m_tideVersion = 0;
  // Marée maillée FES : zone préparée en tâche de fond (plus basse mer…)
  void StartFes(const std::string& key, const std::string& atlas, const double bbox[4],
                const pd::TideZ0Params& z0);
  void StopFes();
  std::shared_ptr<pd::FesTide> m_fes, m_fesNext;
  std::string m_fesKey, m_fesNextKey, m_fesErr, m_fesThreadErr;
  std::thread m_fesThread;
  std::atomic<bool> m_fesCancel{false}, m_fesBusy{false}, m_fesOk{false};
  std::atomic<float> m_fesProgress{0.f};
  double m_fieldT = -1;
  // Base : opérations en tâche de fond, une à la fois
  std::vector<pd::DbSource> m_dbSources, m_dbSourcesNew;
  std::vector<pd::DbCellInfo> m_dbCells, m_dbCellsNew;
  double m_dbCellDeg = pd::kDefaultCellDeg, m_dbCellDegNew = pd::kDefaultCellDeg;
  std::thread m_dbThread;
  std::atomic<bool> m_dbBusy{false}, m_dbCancel{false};
  std::atomic<float> m_dbProgress{0.f};
  std::mutex m_dbMx;
  // dernier décalage sonde / antenne estimé par une tâche (sous m_dbMx),
  // recopié dans les réglages à la fin de la tâche
  struct LeverEstimate {
    bool set = false, ok = false;
    double fwd = 0, stbd = 0;
  } m_estTracks, m_estSonar;
  std::string m_dbTitle, m_dbStep, m_dbErr, m_dbLast;
  unsigned m_dbEpoch = 1;
  int m_datumOrigin = 0;                           // … de la vue affichée
  mutable std::string m_natDir;                    // dossier des pays déjà lu
  mutable std::vector<pd::NationalDatum> m_natList;  // … et ses fichiers
  bool m_migrationAsked = false;
  // écart de la référence d'affichage au centre de chaque source (palette
  // automatique sur toutes les données : profondeurs rangées sous le NM)
  std::map<int64_t, float> m_srcOffset;
  unsigned m_srcOffsetEpoch = 0;
  int m_srcOffsetDatum = -9;
  float SourceDisplayOffset(const pd::DbSource& d);
  // Vue d'une base (bathymétrie ou imagerie) : couche calculée pour la zone affichée
  struct DbViewPrep {
    pd::ViewQuad quad{};
    double box[4] = {0, 0, 0, 0};
  };
  struct DbViewSlot {
    pd::LayerPtr view, next;
    double box[4] = {0, 0, 0, 0};
    int target = -1;
    pd::ViewQuad quad{};             // écran (+ marge) de la vue préparée
    bool hasQuad = false;
    unsigned epoch = 0;
    int datum = -9;                  // référence de la vue demandée
    std::shared_ptr<std::atomic<int>> originNext;  // origine des surfaces (calcul en cours)
    std::shared_ptr<DbViewPrep> result;           // zone réellement préparée (fin du calcul)
    std::shared_ptr<std::atomic<bool>> stop;      // arrêt de la vue en cours de calcul
    std::vector<pd::LayerPtr> dying;              // vues abandonnées, en fin d'arrêt
    wxLongLong pendingSince = 0;
  };
  DbViewSlot m_vd;  // bathymétrie
  DbViewSlot m_vi;  // imagerie
  void UpdateView(DbViewSlot& V, pd::DbKind kind, BathyRenderer& R);
  void ResetView(DbViewSlot& V, BathyRenderer* R);
  // journal PerfLog : vues de la base lancées / arrêtées / prêtes
  int m_perfViewsStarted = 0, m_perfViewsCancelled = 0, m_perfViewsReady = 0;
  double m_perfViewMs = 0, m_perfViewMaxMs = 0;
  wxLongLong m_perfViewStart = 0, m_perfLast = 0;
  void PerfLogTick();
  // Contacts (T19e) : m_contacts = m_contactBase (base) + m_contactHold (messages reçus, pas encore rangés)
  std::vector<pd::DbContact> m_contactBase, m_contacts;
  std::vector<pd::ContactUpdate> m_contactHold;
  pd::ContactChoices m_contactChoices;
  bool m_contactChoicesOk = true;  // fichier des choix lisible (sinon jamais réécrit)
  std::string m_contactErr, m_contactSel;
  struct ContactJob {
    size_t n = 0;  // messages de m_contactHold rangés par ce passage
    bool ok = false;
    std::string err;
    std::vector<pd::DbContact> all;
  };
  std::shared_ptr<ContactJob> m_contactJob;
  wxLongLong m_contactTryMs = 0;
  ContactDialog* m_contactDlg = nullptr;
  void LoadContacts(pd::BathyDb* db);  // à l'ouverture de la base (nul : base illisible)
  void ContactsTick();
  void RebuildContacts();
  bool ContactShown(const pd::DbContact& c) const;
  bool ContactsVisible() const;
  bool SaveContactChoices(wxWindow* parent);
  std::string ContactNear(double lat, double lon) const;  // à moins de 24 pixels ; vide sinon
  void RenderContacts(wxDC* dc, PlugIn_ViewPort* vp);      // dc nul : OpenGL
  void UpdateContactsMenu(bool rebuild);
  // Édition des sondes (T20) : fenêtre, zone tracée, points de vue des canevas (souris -> position)
  SoundingEditDialog* m_editDlg = nullptr;
  int m_editState = 0;
  std::vector<wxRealPoint> m_editPoly;
  bool m_editHoverOn = false;
  wxRealPoint m_editHover;
  struct CanvasVp { wxWindow* win = nullptr; PlugIn_ViewPort vp{}; bool ok = false; };
  std::vector<CanvasVp> m_canvasVp;
  void StoreCanvasViewport(int canvasIndex, PlugIn_ViewPort* vp);
  bool EditMouse(wxMouseEvent& e);  // tracé de la zone (MouseEventHook)
  void RefreshEditDialog();
  bool EditVisible() const;        // zone ou sondes rejetées à dessiner
  bool RejectedNoteShown() const { return m_set.shown && m_set.rejectedShow && m_rejTruncated; }
  void RenderEdit(wxDC* dc, PlugIn_ViewPort* vp);  // dc nul : OpenGL
  // Couche « Sondes rejetées » : lue en tâche de fond (connexion à part) pour l'emprise de la vue, au plus
  // kRejectedMax sondes (au-delà : bandeau « zoomer »)
  struct RejectedLoad {
    std::atomic<bool> done{false};
    std::vector<pd::RejectedSounding> pts;
    bool truncated = false;
  };
  std::thread m_rejThread;
  std::shared_ptr<RejectedLoad> m_rejLoad;  // lecture en cours
  std::vector<pd::RejectedSounding> m_rejPts;
  bool m_rejTruncated = false;
  double m_rejBox[4] = {0, 0, 0, 0}, m_rejView[4] = {0, 0, 0, 0};
  unsigned m_rejEpoch = 0;
  std::string m_rejFolder;
  void UpdateRejected();
  void StopRejected();
  wxString RejectedCursorText() const;
  double m_vpBox[4] = {0, 0, 0, 0};
  pd::ViewQuad m_vpQuad{};  // coins de l'écran (lon, y Mercator), carte tournée comprise
  bool m_vpQuadOk = false;
  bool m_vpValid = false;
  double m_vpCenter[2] = {1e9, 1e9};
  wxLongLong m_vpMoveTime = 0;
  bool m_lastRenderGL = false;  // dernier rendu en OpenGL (préparation des vues possible)
  void StoreViewport(PlugIn_ViewPort* vp);
  std::string m_autoKey;
  // dernier calcul de la palette automatique (profondeurs en mètres) ; le
  // texte est formé à l'affichage, dans la langue et l'unité du moment
  struct AutoSummary { bool ok = false; int n = 0; float lo = 0, hi = 0; } m_autoSum;
  const pd::FesTide* m_fieldFes = nullptr;
};
