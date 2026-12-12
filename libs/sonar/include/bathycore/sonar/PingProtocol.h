// OpenBathy - libs/sonar : protocole Ping de Blue Robotics (sondeur Ping 1D, sonar latéral Cerulean Omniscan 450)
// Copyright (C) 2026 Marcaurelio Franzetti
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

// T19c. Écrit d'après la description publique du protocole (interopérabilité) : rien n'est repris de
// bluerobotics/ping-protocol ni de ping-cpp (aucune licence publiée) ; ping-python (MIT) sert seulement de lecture
// croisée hors du dépôt. Les formats des charges ont été vérifiés contre l'encodeur de HydroSim (HS-1).
//
// Trame (petit-boutienne) :
//   'B' 'R'  longueur de la charge (u16)  identifiant du message (u16)  source (u8)  destination (u8)
//   charge  somme de contrôle (u16) = somme de tous les octets qui précèdent, modulo 65 536
//
// Messages lus (charges petit-boutiennes) :
//   3     ascii_text          texte (toute la charge)
//   4     device_information  u8 × 6 : type, révision, version majeure, mineure, correctif, réservé
//   5     protocol_version    u8 × 4 : majeure, mineure, correctif, réservé
//   1211  distance_simple     u32 distance (mm), u8 confiance (%)
//   1212  distance            u32 distance (mm), u16 confiance (%), u16 durée d'émission (µs), u32 n° de ping,
//                             u32 début de l'échelle (mm), u32 longueur de l'échelle (mm), u32 gain  (24 octets)
//   1300  profile             les champs de 1212, puis u16 nombre de points et les points (u8)
//   2197  os_ping_params      u32 début (mm), u32 longueur (mm), u32 ms par ping, f32 réservé × 2,
//                             f32 durée d'impulsion (%), f32 durée du filtre (%), i16 gain, u16 nombre de points,
//                             u8 marche, u8 réservé × 3  (36 octets)
//   2198  os_mono_profile     u32 n° de ping, u32 début (mm), u32 longueur (mm), u32 heure (ms), u32 fréquence (Hz),
//                             u16 gain, u16 nombre de points, u16 célérité (dm/s), u8 voie, u8 réservé,
//                             f32 durée d'impulsion (s), f32 gain analogique, f32 puissance max (dB), f32 min (dB),
//                             f32 cap du transducteur (°), f32 cap du véhicule (°)  (52 octets), puis les points
//                             (le reste de la charge, sans compte en tête)
// Tout autre message est lu (trame contrôlée), compté par identifiant et gardé brut, sans être interprété.
//
// Hypothèses de HydroSim non publiées par Cerulean, réglables (PingDecoderOptions) : points de os_mono_profile en
// u16 (0 = puissance min, 65 535 = max) ; voie 0 = bâbord ; cap du transducteur −90 (bâbord) / +90 (tribord).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "bathycore/sonar/BottomAttributes.h"
#include "bathycore/sonar/LiveSideScan.h"

namespace bathycore::sonar {

// Identifiants des messages lus
constexpr uint16_t kPingAsciiText = 3;
constexpr uint16_t kPingDeviceInformation = 4;
constexpr uint16_t kPingProtocolVersion = 5;
constexpr uint16_t kPingDistanceSimple = 1211;
constexpr uint16_t kPingDistance = 1212;
constexpr uint16_t kPingProfile = 1300;
constexpr uint16_t kOsPingParams = 2197;
constexpr uint16_t kOsMonoProfile = 2198;

constexpr size_t kPingHeaderSize = 8;
constexpr size_t kPingChecksumSize = 2;
constexpr size_t kPingMaxPayload = 0xFFFF;

// Nom d'un message lu (« distance », « os_mono_profile »…) ; nullptr : message non interprété
const char* PingMessageName(uint16_t id);

// Somme de contrôle du protocole : somme des octets modulo 65 536
uint16_t PingChecksum(const uint8_t* data, size_t size);
// Trame complète (essais ; commandes à l'appareil plus tard)
std::vector<uint8_t> PingEncodeFrame(uint16_t id, const uint8_t* payload, size_t size, uint8_t src = 0,
                                     uint8_t dst = 0);

// Trame lue : pointeurs dans les octets donnés
struct PingFrameView {
  const uint8_t* data = nullptr;  // de 'B' à la somme de contrôle comprise
  size_t size = 0;
  uint16_t id = 0;
  uint8_t src = 0, dst = 0;
  const uint8_t* payload = nullptr;
  size_t payloadSize = 0;
  bool checksumOk = false;
};
// `data` est-il exactement une trame (« BR », longueur juste) ? `f` rempli, somme vérifiée ou non (checksumOk)
bool PingParseFrame(const uint8_t* data, size_t size, PingFrameView& f);

// ---- découpage du flux --------------------------------------------------------------------------------------------

struct PingFramerOptions {
  bool verifyChecksum = true;          // règle du dépôt ; false : trame à somme fausse rendue quand même (marquée)
  size_t maxPayload = kPingMaxPayload;  // longueur annoncée au-delà : aberrante, rejetée sans attendre la suite
};

struct PingFramerStats {
  uint64_t bytes = 0;         // octets reçus
  uint64_t frames = 0;        // trames rendues (somme juste ; ou fausse si la vérification est coupée)
  uint64_t badChecksum = 0;   // trames à somme fausse (écartées si la vérification est active)
  uint64_t badLength = 0;     // longueurs annoncées aberrantes (> maxPayload)
  uint64_t lostBytes = 0;     // octets hors trame : parasites, trames abîmées ou coupées
  uint64_t resyncs = 0;       // pertes de synchronisation : suites d'octets perdus entre deux trames
  uint64_t cutFrames = 0;     // trame commencée et non finie à la fin du flux
};

// Découpe un flux d'octets en trames. Le résultat ne dépend que des octets (pas de leur découpage en lectures) : une
// trame n'est rendue qu'entière et contrôlée ; après une trame abîmée, la recherche de « BR » reprend à l'octet
// suivant son début (une trame valide cachée dans une trame à longueur abîmée est retrouvée). Chaque octet reçu est
// rendu une fois, dans l'ordre, soit dans une trame, soit dans un morceau d'octets perdus.
class PingFramer {
 public:
  struct Piece {
    const uint8_t* data = nullptr;
    size_t size = 0;
    const PingFrameView* frame = nullptr;  // nullptr : octets perdus
  };
  using Sink = std::function<void(const Piece&)>;

  explicit PingFramer(const PingFramerOptions& o = PingFramerOptions()) : o_(o) {}
  void Push(const uint8_t* data, size_t size, const Sink& out);
  // Fin du flux (transport fermé) : ce qui reste est rendu en octets perdus ; trame commencée comptée coupée
  void Flush(const Sink& out);
  void Reset();
  const PingFramerStats& Stats() const { return st_; }
  const PingFramerOptions& Options() const { return o_; }

  static constexpr size_t kLostChunk = 4096;  // octets perdus rendus au plus par morceaux de cette taille

 private:
  void Process(const Sink& out);
  void Lose(size_t n, const Sink& out);
  void EmitLost(const Sink& out);

  PingFramerOptions o_;
  PingFramerStats st_;
  std::vector<uint8_t> buf_;
  size_t pos_ = 0;              // premier octet non traité de buf_
  std::vector<uint8_t> lost_;   // octets perdus pas encore rendus
  uint64_t absPos_ = 0;         // position dans le flux de buf_[pos_]
  uint64_t failedEnd_ = 0;      // fin (position dans le flux) de la dernière trame à somme fausse
  bool inLost_ = false;         // dans une suite d'octets perdus
};

// ---- messages -----------------------------------------------------------------------------------------------------

struct PingDistanceMsg {        // 1212, et tête de 1300
  uint32_t distanceMm = 0;
  uint16_t confidence = 0;      // %
  uint16_t transmitDurationUs = 0;
  uint32_t pingNumber = 0;
  uint32_t scanStartMm = 0, scanLengthMm = 0;
  uint32_t gainSetting = 0;
};
struct PingProfileMsg : PingDistanceMsg {  // 1300
  std::vector<uint8_t> data;
};
struct PingDistanceSimpleMsg {  // 1211
  uint32_t distanceMm = 0;
  uint8_t confidence = 0;
};
struct OsPingParamsMsg {        // 2197
  uint32_t startMm = 0, lengthMm = 0, msecPerPing = 0;
  float reserved1 = 0, reserved2 = 0;
  float pulseLenPercent = 0, filterDurationPercent = 0;
  int16_t gainIndex = 0;
  uint16_t numResults = 0;
  uint8_t enable = 0;
};
struct OsMonoProfileMsg {       // 2198
  uint32_t pingNumber = 0, startMm = 0, lengthMm = 0, timestampMs = 0, pingHz = 0;
  uint16_t gainIndex = 0, numResults = 0, sosDmps = 0;
  uint8_t channel = 0, reserved = 0;
  float pulseDurationS = 0, analogGain = 0, maxPwrDb = 0, minPwrDb = 0;
  float transducerHeadingDeg = 0, vehicleHeadingDeg = 0;
  std::vector<uint16_t> pwr;    // num_results points, du plus près au plus loin (u8 élargis si pwrBits = 8)
};
struct PingDeviceInfoMsg {      // 4
  uint8_t deviceType = 0, revision = 0, major = 0, minor = 0, patch = 0;
};
struct PingProtocolVersionMsg {  // 5
  uint8_t major = 0, minor = 0, patch = 0;
};

// Lecture d'une charge ; false : taille incohérente (message illisible)
bool ReadPingDistance(const uint8_t* p, size_t n, PingDistanceMsg& m);
bool ReadPingProfile(const uint8_t* p, size_t n, PingProfileMsg& m);
bool ReadPingDistanceSimple(const uint8_t* p, size_t n, PingDistanceSimpleMsg& m);
bool ReadOsPingParams(const uint8_t* p, size_t n, OsPingParamsMsg& m);
// `pwrBits` : 16 (u16, hypothèse HydroSim) ou 8 ; les octets au-delà de num_results points sont ignorés
bool ReadOsMonoProfile(const uint8_t* p, size_t n, int pwrBits, OsMonoProfileMsg& m);
bool ReadPingDeviceInfo(const uint8_t* p, size_t n, PingDeviceInfoMsg& m);
bool ReadPingProtocolVersion(const uint8_t* p, size_t n, PingProtocolVersionMsg& m);

// ---- pings --------------------------------------------------------------------------------------------------------

// Ping de sondeur (Ping 1D) : forme prise par PingBottom (échantillons, échelle, profondeur de l'appareil)
struct PingEcho {
  uint16_t source = 0;          // message d'origine : 1300 (profil), 1212 ou 1211 (distance seule)
  bool hasPingNumber = false;   // 1211 n'en a pas
  uint32_t pingNumber = 0;
  // distance du fond sous le transducteur (m, référence : transducteur, positive vers le bas) ; NaN : fond non
  // trouvé (distance 0) ; la confiance est rendue telle quelle (jugée par les traitements)
  double distanceM = std::numeric_limits<double>::quiet_NaN();
  int confidence = 0;           // %
  int transmitDurationUs = -1;  // -1 : inconnu (1211)
  int64_t gainSetting = -1;
  double upperM = 0, lowerM = 0;  // échelle des échantillons (m sous le transducteur) ; 0, 0 sans profil
  std::vector<uint8_t> samples;   // profil : du haut de l'échelle vers le bas ; vide : distance seule
  double fKHz = 115;              // fréquence de l'appareil (réglage : Ping 1D 115 kHz)
  uint8_t chan = 0;               // code de voie C2 : primaire
  bool distanceMismatch = false;  // 1212 et 1300 du même ping en désaccord (le profil l'emporte)
};

// Fond et attributs d'un ping de sondeur reçu en direct (T19d) : même calcul que les journaux (PingBottom de
// BottomAttributes : fond lu sur le profil, contrôlé par la distance de l'appareil ; bi, e1, e2 de la voie primaire),
// valeurs brutes (bi = biRaw…, sans normalisation selon la profondeur, qui demande toute la voie). Sans profil :
// status kNoSamples ; sans fond (distance 0) : kNoDepth. `chan`, `fKHz`, `deviceM` du ping recopiés.
void EchoBottom(const PingEcho& e, const BottomOptions& o, BottomPing& out);

// Ping de sonar latéral (Omniscan 450) : bords réunis comme la voie 5 des journaux (bâbord du loin vers le centre,
// puis tribord du centre vers le loin), forme prise par LiveSideScan (ToLive)
struct PingSideScan {
  uint32_t pingNumber = 0;
  uint32_t timestampMs = 0;     // heure de l'appareil (ms, origine propre à l'appareil)
  double rangeM = 0;            // portée par bord (m)
  std::vector<uint8_t> samples;  // 2 × points par bord
  bool port = false, stbd = false;  // bords reçus (bord manquant : 0)
  bool resampled = false;           // bords d'échelles différentes ramenés à une même grille
  uint32_t freqHz = 0;
  double soundSpeedMps = 0;
  float vehicleHeadingDeg = std::numeric_limits<float>::quiet_NaN();
  float transducerHeadingDeg[2] = {std::numeric_limits<float>::quiet_NaN(),
                                   std::numeric_limits<float>::quiet_NaN()};  // bâbord, tribord
  float minPwrDb = 0, maxPwrDb = 0;
  // Ping pour LiveSideScan (pointe dans `samples` : garder ce ping en vie pendant Push) ; navigation à remplir
  LivePing ToLive(int64_t tUs) const;
};

enum class PingSideRule : uint8_t {
  kChannel,           // voie `portChannel` = bâbord, l'autre = tribord (hypothèse HydroSim : voie 0 = bâbord)
  kTransducerHeading  // cap du transducteur < 0 : bâbord, > 0 : tribord
};

struct PingDecoderOptions {
  int pwrBits = 16;  // points de os_mono_profile : 16 (u16, hypothèse HydroSim) ou 8
  PingSideRule side = PingSideRule::kChannel;
  int portChannel = 0;
  double echoFreqKHz = 115;  // fréquence du sondeur Ping 1D
};

struct PingDecoderStats {
  uint64_t messages = 0;                  // trames lues
  std::map<uint16_t, uint64_t> byId;      // identifiant → trames
  uint64_t unknown = 0;                   // messages non interprétés (gardés bruts)
  uint64_t unreadable = 0;                // messages connus de taille incohérente
  uint64_t echoPings = 0;                 // pings de sondeur rendus
  uint64_t echoProfiles = 0;              // … dont avec profil
  uint64_t echoNoBottom = 0;              // … dont sans fond
  uint64_t distanceMismatch = 0;          // 1212 et 1300 d'un même ping en désaccord
  uint64_t sidePings = 0;                 // pings latéraux rendus
  uint64_t sideIncomplete = 0;            // … dont avec un bord manquant
  uint64_t sideResampled = 0;             // … dont bords d'échelles différentes
  uint64_t sideUnknown = 0;               // profils mono dont le bord n'a pas pu être choisi (écartés)
  std::string text;                       // dernier ascii_text
  bool simulated = false;                 // ascii_text « SIMULATED » reçu (HydroSim) : données simulées
  bool hasDeviceInfo = false;
  PingDeviceInfoMsg deviceInfo;
  bool hasProtocolVersion = false;
  PingProtocolVersionMsg protocolVersion;
  bool hasParams = false;
  OsPingParamsMsg params;                 // derniers os_ping_params
  // dernier ping de sondeur (distance m, NaN : pas de fond) et latéral (portée, points par bord)
  double lastDistanceM = std::numeric_limits<double>::quiet_NaN();
  int lastConfidence = -1;
  double lastRangeM = 0;
  int lastSideSamples = 0;
};

// Messages → pings. Ping 1D : un 1212 est gardé jusqu'au message suivant ; un 1300 du même ping le remplace (le
// profil contient la distance) ; sinon il est rendu seul (distance sans profil). Omniscan : les profils mono d'un
// même n° de ping sont réunis ; un bord qui ne vient pas avant le ping suivant est rendu à 0.
class PingDecoder {
 public:
  using EchoSink = std::function<void(const PingEcho&)>;
  using SideSink = std::function<void(const PingSideScan&)>;
  struct Sinks {
    EchoSink echo;
    SideSink side;
  };
  explicit PingDecoder(const PingDecoderOptions& o = PingDecoderOptions()) : o_(o) {}
  void Frame(const PingFrameView& f, const Sinks& out);
  void Flush(const Sinks& out);  // pings en attente rendus
  void Reset();
  const PingDecoderStats& Stats() const { return st_; }

 private:
  void EmitEcho(PingEcho& e, const Sinks& out);
  void EmitSide(const Sinks& out);
  void FlushEcho(const Sinks& out);

  PingDecoderOptions o_;
  PingDecoderStats st_;
  bool echoPending_ = false;
  uint32_t echoMm_ = 0;  // distance du 1212 gardé, en mm reçus (comparée sans virgule flottante)
  PingEcho echo_;
  bool sidePending_[2] = {false, false};
  OsMonoProfileMsg side_[2];
};

// Découpage et décodage d'un flux, compteurs réunis (état d'une connexion, rejeu)
struct PingStreamStats {
  PingFramerStats framer;
  PingDecoderStats decoder;
};
class PingStream {
 public:
  explicit PingStream(const PingFramerOptions& f = PingFramerOptions(),
                      const PingDecoderOptions& d = PingDecoderOptions())
      : framer_(f), decoder_(d) {}
  // `piece` (facultatif) : chaque morceau du flux (trame ou octets perdus), avant ses pings
  void Push(const uint8_t* data, size_t size, const PingDecoder::Sinks& out,
            const PingFramer::Sink& piece = PingFramer::Sink());
  void Flush(const PingDecoder::Sinks& out, const PingFramer::Sink& piece = PingFramer::Sink());
  PingStreamStats Stats() const { return {framer_.Stats(), decoder_.Stats()}; }

 private:
  PingFramer framer_;
  PingDecoder decoder_;
};

}  // namespace bathycore::sonar
