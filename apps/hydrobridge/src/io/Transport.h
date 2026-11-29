// OpenBathy - HydroBridge : transports des connexions directes (série, UDP, TCP)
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

// Transports en lecture seule des connexions directes (conception § 4.3 : HydroBridge ouvre lui-même les ports) :
//  - série : Windows (`\\.\COMn`, ouverture exclusive) ; Linux / macOS (termios brut, accès exclusif TIOCEXCL) ;
//    8N1 sans contrôle de flux (A-VALIDER Q11) ;
//  - UDP : écoute d'un port sur une adresse (défaut : toutes les interfaces, A-VALIDER Q12), port exclusif ;
//  - TCP : client vers hôte:port.
// Chaque lecture attend au plus `timeoutMs` pour que le fil de la connexion puisse s'arrêter vite. Les motifs
// d'échec (`reason`) sont ceux des événements source_lost (note fichiers § 2.7).
#pragma once

#include <cstddef>
#include <memory>
#include <string>

namespace hb::io {

// Motifs de source_lost venant du transport
namespace reason {
inline constexpr const char* kPortAbsent = "port absent";
inline constexpr const char* kPortBusy = "port occupé";
inline constexpr const char* kDenied = "accès refusé";
inline constexpr const char* kRefused = "connexion refusée";
inline constexpr const char* kClosed = "connexion fermée";
inline constexpr const char* kUnreachable = "hôte injoignable";
inline constexpr const char* kReadError = "erreur de lecture";
inline constexpr const char* kSettings = "réglage refusé";
}  // namespace reason

class Transport {
 public:
  virtual ~Transport() = default;
  // false : `reason` (motif court) et `detail` (message système) remplis
  virtual bool open(std::string& reason, std::string& detail) = 0;
  // > 0 : octets lus ; 0 : rien pendant `timeoutMs` ; < 0 : transport tombé (`reason`, `detail`), à refermer
  virtual long read(char* buf, size_t cap, int timeoutMs, std::string& reason, std::string& detail) = 0;
  virtual void close() = 0;
  // Vrai si chaque lecture est un datagramme entier (UDP)
  virtual bool datagram() const { return false; }
  // Port local réellement ouvert (UDP, utile au port 0 des essais) ; 0 sinon
  virtual int localPort() const { return 0; }
};

// Débits acceptés (A-VALIDER Q11)
bool SerialBaudOk(int baud);

std::unique_ptr<Transport> MakeSerial(const std::string& device, int baud);
std::unique_ptr<Transport> MakeUdp(const std::string& bindAddress, int port);
std::unique_ptr<Transport> MakeTcpClient(const std::string& host, int port, int connectTimeoutMs);

}  // namespace hb::io
