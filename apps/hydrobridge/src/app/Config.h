// OpenBathy - HydroBridge : fichier de configuration du service (hydrobridge.json)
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

// Configuration (consigne T05a, A-VALIDER Q22) : JSON versionné « hydrobridge-config/1 », lisible et modifiable à la
// main ; clés en anglais (comme les messages du contrat C2), textes de l'interface traduits. Aucun secret ni
// identifiant (rangés à part : installation.json, appairage.json) : le fichier peut être envoyé pour une aide.
// Lecture stricte : clé inconnue, type faux, valeur hors limites refusés, un message par erreur ; les réglages des
// connexions et du renvoi sont vérifiés par les fonctions de hb_io (boucles comprises).
//
// {
//   "format": "hydrobridge-config/1",
//   "language": "fr",                         fr | en
//   "data_dir": "C:\\Users\\…\\Documents\\HydroBridge",
//   "record_at_start": true,
//   "simulation": false,                      session simulée (essais avec HydroSim)
//   "network": {"address": "", "port": 10120},  page web et WebSocket ; "" : toutes les interfaces
//   "connections": [{"name": "nmea", "kind": "udp", "address": "", "port": 10110, "silence_s": 5, "retry_s": 2}],
//                  série : "kind": "serial", "device": "COM3", "baud": 4800 ; TCP : "kind": "tcp", "address": hôte
//                  facultatif : "pashr": "novatel" | "sbg" | "sbg_wassp" (variante de $PASHR, A-VALIDER Q34 e)
//                  facultatif : "format": "nmea0183" (défaut) | "yd_raw" | "actisense_n2k_ascii" | "actisense_ngt1"
//                  | "ping1d" | "omniscan450" (sonar au protocole Ping, T19c ; série, UDP ou TCP ; jamais renvoyé)
//                  (passerelle NMEA 2000, A-VALIDER Q36 b ; "pashr" seulement en nmea0183)
//                  facultatif : "latency_s": 0 à 5 (messages sans heure : cap, assiette, pilonnement ; NMEA 2000 :
//                  tous ses appareils sauf les sondeurs ; aussi ses repères d'horloge, A-VALIDER Q37 c)
//                  Signal K (A-VALIDER Q42) : "kind": "signalk", "address": hôte du serveur, "port": 3000 (défaut) ;
//                  jamais renvoyée vers OpenCPN
//                  facultatif : "ignore": ["GP", "35", "n2k.c0788…"] (sources ignorées par la recette : émetteur
//                  NMEA 0183, adresse NMEA 2000, `$source` Signal K ; restent dans le brut, A-VALIDER Q42 c bis 3)
//   "sounders": [{"key": "nmea/SD", "transducer_depth_m": 0.5, "offset_m": [1.0, 0.3, 3.8]}],
//                  clé : connexion, connexion/émetteur (NMEA 0183) ou connexion/adresse (NMEA 2000, ex. « n2k/35 ») ;
//                  offset_m : transducteur par rapport au point de position
//                  GNSS (avant, tribord, bas), facultatif (Q34 a, b) ; latency_s : 0 à 5, mesure → émission,
//                  facultatif (A-VALIDER Q37 b)
//   "displays": [{"name": "HDS", "sounder": "n2k/2", "offset_m": [-3.5, -0.4, 3.7], "transducer_depth_m": 0.5}],
//                  écrans dont on relit les journaux .sl2 / .sl3 (T14g, A-VALIDER Q48 b 2, Q51 i) : nom (1 à 40
//                  caractères), sondeur facultatif (clé du chemin par lequel l'écran envoie sa profondeur : même
//                  transducteur), bras de levier et immersion du transducteur de l'écran, chacun facultatif (absent :
//                  inconnu) ; utilisés par `hydrobridge sonar` ; écrits seulement s'il y en a ; ne changent pas de
//                  session (pas dans la recette « direct »)
//   "attitude": {"heading": "auto", "attitude": "auto", "heave": "auto"},   auto | none (Q34 b)
//   "gnss": {"dr_max_s": 10, "k": 0.05},     estime (A-VALIDER Q39 b, contrat C2 § 8 point 9) : sondes « douteuses »
//                  dr_max_s (0 à 60 s) après le début de l'estime, puis « rejetées » ; k (0 à 1) : thu de l'estime
//                  croît de k × distance parcourue ; fichier seulement (pas sur la page), relus par le rejeu
//   "tvu": {"a_m": 0.1, "b": 0.005, "draft_m": 0.05, "heave_m": 0.05, "heave_missing_m": 0.25},
//                  incertitude verticale (A-VALIDER Q41 ; écarts-types) : sondeur a_m (0 à 5) + b (0 à 0,1) ×
//                  profondeur, immersion draft_m (0 à 2), pilonnement appliqué heave_m (0 à 2) ou non appliqué
//                  heave_missing_m (0 à 5) ; par sondeur, facultatif : "sounders": [{…, "tvu": {"a_m", "b",
//                  "draft_m"}}] ; fichier seulement (pas sur la page), relus par le rejeu
//   "forward": {"enabled": true, "address": "127.0.0.1", "port": 10111, "bad_checksum": false, "hbsim": true,
//               "filters": [{"connection": "nmea", "select": "types", "types": ["RMC", "GGA"]}]},  all | none | types
//   "raw": {"file_minutes": 60, "file_mb": 500, "chunk_s": 1, "clock_s": 10},
//   "live": {"batch_s": 1},
//   "csb": {"organization": "…", "email": "…", "prefix": "…", "vessel_type": "", "vessel_length_m": 0,
//           "sounder_make": "", "sounder_model": "", "vessel_name": "", "vessel_id": ""}
//                  CSB de l'OHI (T19h, A-VALIDER Q71 h) : écrit dans ce fichier seulement, jamais dans le brut ni dans
//                  un message `config` (commandes csb_settings et csb_save des appareils appairés)
// }
#pragma once

#include "app/Csb.h"
#include "io/Connection.h"
#include "io/NavForwarder.h"
#include "process/DirectRecipe.h"

#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace hb::app {

constexpr const char* kConfigFormat = "hydrobridge-config/1";

struct SounderSetting {
  std::string key;  // « connexion » ou « connexion/émetteur » (ex. « nmea/SD ») ; NMEA 2000 : « n2k/35 » (adresse)
  double transducerDepthM = 0;
  std::array<double, 3> offsetM{{0, 0, 0}};  // avant, tribord, bas (m), par rapport au point de position GNSS
  double latencyS = 0;                       // latence du sondeur (s, 0 à 5)
  bool hasTvu = false;                       // « tvu » du sondeur (A-VALIDER Q41), sinon celle par défaut
  process::TvuParams tvu;
};

// Écran (T14g) : transducteur de l'écran dont on relit les journaux (`hydrobridge sonar`)
struct DisplaySetting {
  std::string name;     // 1 à 40 caractères, unique
  std::string sounder;  // facultatif : clé du sondeur par lequel l'écran envoie sa profondeur (« n2k/2 »)
  bool hasOffset = false;
  std::array<double, 3> offsetM{{0, 0, 0}};  // avant, tribord, bas (m), par rapport au point de position GNSS
  bool hasDepth = false;
  double transducerDepthM = 0;               // immersion du transducteur (m)
};

struct AppConfig {
  std::string language = "fr";
  std::string dataDir;
  bool recordAtStart = true;
  bool simulation = false;
  std::string netAddress;  // vide : toutes les interfaces (réseau du bord, A-VALIDER Q5)
  int netPort = 10120;     // 0 : tiré par le système (essais)
  std::vector<io::ConnectionConfig> connections;
  std::map<std::string, std::string> pashrVariant;  // connexion → novatel | sbg | sbg_wassp
  std::map<std::string, double> connectionLatencyS;  // connexion → latence (s, 0 à 5) ; absente : 0
  // connexion → sources ignorées par la recette (émetteur NMEA 0183, adresse NMEA 2000, `$source` Signal K ; Q42 c)
  std::map<std::string, std::vector<std::string>> ignoredSources;
  std::vector<SounderSetting> sounders;
  std::vector<DisplaySetting> displays;  // écrans (T14g)
  bool useHeading = true, useAttitude = true, useHeave = true;  // « attitude » : auto / none
  double drMaxS = 10.0;  // « gnss » (A-VALIDER Q39 b)
  double drK = 0.05;
  process::TvuParams tvu;      // « tvu » (A-VALIDER Q41) : valeurs par défaut des sondeurs
  double tvuHeaveM = 0.05;
  double tvuHeaveMissingM = 0.25;
  io::ForwardConfig forward;
  double fileMinutes = 60;  // A-VALIDER Q7
  double fileMb = 500;
  double chunkS = 1;
  double clockS = 10;
  double batchS = 1;  // lots du direct (0,2 à 5 s)
  CsbSettings csb;    // T19h
};

// Valeurs du premier lancement (A-VALIDER Q22) : une connexion UDP « nmea » sur 10110, toutes les interfaces ;
// renvoi vers 127.0.0.1:10111 ; enregistrement dès le lancement
AppConfig DefaultConfig(const std::string& dataDir, const std::string& language);

// Lecture du texte ; false et `errors` (messages traduits) sinon. Les réglages sont aussi vérifiés (CheckConfig).
bool ParseConfig(const std::string& text, AppConfig& out, std::vector<std::string>& errors);
// Objet JSON lu par-dessus `base` : une clé absente garde la valeur de `base` (une liste donnée remplace celle de
// `base`) ; fichier : base = AppConfig() ; commande set_config : base = configuration courante
bool ConfigFromJson(const bathycore::util::Json& j, const AppConfig& base, AppConfig& out,
                    std::vector<std::string>& errors);
// Vérification complète (limites, noms, connexions, renvoi, boucles)
bool CheckConfig(const AppConfig& c, std::vector<std::string>& errors);

// Réglages de la recette « direct » tirés de la configuration (service et rejeu : une seule implémentation)
process::RecipeOptions RecipeFromConfig(const AppConfig& c);
// Configuration enregistrée dans le brut (pièce jointe registry.json) : lue comme le fichier, sans les vérifications
// qui dépendent de la machine (dossier, langue, connexions). Un registre qui n'est pas une configuration
// (« hydrosim-set/1 »…) : `isConfig` faux, true et configuration par défaut (aucune correction). false et `errors` si
// c'est une configuration illisible.
bool RegistryConfig(const std::string& text, AppConfig& out, bool& isConfig, std::vector<std::string>& errors);

// Texte JSON : `pretty` sur plusieurs lignes (fichier) ; `withDataDir` faux : dossier des données omis (registre du
// brut, configuration lue par un appareil non appairé : le chemin contient souvent le nom de l'utilisateur) ;
// `withLanguage` faux : langue omise (registre) ; `withToken` : jetons d'accès Signal K écrits (fichier
// hydrobridge.json seulement ; sinon `"token_set": true`, A-VALIDER Q45 c) ; `withCsb` : section « csb » écrite
// (hydrobridge.json seulement)
std::string ConfigToJson(const AppConfig& c, bool pretty, bool withDataDir = true, bool withLanguage = true,
                         bool withToken = false, bool withCsb = false);

// Section « csb » seule (objet) : lue par-dessus `s` et vérifiée, écrite
bool ReadCsb(const bathycore::util::Json& j, CsbSettings& s, std::vector<std::string>& errors);
void WriteCsb(bathycore::util::JsonWriter& w, const CsbSettings& s);

// Réécrit un JSON compact sur plusieurs lignes (indentation de 2 espaces)
std::string PrettyJson(const std::string& compact);

}  // namespace hb::app
