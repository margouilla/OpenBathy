// OpenBathy - HydroBridge : recette « direct » (sondes en direct à partir des phrases NMEA 0183)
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

// Première production de sondes (contrat C2 § 2, § 2 bis, § 3 ; conception § 13 B.9) :
//  - sondeur = connexion × émetteur NMEA (« SD »…) ; **un chemin par sondeur** : DPT dès qu'il en arrive un (le
//    plus complet), sinon DBT après `pathWindowNs` ; passage définitif à DPT s'il apparaît plus tard. Un flux C2 =
//    un sondeur × un chemin ; les autres phrases restent dans le brut seulement ;
//  - profondeur sous la surface (`zref = surface`) : immersion du transducteur réglée pour ce sondeur, sinon
//    décalage DPT positif ; sinon sous le transducteur, état « douteux » (A-VALIDER Q16 b) ;
//  - temps de la sonde = heure de réception de la phrase (horloge de la session du brut) ; latence de l'appareil :
//    plus tard (modèles d'horloge, V1) ;
//  - position interpolée entre les deux positions GNSS qui encadrent la sonde (RMC et GGA d'une même seconde
//    fusionnées), jamais extrapolée : la sonde attend la position suivante ; au-delà de `positionWaitNs`, dernière
//    position connue et état « douteux » ; positions trop espacées (`maxFixGapNs`) : la plus proche, « douteux » ;
//    aucune position : sonde écartée (comptée) (A-VALIDER Q16 c) ;
//  - qualité GNSS (§ 2 bis) : code fix de GGA, sinon mode RMC ; statut RMC « V » ⇒ au moins « douteux » ; 0 et 7
//    ⇒ « rejeté » ; 6 (estime) ⇒ « douteux » pendant `drMaxNs` puis « rejeté » ; 8 ⇒ source simulée ; la sonde
//    prend l'état le plus mauvais de ses sources ;
//  - simulé : session simulée, `$PHBSIM` vu sur la connexion du sondeur ou du GNSS, ou fix 8 ;
//  - ordre G5 dans chaque flux (t croissant ou égal) ; une sonde qui reculerait est comptée, jamais envoyée.
// Phrases à somme fausse ou absente : jamais utilisées (elles sont dans le brut).
// onSentence : fils des connexions ; poll et lectures d'état : fil du service. Toutes les méthodes sont sûres entre
// fils.
#pragma once

#include "bathycore/model/Hbj.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace hb::process {

struct RecipeOptions {
  bool sessionSimulated = false;
  int64_t pathWindowNs = 3000000000LL;    // choix du chemin d'un sondeur sans DPT
  int64_t positionWaitNs = 3000000000LL;  // attente de la position suivante
  int64_t maxFixGapNs = 3000000000LL;     // positions plus espacées : pas d'interpolation
  int64_t drMaxNs = 10000000000LL;        // estime : « douteux » puis « rejeté » (§ 2 bis, dr_max_s = 10 s)
  int64_t gnssSilenceNs = 3000000000LL;   // récepteur choisi muet : un autre est pris s'il y en a
  // immersion du transducteur (m, positive vers le bas) : clé « connexion/émetteur » (ex. « sonde/SD ») ou
  // « connexion »
  std::map<std::string, double> transducerDepth;
};

// Connexion vue par la recette (même ordre que les connexions de l'acquisition)
struct RecipeSource {
  std::string name;       // nom de la connexion
  std::string transport;  // « UDP:0.0.0.0:10110 »…
};

struct RecipeStream {
  int id = 0;           // flux C2 (à partir de 1)
  std::string sensor;   // « Sondeur SD (DPT, UDP:0.0.0.0:10110) »
  std::string path;     // « DPT » | « DBT »
  int source = 0;       // indice de la connexion
  std::string talker;
  bool simulated = false;
  bool active = true;   // faux : remplacé par un autre chemin du même sondeur
  uint64_t soundings = 0;
  uint64_t orderRefused = 0;
  double rateHz = 0;    // sur les 10 dernières secondes
};

struct RecipeGnss {
  bool known = false;
  int source = -1;
  std::string talker;
  int fix = -1;
  bool valid = false;
  int satsUsed = -1;
  double hdop = -1;
  int64_t drSinceUs = -1;  // µs UTC du début de l'estime en cours, -1 sans estime
  bool simulated = false;
};

struct RecipeCounters {
  uint64_t depthSentences = 0;  // DPT / DBT justes reçues
  uint64_t otherPath = 0;       // du chemin non retenu (restent dans le brut)
  uint64_t noPosition = 0;      // sondes écartées faute de position
  uint64_t produced = 0;
};

class DirectRecipe {
 public:
  // `utcNs` : heure UTC (ns) d'une heure monotone de la session (RawRecorder::utcNs)
  DirectRecipe(const RecipeOptions& o, std::vector<RecipeSource> sources, std::function<int64_t(int64_t)> utcNs);

  void onSentence(int source, int64_t monoNs, std::string_view sentence);
  // Sondes prêtes jusqu'à `nowMono` (position connue ou attente dépassée), ajoutées à `out`, dans l'ordre de chaque
  // flux. Champs : t, lat, lon, z, état, simulé, estime, flux, fix (masque model::mask::kFix).
  void poll(int64_t nowMono, std::vector<bathycore::model::Sounding>& out);

  std::vector<RecipeStream> streams() const;
  RecipeGnss gnss() const;
  RecipeCounters counters() const;
  // Vrai si une source qui sert à la recette est simulée
  bool simulated() const;
  // Connexion simulée (session simulée ou $PHBSIM vu)
  bool sourceSimulated(int source) const;
  // Changement de l'état visible (flux, fix, estime, simulé) depuis le dernier appel : status à renvoyer
  bool takeChanged();

 private:
  struct Fix {
    int64_t mono = 0;
    int64_t tod = -1;
    double lat = 0, lon = 0;
    int fix = 0;
    bool fromGga = false;
    bool rmcV = false;  // statut RMC « V »
    int sats = -1;
    double hdop = -1;
    int64_t drStart = -1;  // mono du début de l'estime en cours (fix 6), -1 sinon
  };
  struct Gnss {
    std::deque<Fix> fixes;
    int64_t lastMono = 0;
    int64_t drStart = -1;
  };
  struct Pending {
    int64_t mono = 0;
    double z = 0;
    bool doubtful = false;  // immersion inconnue
  };
  struct Sounder {
    int source = 0;
    std::string talker;
    int64_t firstMono = 0;
    int path = 0;  // 0 pas encore choisi, 1 DPT, 2 DBT
    std::vector<std::pair<int64_t, Pending>> dbtWait;  // DBT reçues avant le choix
    int stream = -1;  // indice dans streams_
  };

  void addStream(Sounder& s, int path);
  bool resolve(const Pending& p, int64_t nowMono, bathycore::model::Sounding& out, bool& wait);
  int stateOf(const Fix& f, int64_t mono, bool& dr) const;
  double draft(int source, const std::string& talker, bool& known) const;

  const RecipeOptions o_;
  const std::vector<RecipeSource> src_;
  const std::function<int64_t(int64_t)> utc_;
  mutable std::mutex m_;
  std::map<std::pair<int, std::string>, Gnss> gnss_;
  std::pair<int, std::string> primary_{-1, std::string()};
  std::map<std::pair<int, std::string>, Sounder> sounders_;
  std::vector<RecipeStream> streams_;
  std::vector<std::deque<Pending>> pending_;  // par flux
  std::vector<int64_t> lastT_;                 // par flux, µs
  std::vector<std::deque<int64_t>> recent_;    // par flux : mono des sondes des 10 dernières s
  std::vector<bool> simSource_;                // $PHBSIM vu sur la connexion
  RecipeCounters cnt_;
  bool changed_ = true;
  int lastFix_ = -2;
  bool lastDr_ = false;
};

}  // namespace hb::process
