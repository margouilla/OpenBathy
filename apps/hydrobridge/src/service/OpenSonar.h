// OpenBathy - HydroBridge : sonars au protocole Ping en direct (échogramme, mosaïque de l'Omniscan)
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

// T19d (plan V3) : produits en direct des sonars « ouverts » d'une session (connexions d'encodage `ping-1d`,
// `ping-omniscan450`), en direct comme en rejeu servi. Les pings viennent de la recette « direct » (pollSonar : heure
// GNSS et point de navigation à leur instant, mêmes règles que les sondes) ; un fil les lit toutes les 50 ms :
//  - échogramme en direct : derniers pings de chaque connexion (libs/sonar LiveEchogram, 32 Mio d'échantillons au
//    plus par connexion), servis à la page (onglet « Échogramme ») ; voie 0 du Ping 1D, voie 5 de l'Omniscan ;
//  - mosaïque en direct de l'Omniscan : pings avec navigation donnés à LiveSideScan (bras de levier = décalage du
//    transducteur réglé pour la connexion), produit `mosaic` envoyé comme celui de T19b (LiveMosaicSender : étirement
//    figé après 300 pings, au plus un envoi par seconde, `final` à la fin de l'enregistrement) ; identifiant stable
//    tiré de la session et de la connexion. Pings sans navigation : dans l'échogramme seulement ;
//  - route de chaque connexion (A-VALIDER Q66) : position (et fauchée de l'Omniscan) des pings gardés avec navigation,
//    tenue à jour au fil des pings ; « ping le plus proche » de la carte (T16).
// Rien n'est écrit sur disque (le brut garde les trames) ; une seule implémentation du calcul (libs/sonar).
#pragma once

#include "process/DirectRecipe.h"
#include "service/SonarLive.h"

#include "bathycore/sonar/Echogram.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace hb::service {

struct OpenSonarSetup {
  std::string session;                          // session du service (produits)
  bool simulated = false;                       // session simulée
  std::vector<process::RecipeSource> sources;   // connexions de la recette (même ordre)
  process::RecipeOptions recipe;                // bras de levier (décalage du transducteur, clé = connexion)
  size_t echoBytes = size_t(32) << 20;          // échantillons gardés par connexion
  int stretchPings = 300;                       // mosaïque : étirement figé après tant de pings placés
  int64_t periodNs = 1000000000LL;              // mosaïque : au plus un envoi par période
  int64_t tickNs = 50000000LL;                  // lecture des pings de la recette
};

// Connexion sonar vue par l'échogramme en direct
struct OpenSonarSource {
  std::string name;        // connexion
  bool omniscan = false;   // Omniscan 450 (sinon Ping 1D)
  bool simulated = false;  // session ou appareil simulés
  std::vector<bathycore::sonar::EchoChannelInfo> channels;  // `channel` = code de voie C2
  uint64_t pings = 0;      // pings reçus de la recette
  uint64_t noNav = 0;      // … sans navigation (échogramme seulement)
  uint64_t dropped = 0;    // pings oubliés de l'échogramme (mémoire)
  std::string productId;   // mosaïque en direct (Omniscan ; vide tant qu'aucune)
  bathycore::sonar::LiveSideScanStats mosaic;
  long long sends = 0;     // envois de la mosaïque
};

// Ping d'une connexion trouvé près d'un point de la carte (T16, A-VALIDER Q66)
struct OpenSonarHit {
  std::string connection;
  uint8_t chan = 0;      // voie (code C2)
  int64_t tUs = 0;       // heure du ping (µs UTC)
  double distM = 0;      // distance du point au ping
  bool swath = false;    // point dans la fauchée du ping (sonar latéral), sinon près de la route
  double acrossM = 0;    // fauchée : distance en travers du cap (bâbord < 0)
};

class OpenSonar {
 public:
  // `clock` : heure de la recette (monotone en direct, heure rejouée en rejeu) ; `sink` : envoi des tuiles hors verrou
  OpenSonar(process::DirectRecipe& recipe, std::function<int64_t()> clock, LiveProductSink sink);
  ~OpenSonar();
  OpenSonar(const OpenSonar&) = delete;
  OpenSonar& operator=(const OpenSonar&) = delete;

  bool start(const OpenSonarSetup& s);
  // Fin de l'enregistrement : fil arrêté, derniers pings lus (attentes terminées), dernier envoi `final` par `sink`
  // (forme interne de l'envoi : l'appelant tient déjà le verrou du service) ; une seule fois
  void finish(const LiveProductSink& sink);
  // Fil arrêté (à faire hors du verrou du service : ses envois le prennent) ; finish reste possible ensuite
  void stop();

  std::vector<OpenSonarSource> sources() const;
  // Image de la voie `rq.channel` (code C2) de la connexion ; false et `err` : connexion inconnue, demande invalide
  bool render(const std::string& connection, const bathycore::sonar::EchogramRequest& rq,
              bathycore::sonar::EchogramImage& out, std::string& err) const;
  // Ping de la voie le plus proche de t (µs UTC) ; false si aucun
  bool nearest(const std::string& connection, uint8_t chan, int64_t tUs, bathycore::sonar::LiveEchoPing& out) const;
  // Pings de la voie autour du plus proche de t, `half` de chaque côté (T19e : hauteur au-dessus du fond, cap)
  std::vector<bathycore::sonar::LiveEchoPing> around(const std::string& connection, uint8_t chan, int64_t tUs,
                                                     size_t half) const;
  // Ordonnées des pings de la voie entre t0 et t1 (µs UTC, T19j) ; false si aucun
  bool range(const std::string& connection, uint8_t chan, int64_t t0Us, int64_t t1Us, double& topM,
             double& bottomM) const;
  // Pings de chaque connexion près de (lat, lon) (A-VALIDER Q66 a 1, b 1) : le plus proche de la route des pings gardés
  // (position du ping, celle du curseur) à moins de `maxM` m, et le ping dont la fauchée latérale couvre le point
  // (toute distance, `swath`) ; zéro, un ou deux par connexion (le choix entre eux : EchogramService::cursorAt)
  std::vector<OpenSonarHit> nearestAt(double lat, double lon, double maxM) const;
  // Tous les passages dont la fauchée latérale couvre (lat, lon) (T19k)
  std::vector<OpenSonarHit> passesAt(double lat, double lon) const;
  std::string error() const;  // envoi de la mosaïque refusé
  std::string session() const;  // session du service (start)

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

// Identifiant de la mosaïque en direct d'un sonar ouvert (stable : session et connexion) et sa version
std::string OpenSonarProductId(const std::string& session, const std::string& connection);

}  // namespace hb::service
