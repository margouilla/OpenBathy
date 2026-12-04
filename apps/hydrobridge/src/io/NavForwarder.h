// OpenBathy - HydroBridge : renvoi de la navigation vers OpenCPN (NMEA 0183 en UDP)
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

// Renvoi de la navigation vers OpenCPN (consigne T04b, conception § 4.3 et § 9) : HydroBridge ouvre seul les ports
// des instruments ; il renvoie à OpenCPN les phrases reçues **telles quelles** (octets du brut, somme et fin de
// ligne comprises), une phrase par datagramme UDP, dans l'ordre d'arrivée, sans retard ajouté.
// Réglages et valeurs par défaut : A-VALIDER Q20 (actif, 127.0.0.1:10111, toutes les phrases sauf sommes fausses ou
// absentes, $PHBSIM renvoyée).
// Le fil d'une connexion ne fait que filtrer et copier la phrase dans une file bornée (offer) ; un fil d'envoi la
// vide. File pleine : phrase abandonnée pour OpenCPN et comptée ; le brut et les sondes ne sont jamais retardés.
// Boucles : un renvoi vers une adresse et un port qu'écoute une connexion UDP de HydroBridge est refusé au
// démarrage (CheckForwardConfig).
#pragma once

#include "io/Connection.h"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace hb::io {

class UdpSender;

enum class ForwardSelect { All, None, Types };

// Choix des phrases d'une connexion ; une connexion sans filtre renvoie toutes ses phrases
struct ForwardFilter {
  std::string connection;  // nom de la connexion (ConnectionConfig::name)
  ForwardSelect select = ForwardSelect::All;
  std::vector<std::string> types;  // Types : « RMC », « GGA », « DPT »… (quel que soit l'émetteur), « PHBSIM »…
};

struct ForwardConfig {
  bool enabled = true;
  std::string address = "127.0.0.1";  // adresse numérique (IPv4, IPv6) ou « localhost »
  int port = 10111;                    // 10110 : écoute de HydroBridge par défaut (A-VALIDER Q11)
  std::vector<ForwardFilter> filters;
  bool badChecksum = false;  // phrases à somme fausse ou absente (dont les phrases coupées) renvoyées
  bool hbsim = true;         // $PHBSIM (marque de HydroSim) renvoyée, sauf connexion réglée sur « aucune »
  size_t queueBytes = 256u << 10;  // file d'envoi bornée (essais : plus petite)
};

struct ForwardStatus {
  bool enabled = false;
  std::string destination;    // « 127.0.0.1:10111 »
  bool open = false;          // socket d'envoi ouverte
  uint64_t sent = 0;          // phrases renvoyées
  uint64_t filtered = 0;      // écartées par le choix des phrases (connexion, type, $PHBSIM)
  uint64_t badChecksum = 0;   // écartées : somme fausse ou absente
  uint64_t dropped = 0;       // abandonnées : file pleine ou tampon du système plein
  uint64_t sendErrors = 0;    // erreurs d'envoi
  std::string lastError;      // message du système de la dernière erreur
  uint64_t pending = 0;       // phrases en file ou en cours d'envoi (pas encore comptées ci-dessus)
};

// Type d'une phrase pour le filtre : les trois dernières lettres de l'adresse (« GPRMC » → « RMC »), l'adresse entière
// d'une phrase propriétaire (« PHBSIM ») ; vide si ce n'est pas une phrase
std::string SentenceType(std::string_view sentence);

// Vérifie les réglages du renvoi face aux connexions : adresse et port valables, filtres sur des connexions
// connues, types bien formés, et aucune boucle (destination reçue par une connexion UDP de HydroBridge : même
// port, et adresse de cette machine, de diffusion, ou celle de l'écoute). false et `err` (message pour
// l'utilisateur) sinon. Une connexion UDP sur le port 0 (tiré par le système, essais) n'est pas contrôlée.
bool CheckForwardConfig(const ForwardConfig& f, const std::vector<ConnectionConfig>& conns, std::string& err);

class NavForwarder {
 public:
  NavForwarder();
  ~NavForwarder();
  NavForwarder(const NavForwarder&) = delete;
  NavForwarder& operator=(const NavForwarder&) = delete;

  // Réglages vérifiés par l'appelant (CheckForwardConfig). Si la socket d'envoi ne s'ouvre pas, rien n'est renvoyé
  // (status : open faux, lastError) ; l'acquisition n'en dépend pas.
  void start(const ForwardConfig& f, const std::vector<ConnectionConfig>& conns);
  // Arrête le fil d'envoi ; les phrases encore en file sont laissées
  void stop();
  // Fil de la connexion `conn` (indice dans `conns`) : filtre, copie dans la file, ne bloque jamais
  void offer(int conn, std::string_view sentence);
  ForwardStatus status() const;

 private:
  void run();

  struct Rule {
    ForwardSelect select = ForwardSelect::All;
    std::vector<std::string> types;
  };
  std::vector<Rule> rules_;
  bool badChecksum_ = false, hbsim_ = true;
  size_t cap_ = 0;
  std::unique_ptr<UdpSender> out_;
  std::thread th_;
  mutable std::mutex m_;
  std::condition_variable cv_;
  bool stop_ = true;
  std::deque<std::string> q_;
  size_t qBytes_ = 0;
  bool sending_ = false;  // une phrase sortie de la file est en cours d'envoi
  ForwardStatus st_;
};

}  // namespace hb::io
