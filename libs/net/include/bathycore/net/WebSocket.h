// OpenBathy - libs/net : serveur et client WebSocket (RFC 6455) sur CivetWeb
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

// Transport du contrat C2 (§ 4) : messages texte (un objet JSON) et binaires, sans compression, sans TLS (réseau du
// bord, A-VALIDER Q5). Partie bathycore::net, sans wxWidgets ; CivetWeb 1.16 (deps/, MIT) compilé sans accès aux
// fichiers (NO_FILESYSTEMS), symboles cachés.
//  - WsServer : écoute (adresse, port ; port 0 = tiré par le système), un chemin WebSocket ; une file d'envoi et un
//    fil d'envoi par client, bornés : un client trop lent est fermé (il se reconnecte et rattrape).
//  - WsClient : connexion bornée dans le temps (sondage TCP non bloquant avant la poignée de main), messages reçus
//    dans le fil de lecture de CivetWeb ; close() rend la main en au plus ≈ 2 s.
// Toutes les méthodes peuvent être appelées depuis plusieurs fils ; les rappels ne doivent pas appeler stop() /
// close() de l'objet qui les appelle.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace bathycore::net {

// Message reçu ou à envoyer
struct WsMessage {
  bool binary = false;
  std::string data;
};

class WsServer {
 public:
  using ClientId = uint64_t;
  struct Options {
    std::string address;      // adresse d'écoute IPv4 ; vide : toutes les interfaces
    int port = 10120;         // 0 : port tiré par le système (essais), relu par port()
    std::string path = "/v2"; // chemin de la WebSocket
    size_t maxQueueBytes = 32u << 20;  // file d'envoi d'un client au-delà de laquelle il est fermé
    int threads = 24;         // fils de CivetWeb (un par connexion ouverte)
  };
  struct Handlers {
    std::function<void(ClientId, const std::string& peer)> onOpen;  // peer : « 192.168.4.2:51234 »
    std::function<void(ClientId, WsMessage&&)> onMessage;
    std::function<void(ClientId)> onClose;  // plus aucun envoi possible vers ce client
  };

  WsServer();
  ~WsServer();
  WsServer(const WsServer&) = delete;
  WsServer& operator=(const WsServer&) = delete;

  bool start(const Options& o, Handlers h, std::string& err);
  void stop();  // ferme tous les clients ; rien n'est rappelé après le retour
  bool running() const;
  int port() const;  // port réellement écouté

  // Met le message dans la file du client ; false si le client n'existe plus ou si sa file déborde (il est alors
  // fermé)
  bool send(ClientId c, WsMessage m);
  bool sendText(ClientId c, std::string text) { return send(c, WsMessage{false, std::move(text)}); }
  // Octets en attente d'envoi pour ce client (0 s'il n'existe plus)
  size_t queued(ClientId c) const;
  // Ferme la connexion (trame de fermeture) ; `afterQueued` : après l'envoi des messages déjà en file (ex. un
  // message d'erreur), sinon tout de suite (file abandonnée)
  void close(ClientId c, bool afterQueued = false);

 private:
  struct Impl;
  std::shared_ptr<Impl> d_;
};

class WsClient {
 public:
  struct Handlers {
    std::function<void(WsMessage&&)> onMessage;
    std::function<void()> onClose;  // connexion fermée par le pair ou perdue (pas après close())
  };

  WsClient();
  ~WsClient();
  WsClient(const WsClient&) = delete;
  WsClient& operator=(const WsClient&) = delete;

  // Ouvre ws://host:port/path ; connexion TCP bornée à timeoutMs. false et `err` (français) sinon.
  bool connect(const std::string& host, int port, const std::string& path, int timeoutMs, Handlers h,
               std::string& err);
  bool isOpen() const;
  bool send(const WsMessage& m);
  bool sendText(const std::string& text) { return send(WsMessage{false, text}); }
  void close();

 private:
  struct Impl;
  std::shared_ptr<Impl> d_;
};

}  // namespace bathycore::net
