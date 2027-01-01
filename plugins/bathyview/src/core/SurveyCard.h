// OpenBathy - BathyView : fiche d'identité d'un levé (T25, A-VALIDER Q86)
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

// Auteur, licence, instrument, méthode, accord de partage et remarque d'un levé : saisis par l'utilisateur, tous
// facultatifs, jamais devinés. Fiches complètes dans `BathyView_surveys.json` du dossier de la base, une par source
// (numéro, avec le chemin d'origine pour la retrouver si une version plus ancienne réimporte le fichier). Copie dans
// chaque `.pdb` (table `survey_cards`) SANS auteur ni remarque : un `.pdb` copié seul ne les emporte pas.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace pd {

enum class SurveyMethod { Unknown = 0, SingleBeam, MultiBeam, Swath3D, Lidar, Chart, Other };
constexpr int kSurveyMethods = 7;
// Non précisé vaut refus
enum class SurveySharing { NotStated = 0, No, Yes };

struct SurveyCard {
  std::string author;
  std::string licence;      // code de kSurveyLicences ; vide : inconnue
  std::string licenceText;  // licence « other » seulement
  std::string instrument;
  SurveyMethod method = SurveyMethod::Unknown;
  SurveySharing sharing = SurveySharing::NotStated;
  std::string sharingDate;  // AAAA-MM-JJ : accord donné ou changé
  std::string remark;
  std::string changed;      // dernière modification (UTC) ; vide : fiche jamais remplie

  bool touched() const { return !changed.empty(); }
  bool licenceKnown() const;
};

struct SurveyLicence {
  const char* code;
  const char* label;    // français, à traduire
  const char* english;  // fichiers exportés
};
constexpr int kSurveyLicences = 9;
const SurveyLicence& SurveyLicenceAt(int i);      // 0 : inconnue ; dernière : autre
int SurveyLicenceIndex(const std::string& code);  // code inconnu : « autre »

// Textes dans la langue de l'interface
const char* SurveyMethodLabel(SurveyMethod m);  // français, à traduire
std::string SurveyLicenceName(const SurveyCard& c);
std::string SurveySharingName(const SurveyCard& c);  // « oui (2027-01-01) »
// Textes des fichiers exportés, en anglais, sur une ligne
std::string SurveyLicenceEnglish(const SurveyCard& c);
const char* SurveyMethodEnglish(SurveyMethod m);
std::string SurveySharingEnglish(const SurveyCard& c);

// Champs à changer (plusieurs levés : seulement ceux touchés dans la fenêtre)
struct SurveyCardChange {
  SurveyCard to;
  bool author = false, licence = false, instrument = false, method = false, sharing = false, remark = false;
  bool any() const { return author || licence || instrument || method || sharing || remark; }
};
// Textes nettoyés et bornés (UTF-8 jamais coupé au milieu d'un caractère) ; la date de l'accord ne change que si
// l'accord change. false : rien de différent
bool ApplyCardChange(SurveyCard& c, const SurveyCardChange& ch, const std::string& today, const std::string& nowUtc);
// Réimport qui remplace plusieurs levés : chaque champ vient de la fiche la plus récente où il est rempli ; accord
// « oui » seulement si tous le portaient
SurveyCard MergeCards(std::vector<SurveyCard> cards);

// Instrument proposé, jamais enregistré sans l'accord de l'utilisateur ; vide : rien à proposer.
// Capteurs d'un flux de sondes de HydroBridge (« Sondeur proue (Ping 1D, COM3) », « <journal>/<voie> »)
std::string InstrumentOfSensors(const std::vector<std::string>& sensors);
// Marque d'après l'extension d'un journal de sondeur ; `.dat` : ambigu, vide
std::string InstrumentOfFile(const std::string& path);

// Objet JSON d'une fiche ; `personal` : avec auteur et remarque
std::string SurveyCardJson(const SurveyCard& c, bool personal);
bool ParseSurveyCard(const std::string& json, SurveyCard& c);

// Fichier du dossier de la base
struct SurveyCardEntry {
  SurveyCard card;
  std::string name, path;  // du levé
};
using SurveyCardMap = std::map<int64_t, SurveyCardEntry>;
constexpr const char* kSurveyCardFile = "BathyView_surveys.json";
std::string SurveyCardsToJson(const SurveyCardMap& m);
bool SurveyCardsFromJson(const std::string& text, SurveyCardMap& m, std::string& err);
bool LoadSurveyCards(const std::string& folder, SurveyCardMap& m, std::string& err);  // absent : vide, vrai
bool SaveSurveyCards(const std::string& folder, const SurveyCardMap& m, std::string& err);
// Même fichier d'origine (Windows : casse et séparateurs indifférents) ; un chemin vide ne ressemble à rien
bool SameSurveyPath(const std::string& a, const std::string& b);

}  // namespace pd
