// OpenBathy - HydroBridge : ligne de commande (info, rejeu, export)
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

// Consigne T06, A-VALIDER Q28 : commandes de l'exécutable `hydrobridge` (sans commande : le service).
//   hydrobridge info    <brut .hbr.mcap | journal .hbj | dossier de session> [--json]
//   hydrobridge rejeu   <dossier de session | brut> [--sortie <dossier>] [--remplacer]
//   hydrobridge rejeu   <dossier de session | brut> --servir [--vitesse <x>] [--config <fichier>]
//   hydrobridge export  <journal .hbj | dossier de session> [--sortie <fichier.csv>] [--rejetees] [--remplacer]
//   hydrobridge --aide | <commande> --aide ; --langue fr|en partout
// Noms français et anglais acceptés (replay, --output, --replace, --include-rejected, --serve, --speed, --help,
// --language) ; l'aide anglaise montre les noms anglais. Codes de sortie : 0 réussi, 1 échec, 2 usage.
// Langue : --langue, sinon celle du fichier de configuration s'il se lit, sinon celle du système (Q25).
#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace hb::cli {

struct CliContext {
  std::function<void(const std::string& line)> out;  // résultats
  std::function<void(const std::string& line)> err;  // erreurs
  const std::atomic<bool>* stop = nullptr;           // Ctrl+C (rejeu, rejeu servi)
  std::string hbVersion;
  // essais du rejeu servi : port du WebSocket imposé (0 : tiré par le système) et port réel annoncé
  int servePort = -1;
  std::function<void(int port)> onServing;
};

// Vrai si `args[1]` est une commande ou l'aide générale (sinon : le service)
bool IsCliCommand(const std::vector<std::string>& args);
int RunCli(const std::vector<std::string>& args, const CliContext& c);

}  // namespace hb::cli
