// BathyView - marée de Nouvelle-Zélande : prédictions LINZ et marégraphes GeoNet, fournisseurs de TideGauge.h
//
// LINZ (Toitū Te Whenua Land Information New Zealand, licence CC BY 4.0) : un CSV par port et par année,
//   https://static.charts.linz.govt.nz/tide-tables/maj-ports/csv/<Port>%20<année>.csv
//   070,Auckland,36°51'S,174°46'E
//   Based on constituent set with reference date:,31-Dec-2014
//   Local Std or Daylight Time,Tidal heights in metres.
//   1,Th,1,2026,05:47,3.1,11:51,0.9,18:06,3.1,,
//   Pleines et basses mers, mètres au zéro des cartes du port, heure légale (UTC+12, UTC+13 en été) ; la hauteur
//   entre deux est une demi-cosinusoïde.
//
// Ports secondaires (table de l'almanach de LINZ, NzSecondaryPorts.inc) : marées du port principal décalées
//   (pleine mer et basse mer séparément), hauteur = MSL + rapport × (hauteur principale − MSL principal). Leur dossier
//   contient le CSV du port principal ; le numéro au début du nom du fichier dit de quel port il s'agit.
//
// GeoNet (marégraphes du réseau d'alerte aux tsunamis) :
//   https://tilde.geonet.org.nz/v4/data/coastal/<station>/water-height/-/15s/nil/<début>/<fin>
//     ?aggregationPeriod=10m&aggregationFunction=mean     (JSON, deux capteurs, UTC, fin incluse)
//   Le zéro des capteurs est quelconque et dérive (0,5 m entre l'été et l'hiver à Auckland en 2026) : il est calé sur
//   les prédictions LINZ du même port, par la médiane des écarts aux pleines et basses mers sur ± 7 jours. Restent
//   donc les écarts de la météo plus courts que deux semaines. Une mesure n'est gardée que si elle est à moins de 1 m
//   de la prédiction et si les deux capteurs s'accordent (0,15 m).
//
// Copyright (C) 2026 Marcaurelio Franzetti
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <string>
#include <vector>

#include "TideGauge.h"

namespace pd {
namespace nz {

// Heure légale de Nouvelle-Zélande (secondes « comme si UTC ») -> UTC. Heure d'été : du dernier dimanche de
// septembre à 2 h au premier dimanche d'avril à 3 h. L'heure répétée d'avril est levée par `previous`, instant UTC
// de la marée précédente (0 : inconnu, heure d'été).
long long LocalToUtc(long long local, long long previous = 0);

struct Extreme { long long t; double h; };  // pleine ou basse mer (UTC, m au zéro des cartes)
bool ParseExtremes(const std::string& csv, std::vector<Extreme>& out, int& skipped, std::string& err);
// Hauteur entre deux marées ; false hors de la série ou si une marée manque (plus de 9 h entre deux)
bool HeightAt(const std::vector<Extreme>& e, long long t, double& h);

// Mesures d'un capteur calées sur les prédictions (série triée ; NAN : écartée)
std::vector<double> Calibrate(const std::vector<long long>& t, const std::vector<double>& h,
                              const std::vector<Extreme>& ref);

// Port principal d'un port secondaire (nom) ; vide pour un port principal
std::string StandardPortOf(const std::string& id);
// Marées du port `id` d'après celles de son port principal (inchangées pour un port principal)
void ToSecondary(const std::string& id, std::vector<Extreme>& e);

const GaugeProvider& Linz();
const GaugeProvider& GeoNet();

}  // namespace nz
}  // namespace pd
