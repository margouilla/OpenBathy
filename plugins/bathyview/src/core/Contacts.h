// OpenBathy - BathyView : contacts du sonar latéral reçus de HydroBridge et choix de l'utilisateur (T19e)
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

// Contacts (tâche T19e, A-VALIDER Q69) : épaves, roches, structures… repérées dans l'échogramme de HydroBridge, reçues
// par le contrat C2 et rangées dans la base d'imagerie (table `contacts` du fichier `.pdi` de la cellule du point,
// décision D2). HydroBridge propose ; l'utilisateur valide ou rejette dans BathyView. Son choix est rangé à part, en
// surcouche par UUID (`BathyView_contacts.json`, décision D8), avec une empreinte des valeurs du moment : une mise à jour
// de HydroBridge change les valeurs, jamais le choix (« modifié depuis votre choix »). Un contact supprimé dans
// HydroBridge est retiré s'il n'a pas de choix, sinon gardé et marqué (`gone`). Les messages sont appliqués dans leur
// ordre d'arrivée ; les recevoir deux fois ne change rien.
#pragma once
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace pd {

struct DbContact {
  std::string uuid, session, product;
  int64_t t = 0;               // µs UTC du ping
  double lat = 0, lon = 0;     // WGS84
  std::string kind = "other";  // wreck | rock | structure | other
  std::string name, note;
  double lengthM = std::numeric_limits<double>::quiet_NaN();  // NaN : inconnue
  double widthM = std::numeric_limits<double>::quiet_NaN();
  double heightM = std::numeric_limits<double>::quiet_NaN();  // par la longueur de l'ombre
  bool simulated = false;
  bool gone = false;           // supprimé dans HydroBridge, gardé parce que l'utilisateur l'a validé ou rejeté
  std::string thumb;           // vignette PNG de la mosaïque ; vide : aucune
  double box[4] = {0, 0, 0, 0};  // emprise de la vignette : ouest, sud, est, nord
  std::vector<std::array<double, 2>> outline;  // contour au sol [lat, lon] (T19e, suite) ; vide : aucun
};

// Message de HydroBridge (libs/c2 : `contacts`)
struct ContactUpdate {
  bool remove = false;
  std::vector<DbContact> contacts;  // `remove` : uuid seulement
};

enum class ContactState { Proposed, Accepted, Rejected };

// Empreinte des valeurs montrées à l'utilisateur (la vignette, qui se complète en direct, n'y est pas)
std::string ContactPrint(const DbContact& c);

// Choix de l'utilisateur pour les contacts d'une base ; un contact sans choix est « proposé »
class ContactChoices {
 public:
  struct Choice {
    ContactState state = ContactState::Proposed;
    std::string date, print;
  };
  static const char* FileName() { return "BathyView_contacts.json"; }
  // <dossier>/BathyView_contacts.json (absent : aucun choix, vrai) ; format inconnu ou majeure plus récente : faux
  bool load(const std::string& folder, std::string& err);
  bool save(const std::string& folder, std::string& err) const;  // écrit d'un coup
  ContactState state(const std::string& uuid) const;
  bool changedSince(const DbContact& c) const;  // valeurs changées depuis le choix
  void set(const DbContact& c, ContactState s);  // Proposed : choix retiré
  void forget(const std::string& uuid) { all_.erase(uuid); }
  const std::map<std::string, Choice>& all() const { return all_; }
  static std::string ToJson(const std::map<std::string, Choice>& all);
  static bool FromJson(const std::string& text, std::map<std::string, Choice>& all, std::string& err);

 private:
  std::map<std::string, Choice> all_;
};

// Applique un message à une liste de contacts ; `touched` (facultatif) : identifiants ajoutés, changés ou retirés
void ApplyContactUpdate(std::vector<DbContact>& list, const ContactUpdate& u, const ContactChoices& choices,
                        std::vector<std::string>* touched = nullptr);

std::string ContactKindName(const std::string& kind);   // traduit
std::string ContactStateName(ContactState s);           // traduit
// « ≈ 2,7 m » dans l'unité d'affichage (`k` : facteur depuis le mètre) ; vide si la hauteur est inconnue
std::string ContactHeightText(const DbContact& c, double k, const std::string& unit);
// Étiquette de la carte : nom · hauteur · SIMULATION
std::string ContactLabel(const DbContact& c, double k, const std::string& unit);

}  // namespace pd
