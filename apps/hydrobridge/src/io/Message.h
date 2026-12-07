// OpenBathy - HydroBridge : textes traduits au moment de les montrer (détails des connexions, erreurs)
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

// Détails et erreurs fabriqués dans un fil sans langue d'appareil (connexion, enregistrement) : Msg garde le modèle
// français et ses arguments (texte brut, Msg ou SysMsg), un texte pouvant mêler du brut et des Msg ; Render le
// traduit par bathycore::util::Tr, donc dans la langue courante du fil (A-VALIDER Q45 b), et rend le brut tel quel.
// Rendu aux sorties : état, journal et réponses d'erreur de la page, console. Les modèles passés à Msg("…") sont
// contrôlés comme ceux de Tr("…") (tools/check_lang.py).
#pragma once

#include <initializer_list>
#include <string>
#include <string_view>

namespace hb::io {

std::string Msg(const char* fr, std::initializer_list<std::string> args = {});
// Message du système pour `code` (errno ; GetLastError ou WSAGetLastError sous Windows) : texte d'HydroBridge pour
// les codes courants, sinon celui du système, dans la langue de SetMessageLanguage si le système l'a
std::string SysMsg(long code);
std::string Render(std::string_view s);
// Erreur de bathycore::net (texte français, partagé avec BathyView, qui le traduit lui-même) rendue traduisible ;
// un texte inconnu est gardé tel quel. Le texte venu de CivetWeb après « : » reste en anglais.
std::string NetMsg(const std::string& err);

// Code de la langue courante (« fr », « en », « ru ») pour les messages du système ; sans elle : langue du système
using LanguageCodeFn = const char* (*)();
void SetMessageLanguage(LanguageCodeFn f);

}  // namespace hb::io
