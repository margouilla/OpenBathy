// OpenBathy - HydroBridge : connexion NMEA 0183 directe (un fil par connexion)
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

// Connexion directe d'un instrument (consigne T04) : un fil lit son transport (série, UDP, TCP), découpe les
// phrases (NmeaFramer), les écrit dans le canal /raw/<nom> de RawRecorder, et tire des phrases ZDA / RMC les repères
// GNSS de /hb/clock. Passerelle NMEA 2000 (consigne T09, A-VALIDER Q36 : réglage `format`) : unités de transport
// découpées par N2kFramer (lignes YD RAW / Actisense ASCII, trames BST du NGT-1), écrites telles quelles dans un canal
// d'encodage `n2k-…` ; messages réassemblés (decode::N2kStream) pour les repères (PGN 126992 / 129029) et la liste
// des appareils vus (adresse, modèle du PGN 126996, PGN reçus). Signal K (consigne T12, A-VALIDER Q42) : client
// WebSocket d'un serveur, un message JSON par enregistrement (encodage `signalk-delta`), repères tirés de
// `navigation.datetime`, sources vues (`$source`). Rien n'est jamais émis vers la passerelle. États : en attente (rien reçu encore) → active → perdue → active… ; la perte (silence plus
// long que le délai, transport tombé) et le retour sont notés dans /hb/events (source_lost avec motif,
// source_back). Le transport est rouvert périodiquement tant que la connexion tourne.
// Réglages et valeurs par défaut : A-VALIDER Q11 (débit 4800, 8N1, délai de silence 5 s, nouvel essai toutes les
// 2 s) et Q12 (UDP : toutes les interfaces par défaut).
// Sonar au protocole Ping de Blue Robotics (T19c, réglage `format` : « ping1d », « omniscan450 ») : trames découpées par
// libs/sonar (PingFramer : resynchronisation sur « BR », somme de contrôle vérifiée), écrites telles quelles dans un
// canal d'encodage `ping-1d` / `ping-omniscan450`, octets hors trame aussi (le brut garde tout le flux) ; messages
// décodés pour l'état (trames, sommes fausses, octets perdus, pings) ; rien n'est émis vers l'appareil.
#pragma once

#include "bathycore/sonar/PingProtocol.h"

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace hb::decode {
class N2kStream;
}

namespace hb::io {

class RawRecorder;
class Transport;

enum class ConnectionKind { Serial, Udp, Tcp, SignalK, SocketCan };

// Format reçu (A-VALIDER Q36 b) : NMEA 0183, ou NMEA 2000 par une passerelle
// Signal K : format imposé par le type de connexion « signalk » (A-VALIDER Q42 a) ; SocketCan : par le type
// « socketcan » (A-VALIDER Q43 c)
// Ping1d, Omniscan450 : sonar au protocole Ping (T19c)
enum class ConnectionFormat { Nmea0183, YdRaw, ActisenseAscii, Ngt1, SignalK, SocketCan, Ping1d, Omniscan450 };
// Nom du réglage (« nmea0183 », « yd_raw », « actisense_n2k_ascii », « actisense_ngt1 ») et l'inverse
const char* FormatName(ConnectionFormat f);
bool ParseFormatName(const std::string& s, ConnectionFormat& f);
// Encodage du canal du brut (note fichiers § 2.2) : nmea0183, n2k-ydraw, n2k-actisense-ascii, n2k-actisense-ngt1,
// signalk-delta, n2k-socketcan, ping-1d, ping-omniscan450
const char* FormatEncoding(ConnectionFormat f);
inline bool IsPing(ConnectionFormat f) { return f == ConnectionFormat::Ping1d || f == ConnectionFormat::Omniscan450; }
// Encodage d'un canal du protocole Ping (« ping-1d », « ping-omniscan450 ») ; `omniscan` : appareil
bool IsPingEncoding(const std::string& encoding, bool* omniscan = nullptr);
// Réglages du découpage et du décodage selon l'appareil (Ping 1D : charge de 4 Kio au plus ; Omniscan : 64 Kio)
bathycore::sonar::PingFramerOptions PingFramerFor(bool omniscan);
bathycore::sonar::PingDecoderOptions PingDecoderFor(bool omniscan);
inline bool IsN2k(ConnectionFormat f) {
  return f == ConnectionFormat::YdRaw || f == ConnectionFormat::ActisenseAscii || f == ConnectionFormat::Ngt1 ||
         f == ConnectionFormat::SocketCan;
}
// Seules les connexions NMEA 0183 sont renvoyées vers OpenCPN (NMEA 2000 : Q36 ; Signal K : Q42 e)
inline bool IsNmea0183(ConnectionFormat f) { return f == ConnectionFormat::Nmea0183; }

struct ConnectionConfig {
  std::string name;  // canal /raw/<name> : lettres, chiffres, « _ », « - », « . »
  ConnectionKind kind = ConnectionKind::Udp;
  ConnectionFormat format = ConnectionFormat::Nmea0183;
  std::string device;   // série : « COM3 », « /dev/ttyUSB0 » ; SocketCAN : interface (« can0 », réglage `interface`)
  int baud = 4800;      // série : 4800, 9600, 19200, 38400, 57600, 115200 ; 8N1 fixe
  std::string address;  // UDP : adresse d'écoute (vide : toutes les interfaces) ; TCP, Signal K : hôte (obligatoire)
  int port = 10110;     // UDP, TCP, Signal K (3000 en général) ; 0 en UDP : port tiré par le système (essais)
  int64_t silenceNs = 5LL * 1000000000LL;  // rien reçu pendant ce délai : source perdue
  int64_t retryNs = 2LL * 1000000000LL;    // nouvel essai d'ouverture / de connexion
  // Signal K : jeton d'accès (A-VALIDER Q45 c) ; vide : lecture anonyme. Gardé dans hydrobridge.json seulement :
  // jamais dans le brut, l'état, le journal ni les pages
  std::string token;
};

// Appareil vu sur une dorsale NMEA 2000 (état de la connexion)
struct N2kDevice {
  std::string model;           // PGN 126996 (vide : pas encore reçu)
  bool simulated = false;      // produit HydroSim (126996)
  std::map<uint32_t, uint64_t> pgns;  // PGN reçus → nombre de messages
  uint64_t name = 0;           // NAME du PGN 60928 (0 : pas encore reçu)
  // Adresse précédente du même NAME pendant cette connexion (Address Claim à une autre adresse), -1 sinon :
  // réglages d'un sondeur `<connexion>/<ancienne adresse>` à reporter (A-VALIDER Q36 c)
  int movedFrom = -1;
};

// Source vue sur une connexion Signal K (`$source`)
struct SignalKSource {
  std::map<std::string, uint64_t> paths;  // chemins reçus → nombre de valeurs
  std::string origin;                     // « PGN 128267 », « DPT »… (dernière origine vue)
};

// Nom d'interface SocketCAN : 1 à 15 lettres, chiffres, « _ », « - », « . »
bool SocketCanNameOk(const std::string& s);
// Vérifie les réglages ; false et `err` sinon
bool CheckConnectionConfig(const ConnectionConfig& c, std::string& err);
// Description du transport pour les métadonnées du canal : « COM3 4800 8N1 », « UDP:0.0.0.0:10110 »,
// « TCP:192.168.4.1:10110 »
std::string TransportText(const ConnectionConfig& c);

enum class SourceState { Waiting, Active, Lost };

// Phrase reçue, après son écriture dans le brut : connexion (numéro de RawRecorder), heure monotone de
// l'horodatage du brut, octets tels que reçus. Appelé dans le fil de la connexion (recette « direct »).
using SentenceSink = std::function<void(int conn, int64_t monoNs, std::string_view sentence)>;

struct ConnectionStatus {
  std::string name;
  SourceState state = SourceState::Waiting;
  bool open = false;   // transport ouvert (port série ouvert et réglé, port UDP écouté, TCP connecté)
  std::string reason;  // motif de la dernière perte
  std::string detail;  // message du système correspondant
  std::string format;           // « nmea0183 », « yd_raw »…
  uint64_t sentences = 0;       // messages écrits dans le brut (phrases, lignes ou trames de la passerelle)
  uint64_t bytes = 0;           // octets reçus
  uint64_t badChecksum = 0;     // phrases à somme fausse ou absente (enregistrées quand même)
  uint64_t discardedBytes = 0;  // octets hors phrase
  uint64_t cutSentences = 0;    // phrases interrompues ou trop longues (enregistrées telles quelles)
  // NMEA 2000
  uint64_t n2kMessages = 0;     // messages complets
  uint64_t n2kUnreadable = 0;   // lignes ou trames illisibles, sommes NGT-1 fausses (enregistrées quand même)
  uint64_t n2kIncomplete = 0;   // fast-packets écartés (trame perdue)
  std::map<int, N2kDevice> devices;  // adresse source → appareil
  // NMEA 0183 : émetteurs vus (« GP », « PASHR ») → phrases reçues → nombre (A-VALIDER Q42 c bis 3 ; 64 au plus)
  std::map<std::string, std::map<std::string, uint64_t>> emitters;
  // Signal K
  uint64_t skUnreadable = 0;    // messages illisibles (enregistrés quand même)
  std::string skServer;         // nom et version du serveur (hello)
  std::map<std::string, SignalKSource> skSources;  // `$source` → chemins reçus
  uint64_t losses = 0;          // événements source_lost
  uint64_t gnssMarks = 0;       // repères GNSS écrits
  int localPort = 0;            // UDP : port réellement écouté
  bool recordError = false;     // l'enregistreur a refusé une écriture (voir RawRecorder::error)
  // Sonar au protocole Ping (T19c) : découpage et messages ; `sentences` = trames, `badChecksum` = trames à somme
  // fausse, `discardedBytes` = octets perdus, `cutSentences` = trames coupées
  bool ping = false;
  bathycore::sonar::PingStreamStats pingStats;
};

class Connection {
 public:
  // `id` : numéro rendu par RawRecorder::addConnection
  Connection(RawRecorder& rec, int id, const ConnectionConfig& cfg, SentenceSink sink = SentenceSink());
  ~Connection();
  Connection(const Connection&) = delete;
  Connection& operator=(const Connection&) = delete;

  void start();
  void stop();  // attend la fin du fil (au plus le délai d'une lecture ou d'une connexion TCP)
  ConnectionStatus status() const;
  // Signal K : nouveau jeton d'accès, utilisé à la prochaine ouverture (connexion refusée : nouvel essai après
  // retryNs) ; sans effet pour les autres connexions
  void setToken(const std::string& token);

 private:
  class Framer;
  void run();
  void emit(const char* data, size_t size);
  // Sonar au protocole Ping : morceau du flux (trame ou octets perdus) écrit dans le brut
  void emitPing(const bathycore::sonar::PingFramer::Piece& p);
  void pingPush(const char* data, size_t size, bool flush);
  // NMEA 2000 : messages de l'unité reçue (repères, appareils) ; false : unité illisible
  bool n2k(std::string_view unit, int64_t mono, bool& ok);
  // Signal K : repères (`navigation.datetime`), sources vues
  void signalK(std::string_view msg, int64_t mono, bool& ok);
  void lose(const std::string& reason, const std::string& detail);
  bool waitStop(int64_t ns);  // vrai si l'arrêt est demandé

  RawRecorder& rec_;
  const int id_;
  const ConnectionConfig cfg_;
  const SentenceSink sink_;
  std::unique_ptr<Transport> t_;
  std::thread th_;
  mutable std::mutex m_;
  std::condition_variable cv_;
  bool stop_ = false;
  ConnectionStatus st_;
  int64_t lastData_ = 0;  // monotone, ns
  std::vector<char> buf_;
  std::unique_ptr<decode::N2kStream> n2k_;  // fil de la connexion seulement
  std::string skSelf_;                      // contexte du navire (hello), fil de la connexion seulement
  std::unique_ptr<bathycore::sonar::PingStream> ping_;  // sonar au protocole Ping, fil de la connexion seulement
};

}  // namespace hb::io
