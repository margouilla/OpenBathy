// OpenBathy - libs/sonar : lecteur unique des journaux sonar (Lowrance / Simrad / B&G .sl2 / .sl3, Humminbird
// .DAT / .SON / .IDX, Garmin .RSD, XTF, EdgeTech JSF), ping par ping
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

// Lecteur unique (T14b) : remplace les deux lecteurs repris de BathyView (SlLayout de LogDepths, Layout de
// SideScan). Une trame = un ping d'une voie : entête fixe puis échantillons 8 bits (fin de la trame).
//
// Entête de fichier (8 octets) : format u16 (2 = SL2, 3 = SL3), version u16, taille de bloc u16, u16.
// Champs des trames, petit-boutiens (sllib 0.2.3, doc memotech « Navico SLG Format », HydroSim) :
//                         SL2   SL3
//   position de la trame    0     0   u32 (contrôle : égale à la position dans le fichier)
//   taille de la trame     28     8   u16
//   voie                   32    12   u16 (0 primaire, 1 secondaire, 2 DownScan, 3 / 4 / 5 latéral…)
//   taille des échantillons 34   44   u16
//   n° de trame de la voie 36    16   u32
//   limites haute / basse  40    20   f32 ×2, pieds (latéral combiné : −portée, +portée)
//   fréquence              53    52   u8 (SL2, memotech, fichiers réels) ; u32 (SL3, sllib, non confirmé)
//   date                   60    40   u32, secondes UTC (1re trame)
//   profondeur             64    48   f32, pieds (0 : fond non trouvé)
//   quille                 68     —   f32, pieds
//   vitesse GPS           100    84   f32, nœuds
//   température           104    88   f32, °C
//   Est, Nord             108    92   i32 ×2, Mercator sphérique Lowrance (m)
//   vitesse surface       116   100   f32, nœuds
//   route fond            120   104   f32, radians
//   altitude              124   108   f32, pieds
//   cap                   128   112   f32, radians (0 sans compas)
//   drapeaux              132   116   u16
//   heure relative        140   124   i32, ms depuis l'ouverture du journal
//   entête (au moins)     144   128   (SL3 : 168 en général, 128 pour certaines voies de la version 2)
// Les échantillons occupent la fin de la trame (taille de la trame − taille des échantillons) : l'entête SL3
// varie selon la version.
//
// Valeurs brutes dans leurs unités d'origine (pieds, nœuds), méthodes en unités SI : les traitements repris de
// BathyView calculent exactement comme avant. Lecture séquentielle par blocs de 8 Mio (cartes SD), fichiers
// ouverts par util::OpenUtf8 (chemins UTF-8, positions 64 bits). Messages en français, traduits par util::Tr.
//
// T19f : mêmes trames pour les journaux Humminbird et Garmin (détail dans SonarLogHumminbird.cpp et
// SonarLogGarmin.cpp, hypothèses dans docs/DECISIONS.md) :
//   - Humminbird : <nom>.DAT (64 ou 96 octets, ou balises texte des Onix) et dossier <nom>/ des B00n.SON (un par
//     faisceau, entête de ping étiqueté gros-boutien) avec leurs .IDX ; pings des .SON rangés par n° d'enregistrement ;
//     faisceaux 0 (83 kHz) -> voie 1, 1 (200 kHz) -> voie 0, 4 (DownScan) -> voie 2 ; bâbord (2) et tribord (3)
//     réunis en une trame de la voie 5 (latéral combiné, comme le SL2 : bâbord du loin vers le centre, puis tribord) ;
//     position « Mercator Humminbird » ; profondeur, vitesse, cap convertis dans les unités du SL2 ;
//   - Garmin .RSD : entête à structure variable (CRC), enregistrements (CRC de l'entête, des données et du bloc de
//     fin, vérifiés par défaut) ; position en demi-cercles ; SideVü -> voie 5, DownVü -> 2, 2D -> 0 ou 1.
// Les octets d'origine de chaque trame (entêtes, champs inconnus compris) restent lisibles par Header().
//
// T19g : XTF (Triton Imaging, aujourd'hui EIVA / Exail) et JSF (EdgeTech), sonars remorqués ou fixés à la coque
// (détail dans SonarLogXtf.cpp et SonarLogJsf.cpp, hypothèses dans docs/DECISIONS.md) :
//   - un ping latéral (bâbord + tribord) -> une trame de la voie 5 (latéral combiné), paire de la fréquence la plus
//     basse ; autres paires -> voies 500 + rang ; autres voies (sondeur de sédiments…) -> voies 100 + n° (XTF) ou
//     1000 + 2 × sous-système + voie (JSF), code C2 255 ;
//   - échantillons de 16 bits ou plus ramenés à 8 bits sur une échelle logarithmique (1/16 d'octave par niveau,
//     environ 0,38 dB ; 96 dB en tout) : niveau = 16·log2(amplitude) + référence (SetLevelOffset ; par défaut
//     choisie à l'ouverture : 99,5e centile des 200 premiers enregistrements du latéral au niveau 240) ; 8 bits :
//     tels quels ; au-delà de 32 767 échantillons par bord, maximum par groupes ;
//   - position en degrés (XTF NavUnits 3 ; JSF minutes × 10 000) rangée en demi-cercles (posCode 2) ;
//     coordonnées projetées non lues (remarque) ; profondeur sous le transducteur = hauteur du capteur au-dessus
//     du fond ; ni l'un ni l'autre format n'a de somme de contrôle (marques et tailles contrôlées).
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace bathycore::sonar {

// Codes de voie du contrat C2 (§ 2) ; numéros Lowrance 0 à 5 gardés, les autres -> 255
constexpr uint8_t kChanPrimary = 0, kChanSecondary = 1, kChanDownScan = 2, kChanSideLeft = 3, kChanSideRight = 4,
                  kChanSideComposite = 5, kChanUnknown = 255;

// Drapeaux des trames (sllib, SL2 et SL3)
constexpr uint16_t kFlagGpsSpeed = 0x0002, kFlagTemperature = 0x0004, kFlagPosition = 0x0010,
                   kFlagWaterSpeed = 0x0040, kFlagTrack = 0x0080, kFlagHeading = 0x0100, kFlagAltitude = 0x0200;

constexpr double kLowranceRadius = 6356752.3142;  // rayon polaire WGS84 (Mercator Lowrance)
constexpr double kHumminbirdRadius = 6378388.0;   // sphère du « Mercator Humminbird » (PING-Mapper, HydroSim)
constexpr double kHumminbirdLatFactor = 1.0067642927;  // correction de latitude du Mercator Humminbird

// Formats de journal (SonarLog::Format)
constexpr int kFormatSl2 = 2, kFormatSl3 = 3, kFormatHumminbird = 10, kFormatRsd = 20, kFormatXtf = 30,
              kFormatJsf = 40;
// Référence des niveaux 8 bits des échantillons XTF / JSF de 16 bits ou plus (SonarLog::SetLevelOffset)
constexpr int kLevelAuto = -100000;

// Codage de la position d'une trame (SonarFrame::posCode)
constexpr uint8_t kPosLowrance = 0,    // Mercator sphérique Lowrance (m)
    kPosHumminbird = 1,                // Mercator Humminbird (m)
    kPosSemicircles = 2;               // demi-cercles Garmin (2^31 = 180°) : east = longitude, north = latitude
double PositionLon(uint8_t posCode, int32_t east);   // degrés WGS84
double PositionLat(uint8_t posCode, int32_t north);

// Code de voie C2 d'un numéro de voie du journal
uint8_t ChanCode(uint16_t logChannel);
// Fréquence (kHz) d'un code de fréquence Lowrance ; NaN si inconnu. Codes 7 à 10 (CHIRP) : milieu de la bande.
double FreqKHzOfCode(uint8_t code);

struct SonarFrame {
  long long pos = 0;            // position de la trame dans le fichier
  uint32_t size = 0;            // taille de la trame (entête + échantillons)
  long long dataPos = 0;        // position des échantillons : fin de trame − samples
  uint16_t samples = 0;         // taille des échantillons (octets)
  bool truncated = false;       // dernière trame coupée par la fin du fichier (entête lisible, échantillons non)
  uint16_t channel = 0;         // numéro de voie du journal
  uint8_t chan = kChanUnknown;  // code de voie C2
  uint32_t index = 0;           // numéro de la trame dans sa voie
  float upperFt = 0, lowerFt = 0;  // limites haute et basse de l'image (pieds)
  uint8_t freqCode = 255;       // code de fréquence Lowrance (255 : inconnu)
  uint32_t date = 0;            // secondes UTC (sens sûr pour la 1re trame seulement)
  float depthFt = 0;            // profondeur sous le transducteur (pieds ; 0 : fond non trouvé)
  float keelFt = 0;             // décalage de quille (pieds ; SL2 seulement, 0 en SL3)
  float gpsSpeedKn = 0;         // vitesse GPS (nœuds)
  float tempC = 0;              // température de l'eau (°C)
  int32_t east = 0, north = 0;  // Mercator sphérique Lowrance (m) ; 0, 0 : pas de position
  float waterSpeedKn = 0;       // vitesse surface (nœuds)
  float cogRad = 0;             // route fond (radians)
  float altitudeFt = 0;         // altitude GPS (pieds)
  float headingRad = 0;         // cap (radians ; 0 sans compas)
  uint16_t flags = 0;           // drapeaux kFlag…
  int32_t timeMs = 0;           // ms depuis l'ouverture du journal
  // T19f : autres formats (valeurs par défaut pour les SL2 / SL3)
  uint8_t posCode = kPosLowrance;  // codage de east / north
  uint32_t freqHz = 0;          // fréquence donnée par le journal (Hz ; 0 : code Lowrance freqCode)
  uint8_t file = 0;             // fichier de la trame (Humminbird : n° du .SON dans SonarLog::DataFiles())
  // T19g, XTF et JSF (split = true) : sidePos = entête de la voie de chaque bord (XTF : entête de voie de 64
  // octets ; JSF : message de 16 + 240 octets), sideData = ses échantillons, sideSamples = échantillons rendus par
  // bord (après décalage de la fenêtre et regroupement) ; sideFile 0 présent, 255 absent. Voie seule (sondeur de
  // sédiments…) : split = false, bord 0.
  // Latéral Humminbird : bâbord [0] et tribord [1] lus dans deux .SON (samples = 2 × max des deux, bord le plus
  // court complété par des 0 ; voir SonarLog::Samples). sideFile = 255 : bord absent.
  bool split = false;
  uint8_t sideFile[2] = {255, 255};
  long long sidePos[2] = {-1, -1};      // entête du ping de chaque bord
  long long sideData[2] = {-1, -1};     // échantillons de chaque bord
  uint16_t sideSamples[2] = {0, 0};
  // T19g (A-VALIDER Q63 b) : east / north = position du **capteur** (XTF, JSF ; poisson ou transducteur), pas celle
  // du GPS de l'écran ; XTF : position du navire en plus (même codage ; 0, 0 : absente), prise par le recalage
  bool sensorPos = false;
  int32_t shipEast = 0, shipNorth = 0;

  bool HasPosition() const { return east != 0 || north != 0; }
  bool HasShipPosition() const { return shipEast != 0 || shipNorth != 0; }
  double ShipLon() const;
  double ShipLat() const;
  double Lon() const;           // degrés WGS84
  double Lat() const;
  double DepthM() const;        // m sous le transducteur ; NaN si fond non trouvé ou invalide
  double UpperM() const { return upperFt * 0.3048; }
  double LowerM() const { return lowerFt * 0.3048; }
  double FreqKHz() const { return freqHz ? freqHz / 1000.0 : FreqKHzOfCode(freqCode); }
  double GpsSpeedMs() const { return gpsSpeedKn * (1852.0 / 3600.0); }
  double WaterSpeedMs() const { return waterSpeedKn * (1852.0 / 3600.0); }
};

// T19f : un journal Humminbird est désigné par son .DAT, ses données sont dans le dossier du même nom.
// Humminbird ? (.DAT de 64, 96 ou 100 octets commençant par 0xC0 à 0xC3, ou balises « <NumberOfPings=… » des Onix)
bool IsHumminbirdDat(const std::string& path);
// Fichiers d'un journal : le journal ; Humminbird : le .DAT puis les .SON et .IDX de son dossier, rangés par nom
std::vector<std::string> SonarLogFiles(const std::string& path);
// Empreinte SHA-256 (hexadécimal) : celle du fichier (SL2, SL3, RSD : comme util::Sha256::OfFile) ; Humminbird :
// celle du texte « <nom>\t<empreinte>\n » de chaque fichier de SonarLogFiles ; vide si un fichier est illisible
std::string SonarLogSha256(const std::string& path);
// Taille totale des fichiers du journal (octets ; -1 si le journal est illisible)
long long SonarLogSize(const std::string& path);

// Raison de la fin de lecture
enum class LogEnd {
  kNone,        // lecture en cours
  kEnd,         // fin du fichier, à la limite d'une trame
  kTruncated,   // fin du fichier au milieu d'une trame (entête ou échantillons incomplets)
  kBadOffset,   // position de trame inattendue (fichier abîmé ou format inconnu)
  kBadSize,     // taille de trame plus petite que l'entête
  kReadError,   // lecture impossible
  kCancelled,   // index annulé
  kBadChecksum, // somme de contrôle fausse (Garmin .RSD)
  kBadRecord,   // enregistrement illisible (marque ou structure inattendue ; Humminbird, Garmin, XTF, JSF)
};

struct HumminbirdState;
struct RsdState;
struct XtfState;
struct JsfState;

class SonarLog {
 public:
  using ProgressFn = std::function<void(float /*0..1*/)>;

  SonarLog();
  ~SonarLog();
  SonarLog(const SonarLog&) = delete;
  SonarLog& operator=(const SonarLog&) = delete;

  // Ouvre le journal et lit son entête ; messages « Impossible d'ouvrir <chemin> » ou « Journal sonar non
  // reconnu (formats SL2, SL3, Humminbird, Garmin RSD, XTF,
  // EdgeTech JSF) » (traduits par util::Tr). Humminbird : chemin du .DAT
  // (dossier des .SON à côté). XTF et JSF reconnus par leur contenu (T19g).
  bool Open(const std::string& path, std::string& err);
  void Close();
  bool IsOpen() const { return format_ != 0; }
  int Format() const { return format_; }  // kFormat… : 2 SL2, 3 SL3, 10 Humminbird, 20 Garmin RSD, 30 XTF, 40 JSF
  const char* Kind() const;               // « SL2 », « SL3 », « Humminbird », « RSD », « XTF », « JSF »
  // Variante : SL2 / SL3 : vide ; Humminbird : « 9xx », « helix », « solix », « onix » ; RSD : vide
  const std::string& Variant() const { return variant_; }
  // SL : version ; Humminbird : taille de l'entête de ping ; RSD : version ; XTF : format du fichier (123) ; JSF :
  // version du protocole du premier message
  int Version() const { return version_; }
  int BlockSize() const { return block_; }
  long long FileSize() const { return total_; }  // octets lus en tout (Humminbird : somme des .SON)
  // Vérification des sommes de contrôle (Garmin .RSD) : oui par défaut ; à régler avant Open
  void SetVerifyChecksums(bool on) { verify_ = on; }
  // XTF, JSF : référence des niveaux 8 bits des échantillons de 16 bits ou plus (niveau = 16·log2(amplitude) +
  // référence, borné à 1..255 ; amplitude nulle : 0) ; kLevelAuto (défaut) : choisie à l'ouverture ; à régler avant
  // Open. LevelOffset() : référence retenue.
  void SetLevelOffset(int off) { levelWanted_ = off; }
  int LevelOffset() const { return levelOff_; }
  // Fichiers de données (SL, RSD : le journal ; Humminbird : les .SON, rangés par nom)
  const std::vector<std::string>& DataFiles() const { return dataFiles_; }
  // Détail de la fin de lecture ou remarques (fichier, octet ; .SON absent, .IDX différent…), en français traduit ;
  // vide si rien à signaler
  const std::string& EndDetail() const { return endDetail_; }
  const std::vector<std::string>& Notes() const { return notes_; }

  // --- lecture ping par ping, dans l'ordre du fichier
  void Rewind();
  // Trame suivante ; false à la fin (End() en donne la raison). Une dernière trame coupée est rendue avec
  // truncated = true, puis la lecture s'arrête.
  bool Next(SonarFrame& fr);
  LogEnd End() const { return end_; }
  long long Position() const;  // octets lus (SL, RSD : position de la prochaine trame)

  // Échantillons d'une trame complète (nullptr si illisibles) ; pointeur valable jusqu'au prochain appel de
  // Next, Samples ou Bytes. Ordre : celui du journal (latéral combiné : bâbord du loin vers le centre, puis
  // tribord du centre vers le loin).
  // Latéral Humminbird : bâbord retourné (du loin vers le centre) puis tribord, n = samples / 2 par bord.
  const uint8_t* Samples(const SonarFrame& fr);
  // Octets du fichier du journal (SL2, SL3, RSD ; nullptr pour Humminbird, à plusieurs fichiers)
  const uint8_t* Bytes(long long pos, size_t n);
  // Octets d'origine de l'entête d'une trame (SL : entête ; Humminbird : entête étiqueté du ping, side 1 : tribord ;
  // RSD : entête d'enregistrement, CRC et début des données jusqu'aux échantillons ; XTF : entête de la voie du
  // bord (64 octets ; l'entête du ping, 256 octets, est à fr.pos) ; JSF : message du bord, 16 + 240 octets) ;
  // nullptr si illisible
  const uint8_t* Header(const SonarFrame& fr, size_t& n, int side = 0);

  // --- index : toutes les trames complètes, accès par voie et par heure
  bool BuildIndex(std::string& err, const ProgressFn& progress = nullptr, const std::atomic<bool>* cancel = nullptr);
  const std::vector<SonarFrame>& Frames() const { return frames_; }
  std::vector<uint16_t> Channels() const;  // numéros de voie du journal présents, croissants
  // Indices (dans Frames()) des trames d'une voie, dans l'ordre du fichier ; vide si la voie est absente
  const std::vector<uint32_t>& ChannelFrames(uint16_t channel) const;
  // Indice (dans Frames()) de la trame de la voie la plus proche de l'heure relative t (ms) ; -1 si aucune.
  // Heures supposées croissantes dans chaque voie (cas des journaux).
  long long Nearest(uint16_t channel, int32_t timeMs) const;

  // Date de la première trame (secondes UTC, 0 : inconnue) ; heure absolue d'une trame : date de la 1re trame
  // + heure relative (comme l'import de BathyView). -1 si la date est inconnue.
  uint32_t StartDate() const { return startDate_; }
  long long UtcUs(const SonarFrame& fr) const;

 private:
  const uint8_t* At(long long pos, size_t need);

  bool OpenLowrance(const std::string& path, std::string& err);
  bool NextLowrance(SonarFrame& fr);
  bool OpenHumminbird(const std::string& path, std::string& err);
  bool NextHumminbird(SonarFrame& fr);
  const uint8_t* SamplesHumminbird(const SonarFrame& fr);
  const uint8_t* HeaderHumminbird(const SonarFrame& fr, size_t& n, int side);
  bool OpenRsd(const std::string& path, std::string& err);
  bool NextRsd(SonarFrame& fr);
  bool OpenXtf(const std::string& path, std::string& err);
  bool NextXtf(SonarFrame& fr);
  const uint8_t* SamplesXtf(const SonarFrame& fr);
  bool OpenJsf(const std::string& path, std::string& err);
  bool NextJsf(SonarFrame& fr);
  const uint8_t* SamplesJsf(const SonarFrame& fr);
  bool OpenFileForBlocks(const std::string& path, std::string& err);
  void Stop(LogEnd why, const std::string& detail);

  std::FILE* f_ = nullptr;
  int format_ = 0, version_ = 0, block_ = 0;
  std::string variant_, endDetail_;
  std::vector<std::string> notes_, dataFiles_;
  bool verify_ = true;
  std::unique_ptr<HumminbirdState> hum_;
  std::unique_ptr<RsdState> rsd_;
  std::unique_ptr<XtfState> xtf_;
  std::unique_ptr<JsfState> jsf_;
  int levelWanted_ = kLevelAuto, levelOff_ = 0;
  std::vector<uint8_t> side_;  // latéral Humminbird réuni ; XTF, JSF : échantillons ramenés à 8 bits
  long long total_ = 0;
  std::vector<uint8_t> buf_;
  long long base_ = -1, have_ = 0;  // buf_[0..have_) = fichier[base_..base_+have_)
  long long pos_ = 8;
  LogEnd end_ = LogEnd::kNone;
  uint32_t startDate_ = 0;
  bool startSeen_ = false;
  std::vector<SonarFrame> frames_;
  std::map<uint16_t, std::vector<uint32_t>> byChannel_;
};

}  // namespace bathycore::sonar
