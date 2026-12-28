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
//  - Pages HTTP (facultatif) : un gestionnaire appelé pour toute requête HTTP qui n'est pas la WebSocket, sur le même
//    port (page web de HydroBridge, T05) ; contenus fournis par l'appelant (aucun fichier ouvert par CivetWeb).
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
#include <utility>
#include <vector>

namespace bathycore::net {

// Message reçu ou à envoyer
struct WsMessage {
  bool binary = false;
  std::string data;
};

// Client qui ouvre une WebSocket
struct WsPeer {
  std::string address;  // « 192.168.4.2:51234 »
  std::string ip;       // « 192.168.4.2 »
  std::string origin;   // en-tête Origin (navigateur) ; vide sinon
  std::string host;     // en-tête Host
  std::string query;    // après « ? » dans l'adresse de la WebSocket, tel que reçu
};

// Requête HTTP (hors WebSocket) et réponse
struct HttpRequest {
  std::string method;  // « GET », « HEAD »…
  std::string path;    // chemin décodé, sans la requête (« /lang/en.json »)
  std::string query;   // après « ? », tel que reçu
  std::string ip;      // adresse du client
  std::string host;    // en-tête Host
  std::string body;    // corps (POST, PUT : 64 Kio au plus, au-delà coupé)
};
struct HttpResponse {
  int status = 404;
  std::string contentType = "text/plain; charset=utf-8";
  std::string body;
  std::vector<std::pair<std::string, std::string>> headers;  // en-têtes ajoutés
};
using HttpHandler = std::function<void(const HttpRequest&, HttpResponse&)>;

class WsServer {
 public:
  using ClientId = uint64_t;
  struct Options {
    std::string address;      // adresse d'écoute IPv4 ; vide : toutes les interfaces
    int port = 10120;         // 0 : port tiré par le système (essais), relu par port()
    std::string path = "/v2"; // chemin de la WebSocket
    size_t maxQueueBytes = 32u << 20;  // file d'envoi d'un client au-delà de laquelle il est fermé
    int threads = 24;         // fils de CivetWeb (un par connexion ouverte)
    HttpHandler http;         // pages HTTP ; absent : CivetWeb répond 404
  };
  struct Handlers {
    std::function<void(ClientId, const WsPeer& peer)> onOpen;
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
  // Met plusieurs messages dans la file du client d'un seul coup (aucun autre message entre eux : message texte et
  // ses binaires joints, contrat C2 § 4.4) ; même règle de débordement que send()
  bool sendAll(ClientId c, std::vector<WsMessage> msgs);
  // Octets en attente d'envoi pour ce client, message en cours d'écriture compris (0 s'il n'existe plus) : à 0, stop()
  // ne coupe plus aucun message
  size_t queued(ClientId c) const;
  // Ferme la connexion (trame de fermeture) ; `afterQueued` : après l'envoi des messages déjà en file (ex. un
  // message d'erreur), sinon tout de suite (file abandonnée)
  void close(ClientId c, bool afterQueued = false);

 private:
  struct Impl;
  std::shared_ptr<Impl> d_;
};

// Requête HTTP cliente (http://host:port/path, sans TLS ; jeton d'accès Signal K, A-VALIDER Q45 c) : connexion
// bornée à timeoutMs, réponse attendue timeoutMs au plus, corps lu jusqu'à 1 Mio. `body` non vide : envoyé avec
// `contentType`. true et `status` (code HTTP), `response` (corps) ; false et `err` (français) si rien n'est revenu.
bool HttpFetch(const std::string& host, int port, const std::string& method, const std::string& path,
               const std::string& body, const std::string& contentType, int timeoutMs, int& status,
               std::string& response, std::string& err);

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
