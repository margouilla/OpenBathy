// OpenBathy - HydroBridge : lecture des messages NMEA 2000 reçus par une passerelle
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

// NMEA 2000 par passerelle (consigne T09, A-VALIDER Q36) : HydroBridge écoute, n'émet jamais rien sur la dorsale.
// Unités de transport, telles qu'enregistrées dans le brut (note fichiers § 2.2, une unité = un message du brut) :
//  - Yacht Devices RAW (`n2k-ydraw`) : une trame CAN par ligne, « hh:mm:ss.sss R 09F80123 01 02 03 04 05 06 07 08 » ;
//    les messages fast-packet sont découpés en trames : réassemblés ici (N2kStream) ;
//  - Actisense N2K ASCII (`n2k-actisense-ascii`) : un message complet par ligne, « Ahhmmss.sss SSDDP PPPPP 0102… » ;
//  - Actisense NGT-1 (`n2k-actisense-ngt1`) : trame binaire BST « DLE STX 93 long prio PGN×3 dest source temps×4 n
//    données somme DLE ETX », octets 0x10 doublés, somme telle que 93 + … + somme = 0 modulo 256.
// Champs des PGN selon canboat (docs/canboat.json) ; valeur « absente » : tous les bits à 1 (non signé) ou plus grand
// positif (signé), et la valeur suivante (« erreur ») : jamais prise pour une mesure.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace hb::decode {

// SocketCan : trame lue sur un bus CAN de Linux (T13, A-VALIDER Q43)
enum class N2kFormat { YdRaw, ActisenseAscii, Ngt1, SocketCan };

// Encodage du canal du brut (note fichiers § 2.2) d'un format ; et l'inverse (false : pas un format N2K lu ici)
const char* N2kEncoding(N2kFormat f);
bool N2kFormatOfEncoding(std::string_view encoding, N2kFormat& f);

struct N2kMessage {
  uint32_t pgn = 0;
  uint8_t priority = 0;
  uint8_t source = 0;
  uint8_t destination = 255;
  std::vector<uint8_t> data;
};

// Trame CAN lue dans une ligne YD RAW
struct CanFrame {
  uint32_t id = 0;  // identifiant 29 bits
  uint8_t size = 0;
  uint8_t data[8] = {};
};
// « hh:mm:ss.sss R|T <id hex> <octets hex> » (fin de ligne facultative) ; false : ligne illisible
bool ParseYdRaw(std::string_view line, CanFrame& out);
// Message `n2k-socketcan` du brut (note fichiers § 2.2) : identifiant 29 bits sur 4 octets gros-boutistes (3 bits
// hauts à 0), puis les 0 à 8 octets de données ; 4 à 12 octets en tout
constexpr size_t kSocketCanHeader = 4;
void WriteSocketCan(const CanFrame& f, std::string& out);
// false : taille hors de 4 à 12 octets, ou bits hauts de l'identifiant non nuls
bool ParseSocketCan(std::string_view unit, CanFrame& out);
// PGN, priorité, source, destination d'un identifiant CAN 29 bits (ISO 11783 : PDU1 si PF < 240)
void CanIdFields(uint32_t id, uint32_t& pgn, uint8_t& priority, uint8_t& source, uint8_t& destination);
// « Ahhmmss.sss SSDDP PPPPP 0102… » ; false : ligne illisible
bool ParseActisenseAscii(std::string_view line, N2kMessage& out);
// Trame BST complète (DLE STX … DLE ETX, octets doublés) ; `badChecksum` : trame lisible mais somme fausse (false
// aussi). false : trame illisible, somme fausse, commande autre que 0x93 (message reçu de la dorsale)
bool ParseNgt1(std::string_view frame, N2kMessage& out, bool* badChecksum = nullptr);

// PGN découpé en fast-packet (liste tirée de canboat ; plage propriétaire 130816–131071 comprise)
bool IsFastPacketPgn(uint32_t pgn);

// Messages d'une connexion N2K : unités de transport → messages complets. Fast-packet (YD RAW) : réassemblé par
// source × PGN, numéro de séquence et rang des trames vérifiés ; trame perdue ⇒ message écarté et compté.
class N2kStream {
 public:
  explicit N2kStream(N2kFormat f) : f_(f) {}
  N2kFormat format() const { return f_; }
  // Unité de transport reçue ; messages complets ajoutés à `out`. false : unité illisible (comptée), dont une ligne
  // sans « \n » (coupée)
  bool push(std::string_view unit, std::vector<N2kMessage>& out);

  uint64_t units() const { return units_; }
  uint64_t unreadable() const { return unreadable_; }      // lignes ou trames illisibles, sommes NGT-1 fausses
  uint64_t messages() const { return messages_; }          // messages complets
  uint64_t incomplete() const { return incomplete_; }      // fast-packets écartés (trame perdue, désordre)

 private:
  struct Partial {
    uint8_t seq = 0;
    uint8_t next = 1;  // rang de la trame attendue
    size_t size = 0;
    N2kMessage msg;
  };
  void frame(const CanFrame& f, std::vector<N2kMessage>& out);

  N2kFormat f_;
  std::map<std::pair<uint8_t, uint32_t>, Partial> partial_;  // source × PGN
  uint64_t units_ = 0, unreadable_ = 0, messages_ = 0, incomplete_ = 0;
};

// ---------------------------------------------------------------- PGN lus (unités SI, angles en degrés)

// 126992 System Time, 129029 GNSS Position Data : heure UTC (ns). 126992 : source de l'heure GPS ou GLONASS
// seulement. false : autre PGN, date ou heure absente
bool N2kGnssTime(const N2kMessage& m, int64_t& utcNs);

// 129029 GNSS Position Data
struct N2kGnssPosition {
  bool hasPosition = false;
  double lat = 0, lon = 0;
  int method = 0;      // code du contrat § 2 bis : 0 aucun … 6 estime, 7 manuel, 8 simulateur (mêmes codes que GGA)
  int satellites = -1;
  double hdop = -1;
};
bool N2kGnss(const N2kMessage& m, N2kGnssPosition& out);
// 129025 Position, Rapid Update ; false : autre PGN ou position absente
bool N2kRapidPosition(const N2kMessage& m, double& lat, double& lon);
// 129026 COG & SOG, Rapid Update, référence vraie seulement ; false : autre PGN, magnétique, valeur absente
bool N2kCogSog(const N2kMessage& m, double& cogDeg, double& sogMs);
// 128267 Water Depth : profondeur sous le transducteur, décalage (positif : du transducteur à la flottaison,
// négatif : à la quille, comme DPT). false : autre PGN ou profondeur absente
bool N2kDepth(const N2kMessage& m, double& belowTransducer, bool& hasOffset, double& offset);
// 127250 Vessel Heading : cap vrai ; référence magnétique : + déviation (si donnée) + déclinaison (obligatoire).
// false : autre PGN, cap absent, magnétique sans déclinaison
bool N2kHeading(const N2kMessage& m, double& trueDeg);
// 127257 Attitude : roulis + tribord vers le bas, tangage + étrave vers le haut (contrat C2 § 1, comme le PGN)
bool N2kAttitude(const N2kMessage& m, bool& hasRoll, double& rollDeg, bool& hasPitch, double& pitchDeg);
// 127252 Heave : positif vers le haut (contrat C2 § 1)
bool N2kHeave(const N2kMessage& m, double& heaveUpM);
// 128259 Speed : vitesse surface (référence eau, m/s) ; false : autre PGN ou vitesse absente (recette 0.6 : estime)
bool N2kWaterSpeed(const N2kMessage& m, double& stwMs);
// 126996 Product Information : modèle, version du logiciel, version du modèle (textes sans remplissage)
struct N2kProduct {
  std::string model, software, modelVersion, serial;
};
bool N2kProductInfo(const N2kMessage& m, N2kProduct& out);
// Produit simulé (HydroSim : logiciel « HydroSim … » ou version de modèle « SIMULATED »)
bool N2kProductSimulated(const N2kProduct& p);
// 60928 ISO Address Claim : NAME (64 bits)
bool N2kAddressClaim(const N2kMessage& m, uint64_t& name);

}  // namespace hb::decode
