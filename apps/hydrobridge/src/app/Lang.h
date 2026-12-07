// OpenBathy - HydroBridge : langue de l'interface (français, anglais, russe)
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

// Textes écrits en français dans le code (Tr("…") de bathycore::util), traduits par les tables LangEn.inc (anglais)
// et LangRu.inc (russe, A-VALIDER Q45 b) (architecture § 5). Langue du service (A-VALIDER Q25) : console, journal
// du disque, messages par défaut ; changée à chaud. Langue de chaque appareil (A-VALIDER Q45 b) : un fil qui répond
// à un appareil, ou qui fabrique l'état d'une langue, pose ScopedLanguage ; Translate la suit dans ce fil seulement.
// Translate est donné à bathycore::util::SetTranslator au démarrage : les messages de libs/ passent par les mêmes
// tables. Essai : tools/check_lang.py (toute chaîne Tr("…") de HydroBridge a ses traductions).
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace hb::app {

enum class Language { Fr, En, Ru };

// Toutes les langues, dans l'ordre de l'énumération
const std::vector<Language>& AllLanguages();

void SetLanguage(Language l);
// Langue du fil (ScopedLanguage) sinon langue du service
Language CurrentLanguage();
// Langue du service, même sous ScopedLanguage
Language ServiceLanguage();
// « fr » / « en » / « ru »
std::string LanguageCode(Language l);
bool ParseLanguage(const std::string& code, Language& out);
// Langue du système : français, russe, sinon anglais (A-VALIDER Q22, Q25, Q45 b)
Language SystemLanguage();

// Langue de ce fil le temps d'un bloc (réponse à un appareil, état dans sa langue)
class ScopedLanguage {
 public:
  explicit ScopedLanguage(Language l);
  ~ScopedLanguage();
  ScopedLanguage(const ScopedLanguage&) = delete;
  ScopedLanguage& operator=(const ScopedLanguage&) = delete;

 private:
  int prev_;
};

// Traduction de `fr` dans la langue courante (`fr` lui-même en français ou sans traduction)
const char* Translate(const char* fr);
// Table entière (français → langue) ; vide pour le français. Pour la page web et les essais
const std::vector<std::pair<const char*, const char*>>& LanguageTable(Language l);
inline const std::vector<std::pair<const char*, const char*>>& EnglishTable() { return LanguageTable(Language::En); }

}  // namespace hb::app
