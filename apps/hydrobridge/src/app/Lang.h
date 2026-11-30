// OpenBathy - HydroBridge : langue de l'interface (français, anglais)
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

// Textes écrits en français dans le code (Tr("…") de bathycore::util), traduits en anglais par la table
// LangEn.inc (architecture § 5). Une langue pour tout le service (A-VALIDER Q25) : console, messages d'erreur,
// page web ; changée à chaud (lue à chaque traduction). Translate est donné à bathycore::util::SetTranslator au
// démarrage : les messages de libs/ passent par la même table. Essai : tools/check_lang.py (toute chaîne Tr("…")
// de HydroBridge a sa traduction).
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace hb::app {

enum class Language { Fr, En };

void SetLanguage(Language l);
Language CurrentLanguage();
// « fr » / « en »
std::string LanguageCode(Language l);
bool ParseLanguage(const std::string& code, Language& out);
// Langue du système : français si le système est en français, sinon anglais (A-VALIDER Q22, Q25)
Language SystemLanguage();

// Traduction de `fr` dans la langue courante (`fr` lui-même en français ou sans traduction)
const char* Translate(const char* fr);
// Table entière (français, anglais), pour la page web et les essais
const std::vector<std::pair<const char*, const char*>>& EnglishTable();

}  // namespace hb::app
