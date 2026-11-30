// bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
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

// Traduction des messages de bathycore::util. Les messages sont écrits en français ; un module qui traduit son
// interface donne sa fonction de traduction une fois au démarrage (PersonalDepth : pd::tr). Sans fonction de
// traduction, les messages restent en français.
#pragma once

#include <initializer_list>
#include <string>

namespace bathycore::util {

// Rend la traduction de `fr` (ou `fr` lui-même) ; la chaîne rendue doit rester valide pendant tout le programme.
using Translator = const char* (*)(const char* fr);

// À appeler avant tout autre appel de util (pas pendant un travail en cours) ; nullptr : messages en français.
void SetTranslator(Translator t);

// Message `fr` traduit par la fonction donnée, sinon `fr`.
const char* Tr(const char* fr);

// Remplace {0}, {1}… de `tpl` par les arguments (modèle traduit d'abord : Format(Tr("port {0} invalide"), {p})) ;
// « {{ » donne « { » ; un numéro sans argument reste tel quel.
std::string Format(const char* tpl, std::initializer_list<std::string> args);

}  // namespace bathycore::util
