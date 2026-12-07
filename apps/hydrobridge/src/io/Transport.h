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
//  - TCP : client vers hôte:port ;
//  - Signal K (consigne T12, A-VALIDER Q42 a) : client WebSocket d'un serveur Signal K, un message par lecture.
// Chaque lecture attend au plus `timeoutMs` pour que le fil de la connexion puisse s'arrêter vite. Les motifs
// d'échec (`reason`) sont ceux des événements source_lost (note fichiers § 2.7).
// Envoi (renvoi de la navigation vers OpenCPN, consigne T04b) : UdpSender, adresses numériques et adresses des
// interfaces de la machine (contrôle des boucles).
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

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
// détail d'une connexion TCP ou Signal K refusée (A-VALIDER Q42, essai de l'auteur : serveur arrêté)
inline constexpr const char* kNoListener = "aucun serveur n'écoute sur ce port : serveur arrêté ou mauvais port";
// détail d'une connexion SocketCAN hors de Linux (A-VALIDER Q43 c)
inline constexpr const char* kSocketCanLinuxOnly = "SocketCAN n'existe que sous Linux";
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
  // Signal K : jeton d'accès pour les ouvertures suivantes (appelable depuis un autre fil) ; autres : sans effet
  virtual void setToken(const std::string&) {}
  // Port local réellement ouvert (UDP, utile au port 0 des essais) ; 0 sinon
  virtual int localPort() const { return 0; }
};

// Débits acceptés (A-VALIDER Q11)
bool SerialBaudOk(int baud);

std::unique_ptr<Transport> MakeSerial(const std::string& device, int baud);
std::unique_ptr<Transport> MakeUdp(const std::string& bindAddress, int port);
std::unique_ptr<Transport> MakeTcpClient(const std::string& host, int port, int connectTimeoutMs);
std::unique_ptr<Transport> MakeSignalK(const std::string& host, int port, int connectTimeoutMs,
                                       const std::string& token = std::string());
// Bus CAN de Linux (`can0`) ; hors de Linux, l'ouverture échoue (« réglage refusé ») : SocketCanAvailable() faux
std::unique_ptr<Transport> MakeSocketCan(const std::string& itf);
bool SocketCanAvailable();

// ---------------------------------------------------------------- envoi (renvoi de la navigation, consigne T04b)

// Adresse IP numérique (IPv4 ou IPv6), octets dans l'ordre du réseau
struct NetAddress {
  int family = 0;  // 4 ou 6 ; 0 : vide
  unsigned char bytes[16] = {};
  bool operator==(const NetAddress& o) const;
};
// « 192.168.1.20 », « ::1 », « localhost » (→ 127.0.0.1) ; pas de nom à résoudre (aucune attente du réseau)
bool ParseNetAddress(const std::string& text, NetAddress& out);
bool IsAnyAddress(const NetAddress& a);        // 0.0.0.0, ::
bool IsLoopbackAddress(const NetAddress& a);   // 127.0.0.0/8, ::1
bool IsLimitedBroadcast(const NetAddress& a);  // 255.255.255.255

// Adresses de cette machine : celles de ses interfaces, et les adresses de diffusion de ses réseaux IPv4
struct LocalAddresses {
  std::vector<NetAddress> unicast;
  std::vector<NetAddress> broadcast;
};
LocalAddresses ListLocalAddresses();

// Envoi UDP non connecté, non bloquant (la diffusion est permise)
class UdpSender {
 public:
  UdpSender();
  ~UdpSender();
  UdpSender(const UdpSender&) = delete;
  UdpSender& operator=(const UdpSender&) = delete;

  bool open(const NetAddress& to, int port, std::string& detail);
  // 1 : envoyé ; 0 : pas de place dans le tampon du système pendant `timeoutMs` ; -1 : erreur (`detail`)
  int send(const char* data, size_t size, int timeoutMs, std::string& detail);
  void close();

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

}  // namespace hb::io
