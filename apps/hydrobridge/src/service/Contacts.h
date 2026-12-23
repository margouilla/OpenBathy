// OpenBathy - HydroBridge : contacts repérés sur le sonar latéral (rangement avec la session, GPX, vignettes)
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

// Contacts d'une session (T19e, A-VALIDER Q69) : dossier `<session>/contacts`, fichier `contacts.json` (format
// « hydrobridge-contacts », version 1.0) et une vignette PNG par contact (`<uuid>.png`). Écrits par HydroBridge
// seulement, à chaque changement (fichier remplacé d'un coup). Un contact supprimé laisse son identifiant et son numéro
// (`deleted`) : la suppression est renvoyée par `resume`. `seq` : compteur des changements du produit « contacts » de la
// session ; chaque contact garde le numéro de son dernier changement. `sent` : dernier numéro envoyé à un abonné ; une
// session dont tout n'est pas parti est servie à la prochaine connexion, même après un redémarrage (Q69 h 1).
// Un fichier illisible n'est jamais remplacé : la session refuse alors les contacts.
#pragma once

#include "service/Imagery.h"

#include "bathycore/c2/ContactExport.h"
#include "bathycore/c2/Messages.h"

#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace hb::service {

constexpr int kThumbSide = 128;  // vignette (pixels, Q69 n 1)

struct StoredContact {
  bathycore::c2::Contact c;  // `note` sans « position du journal » (ajouté à l'envoi) ; thumbBox rempli avec `thumb`
  std::string thumb;         // PNG ; vide : pas de vignette
  int64_t seq = 0;
  // repérage
  std::string log, file;     // journal (« live:<connexion> » en direct), nom du fichier
  int channel = -1, chan = -1;
  int64_t tLogUs = 0;        // heure du journal
  double slantM = 0;         // distance oblique signée (bâbord < 0)
  double altitudeM = std::numeric_limits<double>::quiet_NaN();     // hauteur du sonar au-dessus du fond
  double shadowStartM = std::numeric_limits<double>::quiet_NaN();  // ombre mesurée (distances obliques signées)
  double shadowEndM = std::numeric_limits<double>::quiet_NaN();
  bool logPosition = false;  // position du journal (sans navigation de HydroBridge)
  std::string mosaic;        // produit de la mosaïque du journal ou du sonar (vignette)
  // contour (T19e, suite, A-VALIDER Q70 b) : sommets dans l'image [heure du journal µs, ordonnée m] ; au sol dans
  // c.outline ; avec un contour, c.lat / c.lon = son centre et pointLat / pointLon = le point pointé
  std::vector<std::array<double, 2>> outlineImg;
  double pointLat = std::numeric_limits<double>::quiet_NaN(), pointLon = std::numeric_limits<double>::quiet_NaN();
};

struct ContactSet {
  std::string name, dir;         // dossier de la session (nom, chemin)
  std::string session, product;  // UUID de la session, identifiant du produit « contacts »
  int64_t seq = 0, sent = 0;
  std::vector<StoredContact> contacts;     // dans l'ordre de leur création
  std::map<std::string, int64_t> deleted;  // identifiant → numéro du changement
  bool simulated() const;                  // au moins un contact simulé
};
using ContactSetPtr = std::shared_ptr<const ContactSet>;

// Identifiant du produit « contacts » d'une session
std::string ContactsProductId(const std::string& session);
// Contact tel qu'il part vers BathyView (« position du journal » dans la note, Q69 d 1)
bathycore::c2::Contact WireContact(const StoredContact& s);
// Contacts d'une session vus de `fromUs` à `toUs` (µs UTC compris), à écrire par c2::ContactsGpx / ContactsGeoJson
std::vector<bathycore::c2::ContactToExport> ExportContacts(const ContactSet& s, int64_t fromUs, int64_t toUs);
// Vignette tirée des tuiles d'une mosaïque (kThumbSide pixels de son pas, étirement du produit) ; `filled` : pixels
// renseignés. false : le point du contact n'est pas couvert
bool ContactThumb(const ImageryProduct& p, double lat, double lon, std::string& png, double bbox[4], size_t& filled);

// Fichier d'une session ; true et `set` vide de contacts si elle n'en a pas ; false : fichier illisible
bool LoadContactSet(const std::string& dir, ContactSet& set, std::string& err);
bool SaveContactSet(const ContactSet& set, std::string& err);

// Contacts de toutes les sessions du dossier des données (appels de plusieurs fils)
class ContactBook {
 public:
  // Dossier des données et session du service ; relit les fichiers si l'un des deux a changé. `notes` : fichiers
  // illisibles (texte traduit)
  void setPlaces(const std::string& dataDir, const std::string& currentDir, std::vector<std::string>* notes = nullptr);
  ContactSetPtr find(const std::string& dir) const;           // nul : pas de contact
  ContactSetPtr findByName(const std::string& name) const;    // nom du dossier
  // À servir : session du service, sessions changées depuis le lancement ou pas encore envoyées en entier (Q69 h 1)
  std::vector<ContactSetPtr> served() const;
  // Ajoute (`s.c.id` vide : tiré au hasard) ou remplace un contact ; `s` rendu tel que rangé (nom « Contact N » s'il
  // est vide). false et `err` (traduit) si l'écriture échoue
  bool put(const std::string& dir, const std::string& session, StoredContact& s, std::string& err);
  bool remove(const std::string& dir, const std::string& id, std::string& err);
  // Vignette d'un contact existant ; false s'il a disparu ou si l'écriture échoue
  bool setThumb(const std::string& dir, const std::string& id, const std::string& png, const double bbox[4],
                std::string& err);
  // Numéros envoyés aux abonnés (produit → seq) : notés dans les fichiers
  void markSent(const std::map<std::string, int64_t>& sent);

 private:
  ContactSetPtr load(const std::string& dir, std::string& err);  // m tenu
  bool store(std::shared_ptr<ContactSet> s, std::string& err);   // m tenu
  mutable std::mutex m;
  std::string data_, current_;
  std::map<std::string, ContactSetPtr> sets_;     // dossier → contacts
  std::map<std::string, std::string> bad_;        // dossier → erreur (fichier illisible)
  std::map<std::string, bool> touched_;           // sessions changées depuis le lancement
};

}  // namespace hb::service
