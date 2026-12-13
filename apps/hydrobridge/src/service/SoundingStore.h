// OpenBathy - HydroBridge : sondes de la session (lots C2, journal .hbj, mémoire pour le rattrapage)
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

// Contrat C2 § 4.2, § 4.3, § 6 :
//  - lots par flux fermés toutes les `batchNs` (1 s) ou à 2 000 sondes ; `seq` à partir de 1, +1 par lot, par flux
//    et par session ;
//  - chaque lot est écrit d'un coup dans le journal `.hbj` de la session (bathycore/model) : ses enregistrements
//    sont contigus, un lot ancien se relit donc exactement (même `seq`, mêmes sondes) ;
//  - l'entête du `.hbj` n'est écrit qu'une fois et décrit les flux connus : un flux apparu ensuite ouvre le fichier
//    suivant de la session (`…_2.hbj`, contrat v0.6) ;
//  - les lots des `memoryNs` (10 min) dernières sont gardés en mémoire ; au-delà, relus dans le `.hbj` ;
//  - un index (flux, seq → fichier, premier enregistrement, nombre, temps) est gardé pour toute la session.
// Utilisé par le fil du service seulement (pas de verrou).
#pragma once

#include "bathycore/c2/Messages.h"
#include "bathycore/model/Hbj.h"
#include "process/DirectRecipe.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace hb::service {

struct StoreOptions {
  std::string dir;              // dossier du journal (UTF-8) ; doit exister
  std::string session;          // UUID texte de la session
  std::string hbVersion;
  std::string hydrosimSession;  // facultatif
  std::string recipe;           // identifiant de la recette (empreinte)
  std::string recipeJson;       // description de la recette (entête du .hbj)
  bool simulated = false;       // session simulée
  int64_t batchNs = 1000000000LL;
  int64_t memoryNs = 600LL * 1000000000LL;  // 10 min
  int64_t nameUs = 0;  // heure du nom du fichier (µs UTC) ; 0 : heure de création (rejeu : début de la session)
};

class SoundingStore {
 public:
  SoundingStore() = default;
  ~SoundingStore();
  SoundingStore(const SoundingStore&) = delete;
  SoundingStore& operator=(const SoundingStore&) = delete;

  bool open(const StoreOptions& o, std::string& err);
  // Sondes produites par la recette (un flux par sonde, ordre G5 déjà garanti) ; `streams` : flux connus
  void add(const std::vector<bathycore::model::Sounding>& s, const std::vector<process::RecipeStream>& streams,
           int64_t nowMono);
  // Ferme les lots dus (tous si `all`), les écrit dans le journal et rend leurs messages (texte JSON) dans l'ordre
  bool tick(int64_t nowMono, bool all, std::vector<std::string>& out, std::string& err);
  bool close(std::string& err);

  const std::string& session() const { return o_.session; }
  // Flux qui ont au moins un lot ; dernier seq de chaque flux
  std::map<int, int64_t> lastSeq() const;
  // Lots du flux à partir de `fromSeq` (inclus) ; ou, si `fromSeq` < 0, ceux dont la dernière sonde est à
  // `fromT` µs ou après. Rend [premier, dernier] seq (premier > dernier : rien)
  void range(int stream, int64_t fromSeq, int64_t fromT, int64_t& first, int64_t& last) const;
  // Message d'un lot pour un rejeu (`replay`: true, `req` si ≥ 0) ; vide si le lot n'existe pas ou est illisible
  std::string replayText(int stream, int64_t seq, int64_t req, std::string& err);

  std::string journalName() const;  // fichier en cours (nom seul)
  uint64_t records() const { return records_; }
  std::vector<std::string> journalFiles() const;  // chemins complets, dans l'ordre

 private:
  struct Batch {
    int64_t seq = 0;
    int64_t closeMono = 0;
    int64_t tLast = 0;
    size_t file = 0;
    uint64_t recStart = 0;
    uint32_t n = 0;
    bool simulated = false;
    std::unique_ptr<bathycore::c2::Soundings> mem;  // gardé `memoryNs`
  };
  struct Open {
    std::vector<bathycore::model::Sounding> s;
    int64_t openMono = 0;
  };
  bool writeBatch(int stream, std::vector<bathycore::model::Sounding>& s, int64_t now, std::string& out,
                  std::string& err);
  bool newFile(std::string& err);
  // Champs des messages d'un flux : fix, thu, tvu ; plus bi, e1, e2, f_khz, chan pour un flux à attributs (Ping 1D)
  uint32_t maskOf(int stream) const;
  static constexpr uint32_t kBaseMask =
      bathycore::model::mask::kFix | bathycore::model::mask::kThu | bathycore::model::mask::kTvu;
  struct StreamInfo {
    std::string sensor;
    uint8_t chan = 255;
    uint16_t fKHz = 0;
    bool attributes = false;
  };

  StoreOptions o_;
  bathycore::model::HbjWriter w_;
  std::string base_;  // chemin du premier fichier, sans « .hbj »
  std::vector<std::string> files_;
  std::map<int, StreamInfo> streamSensor_;  // flux décrits dans l'entête du fichier en cours
  std::map<int, StreamInfo> known_;         // tous les flux connus (capteur, voie, fréquence, attributs)
  std::map<int, Open> open_;
  std::map<int, std::vector<Batch>> batches_;  // par flux ; indice = seq − 1
  uint64_t records_ = 0;
  std::vector<std::unique_ptr<bathycore::model::HbjReader>> readers_;
  bool isOpen_ = false;
};

}  // namespace hb::service
