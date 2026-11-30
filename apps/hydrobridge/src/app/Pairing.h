// OpenBathy - HydroBridge : appairage des appareils qui commandent le service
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

// Appairage (A-VALIDER Q5, Q17, Q24) : lecture libre, commandes réservées aux appareils appairés.
//  - code de 6 chiffres tiré au hasard au premier lancement, rangé seul dans « appairage-code.txt » du dossier de
//    configuration (lisible par SSH ou sur la carte SD d'un Raspberry Pi ; un code de 6 chiffres écrit là à la main
//    est accepté) ; gardé jusqu'à ce qu'on en demande un nouveau ;
//  - code juste : l'appareil reçoit un jeton aléatoire (256 bits, hexadécimal) ; seule son empreinte SHA-256 est
//    gardée (« appairage.json » : identifiant, nom, empreinte, date) ; valable jusqu'à sa révocation ; un nouveau
//    code ne révoque pas les appareils déjà appairés ;
//  - après `maxTries` (5) codes faux, plus aucun essai accepté pendant `blockNs` (60 s), pour tous les appareils.
// Sûr entre fils.
#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace hb::app {

struct PairedDevice {
  std::string id;         // UUID
  std::string name;       // donné à l'appairage (« Appareil 1 »…)
  std::string tokenHash;  // SHA-256 du jeton, hexadécimal
  int64_t addedUs = 0;    // µs UTC
};

class Pairing {
 public:
  enum class Result { Ok, Wrong, Blocked };

  // Lit (ou crée) le code et la liste des appareils du dossier `dir` ; false et `err` sinon
  bool load(const std::string& dir, std::string& err);
  void setLimits(int maxTries, int64_t blockNs);

  std::string code() const;
  std::string codePath() const;
  // Nouveau code (écrit dans le fichier) ; les appareils appairés le restent
  bool newCode(std::string& err);

  // Code saisi ; `nowMono` : heure monotone (ns). Ok : appareil ajouté, `token` à rendre à l'appareil (une fois)
  Result pair(const std::string& code, const std::string& name, int64_t nowMono, PairedDevice& dev,
              std::string& token, std::string& err);
  // Jeton connu : appareil (si `dev`)
  bool check(const std::string& token, PairedDevice* dev = nullptr) const;
  bool unpair(const std::string& id, std::string& err);
  std::vector<PairedDevice> devices() const;
  // Secondes restantes de blocage (0 : essais acceptés)
  int blockedSeconds(int64_t nowMono) const;

 private:
  bool saveDevices(std::string& err) const;
  mutable std::mutex m_;
  std::string dir_;
  std::string code_;
  std::vector<PairedDevice> devices_;
  int maxTries_ = 5;
  int64_t blockNs_ = 60LL * 1000000000LL;
  int wrong_ = 0;
  int64_t blockedUntil_ = 0;
  bool blocked_ = false;
};

// Code de 6 chiffres tiré au hasard
std::string RandomCode();
// Jeton de 64 chiffres hexadécimaux tiré au hasard
std::string RandomToken();

}  // namespace hb::app
