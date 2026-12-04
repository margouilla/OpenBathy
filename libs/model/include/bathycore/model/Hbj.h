// bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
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

// Journal de session .hbj (contrat C2 v0.4, § 2 et § 6 ; version du format : G3).
// Fichier binaire petit-boutien en ajout seul : un entête, puis des enregistrements de taille fixe
// (36 octets, ou 52 avec les attributs de fond). Lu et écrit octet par octet (aucune copie de
// structure), fichiers ouverts par bathycore::util (chemins UTF-8, positions 64 bits).
// Partie bathycore::model, propriétaire : HydroBridge (architecture § 8.1).
#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace bathycore::model {

// État d'une sonde (§ 6.4, bits 0–1).
enum class SoundingState : uint8_t { Valid = 0, Doubtful = 1, Rejected = 2, Interpolated = 3 };

// Valeurs « absent » des champs facultatifs.
constexpr float kNoValue = std::numeric_limits<float>::quiet_NaN();
constexpr uint8_t kFixUnknown = 255;   // code fix absent (le code 0 veut dire « aucun fix »)
constexpr uint16_t kFkhzUnknown = 0;
constexpr uint8_t kChanUnknown = 255;
constexpr uint16_t kStreamMax = 4095;
constexpr uint8_t kFixMax = 15;

// Sonde : produit final du traitement (contrat § 2, « Sonde »), tel que le porte le .hbj.
struct Sounding {
  int64_t t_us = 0;          // temps corrigé de l'émission, µs UTC
  double lat = 0, lon = 0;   // empreinte, degrés WGS84
  float z = 0;               // profondeur (m, positive vers le bas), référence : HbjHeader::zrefDatum
  float tvu = kNoValue;      // incertitude verticale (m)
  float thu = kNoValue;      // incertitude horizontale (m, 95 %, S-44) ; enregistrements de 56 octets (C2 v0.13)
  SoundingState state = SoundingState::Valid;
  bool simulated = false;    // donnée simulée (HydroSim)
  bool deadReckoning = false;  // position à l'estime
  bool replay = false;
  bool edited = false;       // état forcé par l'utilisateur
  uint16_t stream = 0;       // flux, 0 à 4095
  uint8_t fix = kFixUnknown; // code de qualité du fix (§ 2 bis), 0 à 15
  float bi = kNoValue;       // intensité du fond (dB, relative)
  float e1 = kNoValue;       // énergie du 1er écho (indice)
  float e2 = kNoValue;       // énergie du 2e écho (indice)
  uint16_t f_khz = kFkhzUnknown;
  uint8_t chan = kChanUnknown;  // voie (0 primaire, 1 secondaire, 2 downscan…)
};

// Masque des champs présents (§ 6.3).
namespace mask {
constexpr uint32_t kTvu = 1u << 0, kFix = 1u << 1, kBi = 1u << 2, kE1 = 1u << 3, kE2 = 1u << 4,
                   kFkhz = 1u << 5, kChan = 1u << 6, kThu = 1u << 7;
constexpr uint32_t kExtension = kBi | kE1 | kE2 | kFkhz | kChan;  // demande des enregistrements de 52 octets
constexpr uint32_t kAll = 0xFFu;
}  // namespace mask

constexpr uint16_t kHbjVersion = 1;
constexpr uint16_t kRecordBase = 36;
constexpr uint16_t kRecordExtended = 52;
constexpr uint16_t kRecordThu = 56;  // thu (octets 52 à 55, bit 7 du masque)
constexpr uint32_t kHeaderFixed = 40;

// Entête (§ 6.1).
struct HbjHeader {
  uint16_t version = kHbjVersion;
  uint16_t recordSize = 0;   // calculé par l'écrivain (36, 52, ou 56 avec thu) ; lu tel quel
  uint32_t headerSize = 0;   // calculé par l'écrivain (multiple de 8)
  uint32_t fieldMask = 0;
  bool simulated = false;    // drapeau 0
  bool zrefDatum = false;    // drapeau 1 : z réduite au zéro (sinon sous la surface)
  std::array<uint8_t, 16> session{};  // UUID de la session
  std::string json;          // bloc JSON, texte UTF-8 fourni par l'appelant / rendu tel quel
};

// Écriture d'un journal. L'appelant appelle flush() (HydroBridge : chaque seconde).
// Ordre (G5, contrat § 6.5) : dans un même flux, t croissant ou égal ; les flux peuvent s'entremêler.
// Un lot qui ferait reculer t dans un flux est refusé en entier (rien n'est écrit, `err` détaille) ;
// lastTime() permet à l'appelant de filtrer avant d'écrire et de compter ses refus.
class HbjWriter {
 public:
  HbjWriter() = default;
  HbjWriter(const HbjWriter&) = delete;
  HbjWriter& operator=(const HbjWriter&) = delete;
  ~HbjWriter();

  // Crée le fichier (chemin UTF-8) et écrit l'entête une fois. version, recordSize et headerSize de
  // `header` sont ignorés (calculés). false + `err` si le fichier ne peut être créé.
  bool create(const std::string& path, const HbjHeader& header, std::string& err);
  // Ajoute un lot ; rien n'est écrit si une sonde est invalide (flux > 4095, fix > 15 avec le bit fix,
  // t antérieur à la sonde précédente du même flux, dans le lot ou déjà écrite).
  bool append(const Sounding* soundings, size_t count, std::string& err);
  bool append(const std::vector<Sounding>& soundings, std::string& err) {
    return append(soundings.data(), soundings.size(), err);
  }
  bool flush(std::string& err);
  bool close(std::string& err);

  bool isOpen() const { return f_ != nullptr; }
  const HbjHeader& header() const { return header_; }
  uint64_t count() const { return count_; }
  // Temps de la dernière sonde écrite du flux ; vide si le flux n'a encore rien écrit.
  std::optional<int64_t> lastTime(uint16_t stream) const;

 private:
  std::FILE* f_ = nullptr;
  HbjHeader header_;
  uint64_t count_ = 0;
  std::vector<uint8_t> buf_;
  std::vector<int64_t> last_;  // par flux (0 à 4095) ; kNoTime = rien d'écrit
  static constexpr int64_t kNoTime = std::numeric_limits<int64_t>::min();
};

// Lecture d'un journal, complet ou en cours d'écriture. L'ordre n'est pas contrôlé à la lecture :
// un lecteur qui a besoin de l'ordre global trie lui-même (G5).
// Champ absent (G4) : bit du masque à 0 ⇒ inconnu quels que soient ses octets : NaN, f_khz 0,
// fix et chan 255.
class HbjReader {
 public:
  HbjReader() = default;
  HbjReader(const HbjReader&) = delete;
  HbjReader& operator=(const HbjReader&) = delete;
  ~HbjReader();

  // Ouvre et contrôle l'entête (signature, version G3, tailles). false + `err` (message clair) si refusé.
  bool open(const std::string& path, std::string& err);
  void close();
  bool isOpen() const { return f_ != nullptr; }

  const HbjHeader& header() const { return header_; }
  // Enregistrements complets ; un dernier enregistrement incomplet est ignoré.
  uint64_t count() const { return count_; }
  // Recompte après croissance du fichier (journal en cours d'écriture) ; rend le nouveau nombre.
  uint64_t refresh();

  bool read(uint64_t index, Sounding& out, std::string& err);
  // Lit au plus `n` sondes à partir de `first` (moins en fin de fichier) ; `out` est remplacé.
  bool read(uint64_t first, size_t n, std::vector<Sounding>& out, std::string& err);

 private:
  std::FILE* f_ = nullptr;
  HbjHeader header_;
  uint64_t fileSize_ = 0;
  uint64_t count_ = 0;
  std::vector<uint8_t> buf_;
};

// Journaux d'une même session (HydroBridge ouvre un fichier suivant quand un sondeur apparaît) : « x.hbj » puis
// « x_2.hbj », « x_3.hbj »… tant qu'ils existent (chemins UTF-8).
std::vector<std::string> HbjWithFollowers(const std::string& first);
// Nom « …_<n>.hbj » (n de 2 à 999999, sans zéro en tête) : journal suivant d'une session ; « …_<session8>.hbj »
// dont la session commence par 8 chiffres n'en est pas un
bool IsHbjFollower(const std::string& name);

// Codage d'un enregistrement (exposé pour les essais) : `rec` a `recordSize` octets.
void EncodeRecord(const Sounding& s, uint32_t fieldMask, uint16_t recordSize, uint8_t* rec);
void DecodeRecord(const uint8_t* rec, uint32_t fieldMask, uint16_t recordSize, Sounding& s);

}  // namespace bathycore::model
