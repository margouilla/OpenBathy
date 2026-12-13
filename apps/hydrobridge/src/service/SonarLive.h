// OpenBathy - HydroBridge : mosaïque de sonar latéral en direct sur relecture d'un journal (tâche T19b)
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

// Source de pings « relecture d'un journal » (.sl2 / .sl3) pour la mosaïque en direct (plan V3, T19b ; A-VALIDER
// Q56 a 1, b 1, c 1) : un fil lit le journal trame par trame et donne chaque ping du sonar latéral (voie 5) à
// libs/sonar LiveSideScan quand l'heure rejouée du service (rejeu servi) atteint son heure GNSS (heure du journal
// recalée, TimeAlign) : au rythme du journal, ou plus vite avec la vitesse du rejeu. Navigation : piste de HydroBridge
// à l'heure du ping (TrackNavigation, bras de levier du transducteur) ; repli : navigation du journal.
// Produit `mosaic` en direct (contrat C2 § 4.3) :
//  - égalisation sur les 150 pings passés, aucun suivant (LiveSideScan par défaut) ;
//  - étirement calculé quand `stretchPings` (300) pings sont placés, puis figé : rien n'est envoyé avant ;
//  - au plus un envoi toutes les `periodNs` (1 s) : tuiles touchées par les blocs changés depuis l'envoi précédent,
//    recalculées en entier (libs/sonar MosaicBlockTiles), compressées, en lots d'au plus 64 (Service) ;
//  - `rev` fixe pendant le levé ; `final` au dernier envoi (fin du journal) ;
//  - identifiant de la mosaïque de post-traitement du même journal (`sonar --mosaique`) : celle-ci, servie ensuite,
//    remplace la mosaïque en direct dans BathyView (rev changé).
// Une seule implémentation du calcul (libs/sonar) ; rien n'est écrit sur disque.
#pragma once

#include "service/Service.h"

#include "bathycore/sonar/LiveSideScan.h"
#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/TimeAlign.h"

#include "bathycore/sonar/LiveTiles.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace hb::service {

struct SonarLiveSetup {
  std::string logPath;
  std::string logName;     // nom du fichier (status.products.log)
  std::string session;     // session du service (servie)
  std::string productId;   // identifiant de la mosaïque du journal (celui de la mosaïque de post-traitement)
  std::string rev;         // version de la mosaïque en direct (fixe)
  bool simulated = false;  // session ou journal simulés : produit marqué jusqu'au bout
  bool hbNavigation = true;  // false : navigation du journal (recalage impossible)
  std::vector<bathycore::sonar::TrackPoint> track;  // piste de HydroBridge (heure GNSS)
  bathycore::sonar::TimeAlignResult align;           // heure du journal → heure GNSS
  bathycore::sonar::LiveSideScanOptions live;        // bras de levier, pas ; égalisation 150 pings passés
  int stretchPings = 300;                            // étirement figé après tant de pings placés
  int64_t periodNs = 1000000000LL;                   // au plus un envoi par seconde
};

// Un envoi de tuiles (mesures)
struct SonarLiveSend {
  int64_t firstSeq = 0, lastSeq = 0;
  size_t tiles = 0;
  uint64_t bytes = 0;
  int64_t startNs = 0;      // début de l'envoi (horloge monotone, ns) : au moins `periodNs` entre deux
  int64_t wallNs = 0;       // fin de la préparation (horloge monotone, ns)
  int64_t pingWallNs = 0;   // réception du dernier ping placé (horloge monotone, ns)
  long long lagPings = 0;   // pings reçus pas encore placés
  double tilesS = 0;        // calcul des tuiles (s)
  double zipS = 0;          // compression (s)
  bool final = false;
};

struct SonarLiveStats {
  bathycore::sonar::LiveSideScanStats live;
  long long frames = 0;          // trames lues
  long long sends = 0;           // envois (lots de lots)
  long long messages = 0;        // messages tiles créés
  long long tiles = 0;           // tuiles envoyées (avec les reprises)
  uint64_t bytes = 0;            // octets compressés envoyés
  double tilesS = 0, zipS = 0;   // temps total : calcul des tuiles, compression
  double zipMaxS = 0;            // compression d'une tuile, au plus
  double pushS = 0, pushMaxS = 0;  // LiveSideScan::Push : total, au plus
  bool frozen = false;           // étirement figé
  double lo = 0, hi = 0;         // étirement de la mosaïque (niveaux égalisés)
  int level = -1;                // niveau natif des tuiles
  std::vector<SonarLiveSend> history;
};

// Mosaïque en direct et ses envois (T19b ; partagée depuis T19d par la relecture d'un journal et par les sonars au
// protocole Ping) : LiveSideScan, étirement figé après `stretchPings` pings placés, au plus un envoi toutes les
// `periodNs` (tuiles des blocs changés recalculées, compressées, données à `sink`), `final` au dernier.
struct LiveMosaicSetup {
  std::string session, productId, rev;
  std::string logName;     // status.products.log : journal relu, ou connexion du sonar
  bool simulated = false;
  bathycore::sonar::LiveSideScanOptions live;
  int stretchPings = 300;
  int64_t periodNs = 1000000000LL;
  int chan = 5;            // code de voie du produit
  int fKHz = -1;           // fréquence (status.products.f_khz) ; -1 : absente
};
// Envoi des tuiles au service (Service::updateLiveProduct, ou sa forme interne quand le verrou est déjà pris)
using LiveProductSink = std::function<bool(LiveProductUpdate u, LiveProductResult* r)>;

class LiveMosaicSender {
 public:
  explicit LiveMosaicSender(const LiveMosaicSetup& s);
  // Ping donné à LiveSideScan (`tUs` : heure du ping) ; false : refusé. Étirement figé dès qu'il le peut
  bool push(const bathycore::sonar::LivePing& p, int64_t wallNs);
  void finish();  // LiveSideScan::Finish
  // Un envoi : rien avant l'étirement figé, ni avant `periodNs` depuis le précédent (sauf `final`). 1 : envoyé (`h`,
  // `zipMax` remplis), 0 : rien à envoyer, -1 : erreur (`err`)
  int send(bool final, const LiveProductSink& sink, SonarLiveSend& h, double& zipMax, std::string& err);
  const bathycore::sonar::LiveSideScan& live() const { return *live_; }
  bool frozen() const { return frozen_; }
  const bathycore::sonar::SideScanInfo& stretch() const { return stretch_; }
  int level() const { return level_; }
  long long accepted() const { return accepted_; }

 private:
  bool freeze(bool final);
  LiveMosaicSetup s_;
  std::unique_ptr<bathycore::sonar::LiveSideScan> live_;
  bathycore::sonar::SideScanInfo stretch_;  // lo, hi figés
  bool frozen_ = false;
  int level_ = -1;
  double dispLo_ = 0, dispHi_ = 0;  // étirement d'affichage des niveaux (status.products.stretch)
  bool hasDisp_ = false;
  bathycore::sonar::MosaicExtent filled_;
  int64_t lastSendWall_ = 0;
  int64_t t0Us_ = -1;
  long long accepted_ = 0;
  struct Recent {
    long long index = 0;
    int64_t tUs = 0, wallNs = 0;
  };
  std::deque<Recent> recent_;
};

class SonarLive {
 public:
  explicit SonarLive(Service& svc);
  ~SonarLive();
  SonarLive(const SonarLive&) = delete;
  SonarLive& operator=(const SonarLive&) = delete;
  // Ouvre le journal et lance le fil ; le service doit servir un rejeu (heure rejouée). false et `err` sinon
  bool start(const SonarLiveSetup& s, std::string& err);
  void stop();
  bool finished() const;      // journal relu et dernier envoi fait (ou erreur)
  std::string error() const;  // erreur de lecture ou d'envoi
  SonarLiveStats stats() const;
  // Après finished() : mosaïque finale et étirement figé (essais : tuiles reçues = celles de cette mosaïque)
  const bathycore::sonar::SideScanMosaic& mosaic() const;
  bathycore::sonar::SideScanInfo frozenStretch() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

}  // namespace hb::service
