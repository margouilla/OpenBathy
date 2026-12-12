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
// Recette 0.2 (consigne T08, A-VALIDER Q34) : corrections navire. Repère du contrat C2 § 1 (x avant, y tribord, z bas ;
// roulis + tribord vers le bas, tangage + étrave vers le haut, pilonnement + vers le haut) :
//  - décalage du transducteur par rapport au point dont le GNSS donne la position (antenne ou centrale), même clé
//    que l'immersion ; tourné par le cap, le tangage et le roulis (R = Rz(cap)·Ry(tangage)·Rx(roulis)) ;
//  - empreinte à la verticale du transducteur (Q34 g : portée minimale du cône) : position GNSS + composantes
//    nord / est du décalage tourné ; sans cap, décalage horizontal non appliqué (état inchangé, Q34 c) ;
//  - z = profondeur sous le transducteur + immersion + (composante verticale du décalage tourné − décalage
//    vertical) − pilonnement du point GNSS ; sans assiette ou sans pilonnement : terme non appliqué (Q34 d) ;
//  - cap : HDT / THS, puis $PASHR, puis HDG (déclinaison donnée), puis route fond au-delà de `cogMinSpeedMs`,
//    puis dernier cap connu pendant `headingHoldNs` ; assiette : $PASHR puis XDR ; pilonnement : $PASHR dont la
//    variante est réglée sur la connexion (sans variante : écarté, Q34 e ; la phrase reste dans le brut) ;
//  - grandeurs interpolées au temps de la sonde entre deux mesures espacées d'au plus `attitudeGapNs`, jamais
//    extrapolées (la sonde attend la mesure suivante au plus `attitudeGapNs`) ; source choisie comme le GNSS :
//    la première vue, remplacée par une source de meilleur rang ou si elle se tait (`gnssSilenceNs`).
// Recette 0.3 (consigne T09, A-VALIDER Q36) : NMEA 2000 par passerelle. Une source N2K (encodage `n2k-…`) donne des
// unités de transport, réassemblées en messages (decode::N2kStream, une par source) ; appareil = connexion × adresse
// source, écrite en décimal à la place de l'émetteur (clé des réglages « n2k/35 ») :
//  - sondeur N2K : chemin PGN 128267 (décalage positif = immersion, comme DPT) ; un sondeur 0183 et un sondeur N2K
//    restent deux sondeurs (Q36 c1) ;
//  - position : 129029 (qualité : méthode = code fix § 2 bis, satellites, HDOP) et 129025 entre deux 129029, avec la
//    qualité du dernier 129029 du même appareil (129025 avant le premier 129029 : écarté) ; même interpolation ;
//    route et vitesse fond : 129026 (référence vraie) rattaché à la dernière position, comme VTG ;
//  - cap 127250 (vrai, ou magnétique + déviation + déclinaison) au rang de HDT ; assiette 127257 au rang de $PASHR ;
//    pilonnement 127252 (positif vers le haut) ; une source par appareil × PGN (« PGN 127250 ») ;
//  - simulé : PGN 126996 d'un produit HydroSim vu sur la connexion (comme $PHBSIM).
// Recette 0.4 (consigne T10, A-VALIDER Q37) : temps des mesures et heure GNSS. L'axe des interpolations reste l'heure
// de la recette (monotone en direct, heure de réception enregistrée en rejeu) ; chaque mesure y est placée à l'instant
// où elle a été faite :
//  - message qui porte l'heure de sa mesure (GGA, RMC, 129029, $PASHR) : heure GNSS ramenée par le modèle d'horloge
//    (process/Clock) si elle s'accorde avec lui (à `clock.toleranceNs` près), sinon réception − latence de la
//    connexion (comptée) ; 129025 : réception − retard du dernier 129029 du même appareil ;
//  - message sans heure : sondeur (DPT, DBT, 128267) à réception − `sounderLatencyNs` (Q37 b), cap, assiette,
//    pilonnement (HDT, THS, HDG, XDR, 127250, 127257, 127252) à réception − `connectionLatencyNs` (Q37 c) ;
//  - repères de l'horloge : ZDA, RMC, 126992, 129029 (mêmes fonctions que /hb/clock), latence de la connexion
//    ajoutée à l'heure lue ;
//  - heure d'une sonde = heure GNSS de son instant, par le modèle connu à sa réception (repères reçus avant elle) ;
//    au début de la session (`kClockStartNs`), une sonde reçue avant le premier repère l'attend au plus
//    `positionWaitNs` ; sans heure GNSS : heure du PC (comptée, Q37 a) ;
//  - mesure dont l'instant recule par rapport à la précédente de la même source : écartée (comptée).
// Recette 0.5 (consigne T10b, A-VALIDER Q38 a) : écart permis entre deux mesures de cap, d'assiette ou de pilonnement
// interpolées (et attente de la mesure suivante) = 1,5 × l'intervalle habituel de la source (médiane des intervalles
// entre ses mesures des `attitudeGapWindowNs` qui finissent à la mesure d'avant la sonde), au moins `attitudeGapNs`,
// au plus `attitudeGapMaxNs` : une source à 10 Hz garde 1 s, une assiette à 1 Hz (HS75) est interpolée jusqu'à 1,5 s.
// Écart entre deux chemins (consigne T10 point 4, A-VALIDER Q37 b) : profondeurs reçues de chaque sondeur gardées,
// décalage mesuré entre chaque paire de sondeurs toutes les `pathOffsetEveryNs` (process/PathOffset) ; information
// seulement, jamais appliqué.
// Recette 0.6 (consigne T11, A-VALIDER Q39 a à d) : qualité GNSS et estime.
//  - récepteur = connexion × émetteur (0183) ou adresse (N2K) ; **piste** de positions unique : celles du récepteur
//    suivi (les sondes y sont interpolées). Récepteur valable : dernière position de code 1 à 5 ou 8, ni figé, ni muet
//    (aucune position depuis 1,5 × son intervalle habituel, entre `gnssSilenceMinNs` et `gnssSilenceNs`), ni fix perdu
//    annoncé (129029 sans position). Rang : RTK fixe > RTK flottant > précis > DGNSS > autonome (simulateur = autonome).
//    Changement quand un autre est meilleur depuis `gnssBetterNs` (5 s), ou tout de suite si le suivi n'est plus
//    valable et qu'un autre l'est ; à chaque position reçue (jamais au rythme des relevés : rejeu = direct) ; les
//    positions du nouveau récepteur postérieures à la fin de la piste y sont ajoutées ;
//  - contrôles des positions annoncées valides : **saut** (à plus de max(`jumpMinM`, `jumpFactor` × précision du
//    fix) de la position attendue : dernière position valide acceptée de moins de `maxFixGapNs` prolongée par la
//    dernière route et vitesse fond du récepteur de moins de `maxFixGapNs`) ⇒ écartée et comptée ; `jumpConfirm`
//    positions écartées concordantes entre elles ⇒ nouvelle trace acceptée (elles entrent dans la piste) ;
//    **position figée** (même position à 2 cm près `freezeRepeats` fois de suite alors que la vitesse fond de
//    référence dépasse `freezeMinSpeedMs` : dernière reçue du récepteur, celle de ses positions avant la série, celle
//    des autres récepteurs) ⇒ positions écartées dès la dernière, récepteur traité comme muet ; HDOP > `hdopMax` ou moins de
//    `satsMin` satellites ⇒ sonde au moins « douteuse » ;
//  - **estime de HydroBridge** : sonde sans position suivante (attente dépassée) ou entre deux positions trop
//    espacées ⇒ position prolongée depuis la dernière position valide de la piste avant elle, avec la route et la
//    vitesse fond de cette position (sinon de la dernière connue de moins de `maxFixGapNs` avant elle ; sinon cap et
//    vitesse surface, VHW / PGN 128259, à son instant) ; seulement si la position qui la suit dans la piste (estime
//    du récepteur, fix perdu) a moins de `drStartMaxAgeNs` d'écart (la coupure commence moins de 3 s après elle) et
//    jusqu'à `drHoldNs` (au-delà : sonde écartée) ; sonde marquée estime, fix 6, « douteuse » `drMaxNs` après la
//    position de départ puis « rejetée » (même règle que l'estime du récepteur).
// Recette 0.7 (consigne T11b, A-VALIDER Q39 e) : incertitude horizontale `thu` (m, 95 %, S-44) de chaque sonde :
//  - position de code 1 à 5 ou 8 : précision du fix (autonome 5 m, DGNSS 2 m, précis 1 m, RTK fixe 0,05 m —
//    0,10 m en 0.8 —, RTK flottant 0,5 m ; × HDOP s'il dépasse 1, sauf RTK) ; estime du récepteur (code 6) :
//    précision de la dernière position valide du récepteur avant l'estime + `drK` × chemin parcouru depuis elle ;
//    autres codes : inconnue ;
//  - sonde interpolée : la plus grande des deux positions ; estime de HydroBridge : position de départ + `drK` ×
//    distance de l'estime ; position la plus proche faute de position encadrante : inconnue ;
//  - plus le bras de levier horizontal × 1° (`headingErrDeg`) quand il est appliqué avec un cap, sa longueur entière
//    quand il ne l'est pas.
// Recette 0.8 (A-VALIDER Q40 a) : RTK fixe 0,10 m ; plus vitesse × `timeErrS` (0,02 s : erreur de l'instant de la
//    sonde) — vitesse = distance entre les deux positions qui encadrent la sonde ÷ leur écart de temps, vitesse fond
//    de la position quand la sonde tombe à son instant (0 si inconnue), vitesse de l'estime de HydroBridge.
// Recette 0.9 (A-VALIDER Q41) : incertitude verticale `tvu` (m, 95 %, sous la surface, sans la marée) :
//    1,96 × √(a² + (b × profondeur)² + immersion² + pilonnement²) — `a`, `b`, immersion : réglages du sondeur
//    (`tvu`, sinon `tvuDefault`) ; pilonnement : `tvuHeaveM` s'il est appliqué, sinon `tvuHeaveMissingM` —, plus
//    le bras de levier horizontal du sondeur × sin(`tvuAttitudeMissingDeg`) quand l'assiette n'est pas appliquée ;
//    inconnue si l'immersion l'est (profondeur sous le transducteur).
// Recette 0.10 (consigne T12, A-VALIDER Q42) : sources Signal K (connexion d'encodage `signalk-delta`). Chaque
//    `$source` est un appareil (clé de sondeur, récepteur GNSS : `<connexion>/<$source>`). Instant de chaque valeur :
//    réception − latence de la connexion (le `timestamp` du serveur n'est pas lu) ; `navigation.datetime` : repère
//    d'horloge. Valeurs reçues moins de `signalKCacheNs` après le « hello » d'une connexion : dernières valeurs gardées
//    par le serveur, écartées et comptées. Position : qualité (`methodQuality`, satellites, HDOP) de la dernière reçue
//    de la même source ; le serveur envoie la qualité d'un message après sa position (129029, GGA) : chaque position
//    ouvre une « seconde » de `signalKMergeNs`, et une qualité reçue dans cette seconde corrige la position retenue
//    si elle vient du même PGN ou, venue de NMEA 0183 (`source.sentence`), de n'importe quelle phrase (GGA après RMC,
//    comme la fusion de RMC et GGA) ; une position d'une autre phrase NMEA 0183 dans la seconde (GGA après RMC) est
//    écartée. Sans qualité encore reçue : NMEA 0183, code 1 en attendant ; sinon (129025 avant tout 129029), position
//    écartée jusqu'à `signalKQualityWaitNs` après la première, puis code 1. Qualité de code non valable : fix perdu
//    annoncé.
//    Route et vitesse fond (valeurs séparées) rattachées à la dernière position quand les deux sont reçues à moins
//    de `signalKMergeNs` (comme 129026). Profondeur :
//    `belowTransducer` ; chemin DPT, DBT (DPT remplace DBT, `source.sentence`) ou unique. Cap vrai (rang 0), sinon
//    magnétique + déclinaison de la même source (rang 2) ; assiette et pilonnement (positif vers le haut).
//    Sources ignorées (`ignoredSources`, A-VALIDER Q42 c bis 3, toutes connexions : émetteur NMEA 0183, adresse
//    NMEA 2000, `$source`) : rien n'en est lu (comptées).
// Recette 0.11 (A-VALIDER Q44 a) : arrêts d'un serveur Signal K. Un serveur retient parfois tous ses messages
//    (signalk-server 2.38.0 : 0,3 à 0,65 s toutes les 60 s) puis les livre d'un coup ; son `timestamp` est posé après
//    l'arrêt. Connexion « active » : au moins `skBusyMessages` intervalles entre messages connus (les `skBusyMessages`
//    derniers, ceux d'au plus `skStallNs`), de médiane au plus `skStallNs` / 5. Arrêt : connexion active muette plus
//    de `skStallNs` (de la réception d'avant, `stallFrom`, à celle d'après, `stallAt`). Pour chaque valeur (clé
//    `$source` + chemin), cadence = médiane des `skCadenceGaps` derniers intervalles de réception hors arrêt
//    (élément (n − 1) / 2 du tri), dispersion = q3 − q1 (éléments 3n / 4 et n / 4) ; régulière si n ≥ 8 et
//    4 × dispersion ≤ cadence. Rafale : réceptions moins de la durée de l'arrêt après `stallAt`. Dans la rafale,
//    valeur dont la précédente est arrivée avant l'arrêt, puis les suivantes de la même clé : instant = précédent
//    (redaté) + cadence, tant qu'il reste avant la réception de plus de max(10 ms, 3 × dispersion / 2) ; sinon
//    réception (fin du redatage, comme après la rafale). Pas de redatage si l'écart à la réception dépasse
//    la durée de l'arrêt + cadence (cycles manqués). Sonde redatée : thu += vitesse × √(pas) × dispersion / 1,349.
//    Source irrégulière : ses profondeurs reçues dans la rafale (moins de la durée de l'arrêt après `stallAt`) sont
//    douteuses. Sonde redatée : ses attentes (position, cap, assiette, pilonnement suivants) comptent depuis sa
//    réception, pas depuis son instant redaté (les mesures suivantes arrivent dans la même rafale). Instants redatés : aussi ceux des positions, caps, assiettes, pilonnements et repères d'horloge.
// Recette 0.12 (T19d) : sonars au protocole Ping (encodages `ping-1d`, `ping-omniscan450`). Les morceaux du flux
//    enregistrés dans le brut (trames et octets hors trame) sont redécoupés et décodés par libs/sonar (PingStream,
//    un par connexion : rejeu = direct) :
//  - Ping 1D : un sondeur par connexion (clé des réglages : nom de la connexion), chemin unique « Ping 1D » ; une
//    sonde par ping dont la distance est trouvée (distance 0 : aucune ; confiance non utilisée), instant = réception −
//    latence du sondeur, profondeur sous la surface par l'immersion réglée (sinon sous le transducteur, « douteux »),
//    mêmes corrections, position, qualité, thu, tvu que les autres sondeurs ; `chan` 0 (primaire), `f_khz` 115 et,
//    quand le fond lu sur le profil s'accorde avec la distance (libs/sonar EchoBottom, PingBottom des journaux), `bi`,
//    `e1`, `e2` **bruts** (sans normalisation selon la profondeur, qui demande toute la voie) ;
//  - Omniscan 450 : aucune sonde ; ses pings latéraux, comme ceux du Ping 1D, sont rendus par pollSonar (option
//    `sonarPings`, service : échogramme et mosaïque en direct) avec leur heure GNSS et le point de navigation à leur
//    instant (mêmes règles que la piste de pollNav ; sans position : rendus sans navigation) ;
//  - ascii_text « SIMULATED » sur la connexion : source simulée (comme $PHBSIM).
// Phrases à somme fausse ou absente, unités N2K illisibles : jamais utilisées (elles sont dans le brut).
// onSentence : fils des connexions ; poll et lectures d'état : fil du service. Toutes les méthodes sont sûres entre
// fils.
#pragma once

#include "bathycore/model/Hbj.h"
#include "bathycore/sonar/PingProtocol.h"

#include "decode/Nmea2000.h"
#include "decode/SignalK.h"
#include "process/Clock.h"
#include "process/PathOffset.h"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace hb::process {

// Incertitude verticale d'un sondeur (écarts-types, m) : a + b × profondeur, immersion (recette 0.9, Q41)
struct TvuParams {
  double aM = 0.10;
  double b = 0.005;
  double draftM = 0.05;
};

struct RecipeOptions {
  bool sessionSimulated = false;
  int64_t pathWindowNs = 3000000000LL;    // choix du chemin d'un sondeur sans DPT
  int64_t positionWaitNs = 3000000000LL;  // attente de la position suivante
  int64_t maxFixGapNs = 3000000000LL;     // positions plus espacées : pas d'interpolation
  int64_t drMaxNs = 10000000000LL;        // estime : « douteux » puis « rejeté » (§ 2 bis, dr_max_s = 10 s)
  int64_t gnssSilenceNs = 3000000000LL;   // récepteur muet au plus tard après (recette 0.6 : 1,5 × intervalle)
  // recette 0.6 (A-VALIDER Q39) : choix du récepteur, contrôles, estime de HydroBridge
  int64_t gnssSilenceMinNs = 1000000000LL;  // récepteur muet au plus tôt après
  int64_t gnssBetterNs = 5000000000LL;      // autre récepteur meilleur depuis : changement
  int64_t drStartMaxAgeNs = 3000000000LL;   // estime : dernière position valide de moins de 3 s au début de la coupure
  int64_t drHoldNs = 60000000000LL;         // estime de HydroBridge : au-delà, sondes écartées
  double drK = 0.05;                        // thu de l'estime : k × distance parcourue (dr_max_s, k : § 8 point 9)
  double headingErrDeg = 1.0;               // recette 0.7 : thu += bras de levier horizontal × cette erreur de cap
  double timeErrS = 0.02;                   // recette 0.8 : thu += vitesse × cette erreur de temps (Q40 a)
  double jumpMinM = 10.0, jumpFactor = 3.0;
  int jumpConfirm = 3;
  int freezeRepeats = 3;
  double freezeMinSpeedMs = 0.5;
  double hdopMax = 5.0;
  int satsMin = 4;
  // immersion du transducteur (m, positive vers le bas) : clé « connexion/émetteur » (ex. « sonde/SD ») ou
  // « connexion »
  std::map<std::string, double> transducerDepth;
  // décalage du transducteur par rapport au point de position GNSS (m : avant, tribord, bas), même clé
  std::map<std::string, std::array<double, 3>> offset;
  // recette 0.9 (A-VALIDER Q41) : incertitude verticale ; réglages du sondeur (même clé), sinon ceux par défaut
  TvuParams tvuDefault;
  std::map<std::string, TvuParams> tvu;
  double tvuHeaveM = 0.05;            // pilonnement appliqué (écart-type, m)
  double tvuHeaveMissingM = 0.25;     // pilonnement non appliqué : forfait (écart-type, m)
  double tvuAttitudeMissingDeg = 5;   // assiette non appliquée : bras de levier horizontal × sin(cet angle)
  // recette 0.10 (A-VALIDER Q42) : sources ignorées par connexion (émetteur 0183, adresse N2K, `$source`)
  std::map<std::string, std::set<std::string>> ignoredSources;
  int64_t signalKCacheNs = 1000000000LL;        // après le « hello » : valeurs du cache du serveur, écartées
  int64_t signalKQualityWaitNs = 3000000000LL;  // position sans `methodQuality` : code 1 après ce délai
  int64_t signalKMergeNs = 300000000LL;         // RMC et GGA d'une même seconde (positions de phrases différentes)
  // recette 0.11 (A-VALIDER Q44 a) : arrêts d'un serveur Signal K, valeurs redatées à la cadence de leur source
  int64_t skStallNs = 250000000LL;  // connexion active muette au-delà : arrêt
  size_t skBusyMessages = 20;       // intervalles entre messages gardés pour juger la connexion active
  size_t skCadenceGaps = 15;        // intervalles gardés par valeur (cadence)
  bool useHeading = true, useAttitude = true, useHeave = true;  // « auto » / « none » (Q34 b)
  // variante de $PASHR par connexion : « novatel », « sbg », « sbg_wassp » ; absente : pilonnement écarté
  std::map<std::string, std::string> pashrVariant;
  double cogMinSpeedMs = 0.5;              // route fond prise comme cap au-delà (Q34 c)
  int64_t headingHoldNs = 30000000000LL;   // dernier cap connu gardé
  // mesures plus espacées, ou capteur muet : pas de correction (Q34 d) ; recette 0.5 (Q38 a) : 1,5 × intervalle
  // habituel de la source (médiane sur `attitudeGapWindowNs`), entre `attitudeGapNs` et `attitudeGapMaxNs`
  int64_t attitudeGapNs = 1000000000LL;
  int64_t attitudeGapMaxNs = 3000000000LL;
  int64_t attitudeGapWindowNs = 10000000000LL;
  // recette 0.4 (Q37) : heure GNSS (faux : heure du PC, essais seulement : sondes de la recette 0.3)
  bool gnssClock = true;
  ClockOptions clock;
  // latence d'un sondeur (ns, mesure → réception), même clé que l'immersion (Q37 b)
  std::map<std::string, int64_t> sounderLatencyNs;
  // latence des messages sans heure d'une connexion, sauf les sondeurs (ns, Q37 c) ; aussi celle de ses repères
  std::map<std::string, int64_t> connectionLatencyNs;
  // écart entre deux chemins (information) : calcul toutes les `pathOffsetEveryNs` (0 : jamais)
  int64_t pathOffsetEveryNs = 10000000000LL;
  PathOffsetOptions pathOffset;
  // piste de navigation (T14c, post-traitement sonar) : un point toutes les `navTrackNs` (heure de la recette), lu par
  // pollNav ; 0 : aucune (direct). Sans effet sur les sondes ; pas dans la description de la recette.
  int64_t navTrackNs = 0;
  // recette 0.12 (T19d) : pings des sonars au protocole Ping rendus par pollSonar (service : échogramme et mosaïque en
  // direct) ; sans effet sur les sondes ; pas dans la description de la recette. File bornée à `sonarQueueMax`
  // pings (les plus anciens écartés, comptés) si personne ne les lit.
  bool sonarPings = false;
  size_t sonarQueueMax = 20000;
  bathycore::sonar::BottomOptions bottom;  // fond et attributs des pings du Ping 1D
};

// Variante de $PASHR connue ; `heaveDown` : pilonnement de la phrase positif vers le bas
bool PashrVariant(const std::string& v, bool* heaveDown = nullptr);

// Connexion vue par la recette (même ordre que les connexions de l'acquisition)
struct RecipeSource {
  std::string name;       // nom de la connexion
  std::string transport;  // « UDP:0.0.0.0:10110 »…
  std::string encoding = "nmea0183";  // encodage du canal du brut : nmea0183, n2k-ydraw, n2k-actisense-ascii…
};

struct RecipeStream {
  int id = 0;           // flux C2 (à partir de 1)
  std::string sensor;   // « Sondeur SD (DPT, UDP:0.0.0.0:10110) »
  std::string path;     // « DPT » | « DBT » | « PGN 128267 » | « Ping 1D »
  int source = 0;       // indice de la connexion
  std::string talker;   // émetteur 0183 (« SD ») ou adresse N2K en décimal (« 35 »)
  bool simulated = false;
  bool active = true;   // faux : remplacé par un autre chemin du même sondeur
  uint64_t soundings = 0;
  uint64_t orderRefused = 0;
  double rateHz = 0;    // sur les 10 dernières secondes
  // recette 0.12 : voie (code C2, 255 inconnue), fréquence (kHz, 0 inconnue), attributs de fond (bi, e1, e2) possibles
  uint8_t chan = 255;
  uint16_t fKHz = 0;
  bool attributes = false;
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
  // recette 0.6 : estime de HydroBridge (récepteur suivi muet, figé ou sans fix) ; route (°) et vitesse (m/s)
  bool hbDr = false;
  double drCogDeg = -1, drSpeedMs = -1;
  int receivers = 0;  // récepteurs vus
  // recette 0.7 (état visible, A-VALIDER Q39 f) : récepteur suivi (« n2k/10 »), dernier message de position
  // (« PGN 129029 », « GGA »…), âge de l'estime en cours (ns, -1 sans estime ; heure de la recette)
  std::string receiver, sentence;
  int64_t drAgeNs = -1;
};

// Point de la piste de navigation (T14c) : position du point de référence (celui dont le GNSS donne la position, sans
// décalage), mêmes règles que les sondes (interpolation, estime de HydroBridge, état, fix, thu) ; cap, assiette et
// pilonnement interpolés à son instant quand ils sont connus ; heure GNSS (ou heure du PC : `systemTime`)
struct RecipeNavPoint {
  int64_t utcNs = 0;
  double lat = 0, lon = 0;
  int fix = 0;
  int state = 0;  // 0 valide, 1 douteux, 2 rejeté (contrat C2 § 2 bis)
  bool deadReckoning = false, simulated = false, systemTime = false;
  double thuM = -1;  // -1 : inconnue
  bool hasHeading = false, hasAttitude = false, hasHeave = false;
  double headingDeg = 0, rollDeg = 0, pitchDeg = 0, heaveM = 0;  // pilonnement positif vers le haut
};

// Changement de récepteur (recette 0.6, information)
struct RecipeGnssSwitch {
  int64_t utcNs = 0;
  std::string from, to;  // « n2k/10 », « gnss0183/GP » (connexion/émetteur ou adresse) ; from vide : premier
};

// Période d'estime (recette 0.7, info et rejeu) : estime annoncée par le récepteur suivi (code 6), ou estime de
// HydroBridge (de la dernière position valide à la dernière sonde placée à l'estime)
struct RecipeDrPeriod {
  bool hb = false;
  std::string receiver;  // récepteur (estime du récepteur) ou celui de la position de départ
  int64_t startUtcNs = 0, endUtcNs = 0;
};
// Résumé de la qualité GNSS d'une session (A-VALIDER Q39 f)
struct RecipeGnssSummary {
  std::map<int, double> fixSeconds;  // code fix → durée (s) des positions du récepteur suivi (écart ≤ 3 s)
  std::vector<RecipeDrPeriod> drPeriods;  // dans l'ordre du début
  uint64_t jumps = 0, frozen = 0;          // positions écartées : sauts, périodes de position figée
  std::vector<RecipeGnssSwitch> switches;  // changements de récepteur
};

// Source d'une correction (état visible, message status « nav »)
struct RecipeNavSource {
  bool known = false;
  int source = -1;       // connexion
  std::string sentence;  // « HDT », « THS », « HDG », « PASHR », « XDR », « COG » (route fond), « PGN 127250 »…
  int address = -1;      // NMEA 2000 : adresse source de l'appareil
  std::string variant;   // $PASHR : variante réglée
  double rateHz = 0;     // sur les 10 dernières secondes
};
struct RecipeNav {
  RecipeNavSource heading, attitude, heave;
  bool pashrVariantMissing = false;  // $PASHR reçue d'une connexion sans variante réglée : pilonnement écarté
};

struct RecipeCounters {
  uint64_t depthSentences = 0;  // DPT / DBT justes reçues
  uint64_t otherPath = 0;       // du chemin non retenu (restent dans le brut)
  uint64_t noPosition = 0;      // sondes écartées faute de position
  uint64_t produced = 0;
  uint64_t noHeading = 0;       // décalage horizontal non nul non appliqué faute de cap
  uint64_t noAttitude = 0;      // décalage non nul sans correction d'assiette
  uint64_t noHeave = 0;         // sondes sans pilonnement alors qu'une source de pilonnement a été vue
  uint64_t n2kMessages = 0;     // messages NMEA 2000 complets
  uint64_t n2kIncomplete = 0;   // fast-packets écartés (trame perdue)
  uint64_t n2kUnreadable = 0;   // unités N2K illisibles
  uint64_t systemTime = 0;      // sondes datées à l'heure du PC (aucune heure GNSS, recette 0.4)
  uint64_t clockFallback = 0;   // mesures datées par leur réception : heure en désaccord avec l'horloge
  uint64_t timeBackwards = 0;   // mesures écartées : instant antérieur à la précédente de la même source
  // recette 0.6 (A-VALIDER Q39)
  uint64_t gnssJumps = 0;       // positions écartées : saut
  uint64_t gnssNewTracks = 0;   // nouvelles traces acceptées après un saut (positions concordantes)
  uint64_t gnssFrozen = 0;      // périodes de position figée
  uint64_t gnssSwitches = 0;    // changements de récepteur
  uint64_t hbDeadReckoning = 0; // sondes à l'estime de HydroBridge
  uint64_t weakGeometry = 0;    // sondes douteuses : HDOP élevé ou trop peu de satellites
  // recette 0.10 (A-VALIDER Q42)
  uint64_t ignored = 0;            // messages ou valeurs de sources ignorées
  uint64_t signalKCached = 0;      // valeurs Signal K du cache du serveur (après le « hello »), écartées
  uint64_t signalKUnreadable = 0;  // messages Signal K illisibles
  // recette 0.11 (A-VALIDER Q44 a)
  uint64_t signalKStalls = 0;      // arrêts du serveur Signal K reconnus
  uint64_t signalKRedated = 0;     // valeurs redatées à la cadence de leur source
  uint64_t signalKDoubtful = 0;    // profondeurs d'une source irrégulière reçues dans une rafale : douteuses
  // recette 0.12 (T19d) : sonars au protocole Ping
  uint64_t pingEchoes = 0;         // pings du Ping 1D reçus
  uint64_t pingNoBottom = 0;       // … sans fond (distance 0) : pas de sonde
  uint64_t pingAttributes = 0;     // … avec bi, e1, e2 (fond lu sur le profil en accord avec la distance)
  uint64_t pingSide = 0;           // pings latéraux de l'Omniscan reçus
  uint64_t sonarDropped = 0;       // pings écartés de la file de pollSonar (personne ne les lit)
};

// Ping d'un sonar au protocole Ping (recette 0.12, pollSonar) : heure GNSS de son instant (réception − latence du
// sondeur ; heure du PC sans repère : `systemTime`), point de navigation à cet instant s'il est connu (mêmes règles que
// la piste de pollNav : position du point de référence, cap, assiette), données du ping
struct RecipeSonarPing {
  int source = 0;
  int64_t utcNs = 0;
  bool systemTime = false;
  bool hasNav = false;
  RecipeNavPoint nav;
  bool simulated = false;  // session simulée ou source simulée (ascii_text « SIMULATED »)
  std::shared_ptr<const bathycore::sonar::PingEcho> echo;      // sondeur (Ping 1D)
  std::shared_ptr<const bathycore::sonar::PingSideScan> side;  // latéral (Omniscan 450)
};

// Horloge de la recette (état visible, info, rejeu)
struct RecipeClockJump {
  int64_t utcNs = 0;   // heure GNSS du saut
  int64_t stepNs = 0;  // + : l'heure GNSS avance
  bool sourceChanged = false;
};
struct RecipeClock {
  bool gnss = false;            // heure GNSS (sinon heure du PC)
  int source = -1;              // connexion de la source
  std::string device;           // émetteur NMEA 0183 (« GP ») ou adresse NMEA 2000 (« 10 »)
  std::string sentence;         // dernier repère : « GPZDA », « PGN 126992 »…
  int64_t pcMinusGnssNs = 0;    // écart de l'horloge du PC (valable si gnss)
  int64_t lastMarkAgeNs = -1;   // âge du dernier repère de la source
  uint64_t marks = 0, rejected = 0;
  std::vector<RecipeClockJump> jumps;
};

// Écart mesuré entre deux sondeurs (consigne T10 point 4) : `ahead` reçu `offsetNs` avant `behind` pour une même
// profondeur ; clés « connexion/émetteur » (« n2k/35 », « nmea/SD »), comme les réglages des sondeurs
struct RecipePathOffset {
  std::string ahead, behind;
  int64_t offsetNs = 0;  // ≥ 0
  int64_t atUtcNs = 0;   // heure de la mesure (fin de la fenêtre)
  int points = 0;
  double residualM = 0, signalM = 0;
};

class DirectRecipe {
 public:
  // `utcNs` : heure UTC (ns) d'une heure monotone de la session (RawRecorder::utcNs)
  DirectRecipe(const RecipeOptions& o, std::vector<RecipeSource> sources, std::function<int64_t(int64_t)> utcNs);

  void onSentence(int source, int64_t monoNs, std::string_view sentence);
  // Sondes prêtes jusqu'à `nowMono` (position connue ou attente dépassée), ajoutées à `out`, dans l'ordre de chaque
  // flux. Champs : t, lat, lon, z, état, simulé, estime, flux, fix, thu, tvu (masque kFix | kThu | kTvu).
  void poll(int64_t nowMono, std::vector<bathycore::model::Sounding>& out);
  // Piste de navigation (options.navTrackNs > 0) : points prêts jusqu'à `nowMono`, ajoutés à `out` dans l'ordre ;
  // points sans position (aucune, ou trop ancienne) écartés
  void pollNav(int64_t nowMono, std::vector<RecipeNavPoint>& out);
  // Pings des sonars au protocole Ping (options.sonarPings) prêts jusqu'à `nowMono` (position suivante reçue ou attente
  // dépassée), dans l'ordre de réception
  void pollSonar(int64_t nowMono, std::vector<RecipeSonarPing>& out);

  std::vector<RecipeStream> streams() const;
  RecipeGnss gnss() const;
  RecipeCounters counters() const;
  RecipeNav nav() const;
  RecipeClock clock() const;
  // Changements de récepteur GNSS (recette 0.6)
  std::vector<RecipeGnssSwitch> gnssSwitches() const;
  // Résumé de la qualité GNSS depuis le début (recette 0.7 : info, rejeu)
  RecipeGnssSummary gnssSummary() const;
  // Dernier écart valable de chaque paire de sondeurs (information seulement)
  std::vector<RecipePathOffset> pathOffsets() const;
  // Options de la recette (latences appliquées : état visible)
  const RecipeOptions& options() const { return o_; }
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
    // recette 0.7 : estime du récepteur (fix 6) : précision de la dernière position valide avant elle (-1 :
    // inconnue) et chemin parcouru depuis (m)
    double drBase = -1, drDist = 0;
    double cog = -1;       // route fond vraie (°), -1 inconnue
    int64_t recv = 0;      // réception de la position
    int64_t cogRecv = 0;   // réception de la route fond
    double sog = -1;       // vitesse fond (m/s), -1 inconnue
    int rx = -1;           // récepteur (Gnss::id)
  };
  struct Gnss {
    int id = 0;            // ordre d'apparition
    std::string name;      // « n2k/10 »
    std::string sentence;  // dernier message de position (« PGN 129029 », « GGA », « RMC »)
    std::deque<Fix> fixes;
    int64_t lastMono = 0;
    int64_t lastRecv = 0;  // réception de la dernière position acceptée
    std::deque<int64_t> recvs;  // réceptions des positions acceptées des 10 dernières s (intervalle habituel)
    int64_t drStart = -1;
    // dernière route et vitesse fond reçues (VTG, RMC, 129026) et leur réception
    double cog = -1, sog = -1;
    int64_t velRecv = 0;
    bool hasVel = false;
    // contrôles (recette 0.6)
    bool hasRef = false;
    Fix ref;                 // dernière position valide acceptée (référence des sauts)
    std::vector<Fix> cand;   // positions écartées concordantes (nouvelle trace possible)
    bool hasLast = false;    // dernière position reçue (acceptée ou non)
    double lastLat = 0, lastLon = 0;
    double movingSpeed = -1; // vitesse entre les deux dernières positions acceptées différentes
    int same = 0;            // répétitions de la position précédente
    bool frozen = false;
    int64_t lostRecv = -1;   // 129029 sans position (fix perdu annoncé)
    int64_t todSeen = -1;    // heure de la dernière position 0183 reçue (RMC et GGA d'une même seconde)
    bool todAccepted = false;
    // N2K : qualité du dernier 129029 (prise par les 129025 qui suivent)
    bool n2kQuality = false;
    int n2kFix = 0, n2kSats = -1;
    double n2kHdop = -1;
    int64_t lag29 = -1;  // réception − instant du dernier 129029 (pris par les 129025)
  };
  struct Pending {
    int64_t mono = 0;  // instant de la mesure (heure de la recette)
    int64_t recv = 0;  // réception
    double z = 0;
    double below = 0;       // profondeur sous le transducteur reçue
    bool doubtful = false;  // immersion inconnue
    bool lateDoubtful = false;  // source Signal K irrégulière reçue après un arrêt du serveur (recette 0.11)
    double timeErrS = 0;    // erreur de temps ajoutée par le redatage (recette 0.11)
    int64_t shift = 0;      // réception − instant redaté : attentes comptées depuis la réception (recette 0.11)
    std::array<double, 3> offset{{0, 0, 0}};
    TvuParams tvu;  // réglages d'incertitude verticale du sondeur (recette 0.9)
    // recette 0.12 : attributs de fond d'un ping du Ping 1D (champs de la sonde)
    bool attrs = false;
    float bi = bathycore::model::kNoValue, e1 = bathycore::model::kNoValue, e2 = bathycore::model::kNoValue;
    uint8_t chan = bathycore::model::kChanUnknown;
    uint16_t fKhz = bathycore::model::kFkhzUnknown;
  };
  // Grandeur mesurée par une source (cap, assiette, pilonnement)
  struct Sample {
    int64_t mono = 0;
    double v = 0;
  };
  enum Quantity { kHeading = 0, kAttitude = 1, kHeave = 2, kQuantities = 3 };
  struct Provider {
    int source = 0;
    int address = -1;      // N2K
    std::string sentence;  // « HDT »…
    std::string variant;
    int rank[kQuantities] = {0, 0, 0};
    int64_t last[kQuantities] = {0, 0, 0};
    std::deque<Sample> heading, roll, pitch, heave;
    std::deque<int64_t> recent[kQuantities];
  };
  using ProviderKey = std::pair<int, std::string>;  // connexion × adresse de la phrase (N2K : « 10:127250 »)
  struct Sounder {
    int source = 0;
    std::string talker;
    int64_t firstMono = 0;
    int path = 0;  // 0 pas encore choisi, 1 DPT, 2 DBT, 3 PGN 128267, 4 Ping 1D
    std::vector<std::pair<int64_t, Pending>> dbtWait;  // DBT reçues avant le choix
    int stream = -1;  // indice dans streams_
    std::vector<DepthSample> series;  // profondeurs reçues du chemin retenu (écart entre chemins)
  };

  void addStream(Sounder& s, int path);
  // Profondeur reçue d'un sondeur ; `path` : 1 DPT, 2 DBT, 3 PGN 128267, 4 Ping 1D (attributs : pingAttr_)
  void onDepth(int source, const std::string& talker, int path, int64_t mono, double below, bool hasOffset,
               double offset);
  void onN2k(int source, int64_t mono, const decode::N2kMessage& m);
  void onSignalK(int source, int64_t mono, std::string_view msg);
  void onSignalKValue(int source, int64_t mono, const decode::SignalKValue& v);
  bool ignoredSource(int source, const std::string& name) const;
  void addN2kSample(int source, const decode::N2kMessage& m, Quantity q, int64_t mono);
  // `nav` non nul : point de la piste (T14c) : cap, assiette, pilonnement rendus, aucun compteur ni résumé touché
  bool resolve(const Pending& p, int64_t nowMono, bathycore::model::Sounding& out, bool& wait, bool& system,
               RecipeNavPoint* nav = nullptr);
  // Recette 0.6 : position reçue d'un récepteur (contrôles, piste, choix) ; `merge` : même seconde 0183 (RMC + GGA)
  bool addPosition(const std::pair<int, std::string>& key, Gnss& g, Fix f, int64_t recv);
  void acceptPosition(const std::pair<int, std::string>& key, Gnss& g, const Fix& f, int64_t recv);
  void mergePosition(const std::pair<int, std::string>& key, Gnss& g, int64_t recv);
  void courseReceived(Gnss& g, double cog, double sog, int64_t recv);
  // Route et vitesse fond (VTG, 129026) rattachées à la dernière position du récepteur (moins de 1 s)
  void attachCourse(Gnss& g, double cog, double sog, int64_t recv);
  // Positions du récepteur suivi postérieures à la fin de la piste : ajoutées
  void syncTrack(const std::pair<int, std::string>& key);
  Gnss& receiver(const std::pair<int, std::string>& key);
  int64_t silence(const Gnss& g) const;
  bool receiverValid(const Gnss& g, int64_t now) const;
  void selectReceiver(int64_t now);
  void switchTo(const std::pair<int, std::string>& key, int64_t now);
  double referenceSpeed(const Gnss& g, int64_t now) const;
  // Estime de HydroBridge à l'instant `t` : `end` = nombre de points de la piste antérieurs à `t`
  struct DrPos {
    double lat = 0, lon = 0, cog = 0, speed = 0;
    double dist = 0;  // distance parcourue depuis la position de départ (m)
    size_t from = 0;  // indice de la position de départ dans la piste
  };
  bool deadReckon(size_t end, int64_t t, DrPos& out) const;
  // Recette 0.7 : estime du récepteur de `x` d'après la position acceptée `prev` du même récepteur (nul : aucune)
  static void drChain(const Fix* prev, Fix& x);
  // thu d'une position (m), négative si inconnue
  double fixThu(const Fix& f) const;
  RecipeGnss gnssState() const;
  int64_t connLatency(int source) const;
  int64_t sounderLatency(int source, const std::string& talker) const;
  // Repère d'horloge (heure GNSS lue dans le message reçu à `recv`)
  void clockMark(int source, const std::string& device, const std::string& sentence, int64_t recv, int64_t gnssNs);
  // Instant d'une mesure datée `gnssNs` (heure du jour si `tod`, -1 : sans heure) reçue à `recv` sur `source`
  int64_t measureTime(int source, int64_t recv, int64_t gnssNs, bool tod);
  // Heure UTC (ns) d'une sonde : 1 ; 0 : attendre le premier repère ; `system` : heure du PC
  int soundingTime(const Pending& p, int64_t now, int64_t& utcNs, bool& system) const;
  // Heure UTC (ns) d'un instant, par le modèle connu à `asOf` (sinon heure du PC)
  int64_t utcAt(int64_t mono, int64_t asOf) const;
  int stateOf(const Fix& f, int64_t mono, bool& dr, bool& weak) const;
  double draft(int source, const std::string& talker, bool& known, std::array<double, 3>& offset) const;
  TvuParams tvuParams(int source, const std::string& talker) const;
  void onAttitude(int source, int64_t mono, std::string_view s);
  void addSample(const ProviderKey& key, Quantity q, int rank, int64_t mono);
  // 1 : valeur ; 0 : absente ; -1 : attendre la mesure suivante
  int interp(const std::deque<Sample>& s, int64_t t, int64_t now, bool angle, double& v) const;
  // Écart permis après la mesure `i` de `s` (recette 0.5)
  int64_t sampleGap(const std::deque<Sample>& s, size_t i) const;
  // Profondeur reçue d'un sondeur, gardée pour l'écart entre chemins
  void keepDepth(Sounder& sd, int64_t recv, double below);
  void computePathOffsets(int64_t endNs);
  // `solved` : route fond prise seulement si reçue au plus tard à cet instant (même résultat en direct et en rejeu)
  int heading(int64_t t, int64_t now, const Fix* a, const Fix* b, double w, int64_t solved, double& deg) const;
  RecipeNavSource navSource(Quantity q) const;

  const RecipeOptions o_;
  const std::vector<RecipeSource> src_;
  const std::function<int64_t(int64_t)> utc_;
  mutable std::mutex m_;
  ClockModel clock_;
  int64_t firstRecv_;  // première phrase reçue
  std::map<std::pair<int, std::string>, Gnss> gnss_;
  std::pair<int, std::string> primary_{-1, std::string()};
  std::deque<Fix> track_;  // piste : positions du récepteur suivi (recette 0.6)
  std::pair<int, std::string> better_{-1, std::string()};  // récepteur meilleur que le suivi, depuis betterSince_
  int64_t betterSince_ = 0;
  std::vector<RecipeGnssSwitch> switches_;
  // résumé de la qualité GNSS (recette 0.7) : durées par code fix, périodes d'estime (heure de la recette)
  struct DrSpan {
    bool hb = false;
    std::string receiver;
    int64_t start = 0, end = 0;
  };
  std::map<int, double> fixSeconds_;
  std::vector<DrSpan> drSpans_;
  bool rxSpanOpen_ = false;                 // estime du récepteur en cours (dernier élément de drSpans_)
  std::map<int64_t, size_t> hbSpans_;       // position de départ → estime de HydroBridge dans drSpans_
  void trackAppended(const Fix& f);
  std::deque<Sample> stw_;  // vitesse surface (VHW, 128259)
  std::string lastGnssSig_;
  std::map<std::pair<int, std::string>, Sounder> sounders_;
  std::vector<RecipeStream> streams_;
  std::vector<std::deque<Pending>> pending_;  // par flux
  std::vector<int64_t> lastT_;                 // par flux, µs
  std::vector<std::deque<int64_t>> recent_;    // par flux : mono des sondes des 10 dernières s
  std::vector<bool> simSource_;                // $PHBSIM vu sur la connexion (N2K : produit HydroSim, 126996)
  std::vector<std::unique_ptr<decode::N2kStream>> n2k_;  // par source ; nul pour NMEA 0183
  // Signal K (recette 0.10) : état par connexion et par `$source`
  struct SkDevice {
    bool hasVar = false;
    double varDeg = 0;                  // déclinaison (magneticVariation)
    double cog = -1, sog = -1;          // route (°) et vitesse fond (m/s) reçues séparément
    int64_t cogRecv = -1, sogRecv = -1;
    int64_t firstPos = -1;              // réception de la première position (attente de la qualité)
    bool quality = false;               // `methodQuality` reçue
    // « seconde » ouverte par la dernière position : réception, origine (phrase ou PGN), position retenue
    int64_t epochRecv = -1;
    std::string epochOrigin;
    bool epochNmea = false, epochAccepted = false;
  };
  struct SkConn {
    bool sk = false;                    // connexion Signal K
    std::string self;                   // contexte du navire (hello)
    int64_t cacheUntil = 0;             // fin des valeurs du cache après le « hello »
    bool hello = false;
    std::map<std::string, SkDevice> dev;
    // arrêts du serveur (recette 0.11)
    int64_t lastArr = -1;                // réception du message précédent
    std::deque<int64_t> msgGaps;         // derniers intervalles entre messages (hors arrêts)
    int64_t stallFrom = -1, stallAt = -1;  // dernier arrêt : réception d'avant, réception d'après
    struct Timing {
      int64_t lastArr = -1, lastT = -1;  // réception et instant retenu de la valeur précédente
      std::deque<int64_t> gaps;          // derniers intervalles de réception hors arrêt
      bool redating = false;
      int steps = 0;                     // valeurs redatées à la suite
    };
    std::map<std::string, Timing> timing;  // par `$source` + chemin
  };
  // Instant d'une valeur Signal K reçue à `mono` (recette 0.11) ; `errS` : erreur de temps ajoutée ; `doubtful` :
  // profondeur d'une source irrégulière dans une rafale
  int64_t skValueTime(SkConn& c, const decode::SignalKValue& v, int64_t mono, double& errS, bool& doubtful);
  // erreur de temps et doute de la profondeur Signal K en cours (onSignalKValue → onDepth)
  double skDepthErrS_ = 0;
  bool skDepthDoubtful_ = false;
  int64_t skDepthShift_ = 0;
  std::vector<SkConn> sk_;
  // recette 0.12 : sonars au protocole Ping (par source ; nul sinon), attributs de la sonde du Ping 1D en cours
  // (onPingEcho → onDepth), file des pings de pollSonar
  std::vector<std::unique_ptr<bathycore::sonar::PingStream>> ping_;
  void onPingEcho(int source, int64_t mono, const bathycore::sonar::PingEcho& e);
  void onPingSide(int source, int64_t mono, const bathycore::sonar::PingSideScan& p);
  const Pending* pingAttr_ = nullptr;
  struct SonarItem {
    int source = 0;
    Pending p;
    std::shared_ptr<const bathycore::sonar::PingEcho> echo;
    std::shared_ptr<const bathycore::sonar::PingSideScan> side;
  };
  std::deque<SonarItem> sonarQ_;
  void queueSonar(SonarItem it);
  RecipeCounters cnt_;
  std::map<ProviderKey, Provider> providers_;
  ProviderKey sel_[kQuantities] = {{-1, std::string()}, {-1, std::string()}, {-1, std::string()}};
  bool heaveSeen_ = false;
  bool pashrVariantMissing_ = false;
  int64_t lastMono_ = 0;     // dernière phrase reçue
  std::string lastNavSig_;   // sources de cap / assiette / pilonnement, horloge, au dernier poll
  bool changed_ = true;
  int64_t lastOffsetEnd_;  // fin de la dernière fenêtre de l'écart entre chemins
  // piste de navigation (T14c) : prochain instant demandé, demandes en attente
  int64_t navNext_;
  std::deque<Pending> navQ_;
  std::map<std::pair<std::string, std::string>, RecipePathOffset> offsets_;
};

}  // namespace hb::process
