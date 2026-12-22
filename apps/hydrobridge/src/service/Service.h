// OpenBathy - HydroBridge : service du direct (acquisition, recette « direct », sondes, WebSocket C2)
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

// Chaîne du direct (contrat C2 § 4) : connexions NMEA 0183 (T04) → brut MCAP, et en parallèle → recette « direct »
// → lots de sondes (journal .hbj, mémoire) → WebSocket `ws://<hôte>:10120/v2` (CivetWeb, libs/net).
// Protocole servi (2.0) : hello → status puis messages demandés (`subscribe`) ; `resume` de la même session :
// lots manquants renvoyés d'abord (`replay`) ; fetch (soundings par seq ou par temps ; tiles d'un produit, de toute son
// emprise ou d'une partie ; contacts d'un produit, de toute session servie) → messages `replay` + `req`, puis fetch_end ;
// contacts (T19e, setContacts) : listés dans `status.products`, chacun poussé dans l'ordre de `seq` aux abonnés de
// « contacts », avec sa vignette ; resume.contacts : suite, suppressions comprises, quelle que soit la session ;
// produits d'imagerie (T14e, setProducts) : listés dans `status.products`, tuiles poussées aux clients abonnés à
// « tiles » (texte et binaires joints d'un seul envoi, aussi vite que la file du client le permet ; en rejeu servi,
// une fois la session rejouée) ; sondes des journaux d'écran (T14f, setSoundingSets) : flux en plus de la session,
// servis de même ; status à chaque changement (au plus une fois
// toutes les 5 s pour une hausse de order_refused) ; journal toutes les 5 s ; session_end à la fin d'un
// enregistrement.
// Le service vit plus longtemps qu'un enregistrement (T05, A-VALIDER Q23) : sans enregistrement, `status.state` =
// `idle` et `session` = la dernière session (ses sondes restent servies par fetch / resume) ; startRecording ouvre
// une nouvelle session, stopRecording la ferme.
// Lecture libre (A-VALIDER Q5) ; tout autre message que hello / fetch est confié au gestionnaire de commandes de
// l'appelant (T05 : appairage, réglages…), sinon refusé (`error` `refused`). Pages HTTP de l'appelant sur le même
// port. Réseau du bord : toutes les interfaces par défaut. Jamais le nom de la machine (`host` = identifiant anonyme
// de l'installation, A-VALIDER Q16 a).
// Un fil de service (toutes les 50 ms) : recette, lots, envois ; les messages reçus sont traités dans les fils de
// CivetWeb, qui ne font que noter les demandes.
// Rejeu (T06, `hydrobridge rejeu`) : la session est lue dans un brut au lieu des connexions (ReplayFeed) ; le temps de
// la recette et des lots est alors l'heure de réception enregistrée (rien n'est écrit dans un brut). Servi
// (`ServiceOptions::replay`) : au rythme demandé, `status.state` = `replay` ; hors ligne (ReplayToJournal) : aussi vite
// que possible, dans un `.hbj` seulement. Sondes marquées « rejeu » (contrat C2 § 6.4, bit 4).
#pragma once

#include "io/Acquisition.h"
#include "process/DirectRecipe.h"
#include "service/Contacts.h"
#include "service/Imagery.h"
#include "service/SoundingStore.h"

#include "bathycore/net/WebSocket.h"
#include "bathycore/util/Json.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hb::service {

class OpenSonar;

// Phrases d'une session lue dans un brut : connexion (indice dans `sources`), heure de réception (ns UTC), phrase ;
// `f` rend false pour arrêter
using ReplaySink = std::function<bool(int conn, int64_t utcNs, std::string_view sentence)>;

struct ReplayFeed {
  std::vector<process::RecipeSource> sources;  // connexions du brut, dans l'ordre de leurs canaux
  int64_t startUtcNs = 0;                       // heure de réception du premier message
  double speed = 1;                             // servi : ×1 = rythme d'origine
  // Parcourt les phrases dans l'ordre de réception ; false et `err` si le brut est illisible
  std::function<bool(const ReplaySink& f, std::string& err)> forEach;
};

// Message reçu qui n'est ni hello ni fetch (fil de CivetWeb de ce client) : `type` et message lu
using CommandHandler = std::function<void(uint64_t client, const bathycore::net::WsPeer& peer, const std::string& type,
                                          const bathycore::util::Json& msg)>;

struct ServiceOptions {
  io::RawSessionOptions raw;                     // session du brut (dossier, version, simulé, identifiant du poste)
  std::vector<io::ConnectionConfig> connections;  // connexions directes (NMEA 0183, passerelles NMEA 2000)
  io::ForwardConfig forward;                      // renvoi vers OpenCPN (actif par défaut, A-VALIDER Q20)
  process::RecipeOptions recipe;                  // sessionSimulated pris de raw.simulated
  std::string journalDir;                         // dossier du .hbj ; vide : celui du brut
  int64_t batchNs = 1000000000LL;                 // lots de 1 s (0,2 à 5 s)
  int64_t memoryNs = 600LL * 1000000000LL;        // lots gardés en mémoire (10 min)
  std::string wsAddress;                          // vide : toutes les interfaces (réseau du bord)
  int wsPort = 10120;                             // 0 : tiré par le système (essais)
  size_t wsMaxQueueBytes = 32u << 20;             // client plus lent : fermé (il rattrape par resume)
  size_t replayHighWater = 1u << 20;              // rejeu servi tant que la file du client est sous ce seuil
  int64_t journalEveryNs = 5000000000LL;
  int64_t statusMinNs = 5000000000LL;             // hausse de order_refused : status au plus toutes les 5 s
  bool recordAtStart = true;                      // false : service sans enregistrement (`idle`) au départ
  bathycore::net::HttpHandler http;               // pages HTTP sur le port du WebSocket (facultatif)
  CommandHandler commands;                        // autres messages (facultatif ; sinon `error` `refused`)
  std::function<void(uint64_t client)> onClientClosed;  // facultatif
  // facultatif : client qui vient de recevoir son premier status après hello (fil du service ; T16 : dernier curseur)
  std::function<void(uint64_t client)> onWelcome;
  // Rejeu servi : non nul ⇒ phrases lues par `replay` (connexions et brut inutilisés ; `raw.sessionId` : session
  // servie, tirée au hasard si vide ; journal dans `journalDir`, obligatoire) ; renvoi vers OpenCPN par `forward`
  // (connexions nommées comme `replay->sources`)
  std::shared_ptr<const ReplayFeed> replay;
};

// Tuiles d'une mosaïque en direct (T19b) : dernière version des tuiles changées, compressées (c2::CompressTile)
struct LiveTileZ {
  int x = 0, y = 0;
  std::string z;
};
struct LiveProductUpdate {
  // description (status.products) : id, rev, level, grille, emprise, étirement, journal, t0, t1, simulé… ; seq et
  // tiles sont tenus par le service
  bathycore::c2::StatusProduct info;
  std::vector<LiveTileZ> tiles;  // rangées par rangée puis colonne
  bool final = false;            // dernier envoi : le produit ne changera plus
};
// Lots créés par un envoi : seq du premier et du dernier (0 : aucun)
struct LiveProductResult {
  int64_t firstSeq = 0, lastSeq = 0;
};

struct ServiceStats {
  uint64_t clients = 0;      // connexions WebSocket ouvertes
  uint64_t hellos = 0;
  uint64_t fetches = 0;
  uint64_t batches = 0;      // lots fermés
  uint64_t replayed = 0;     // lots renvoyés (resume, fetch)
  uint64_t refusedMessages = 0;
  uint64_t closedSlow = 0;   // clients fermés pour file pleine
  uint64_t tileMessages = 0;  // messages tiles envoyés (T14e)
  uint64_t tilesSent = 0;     // tuiles envoyées
  uint64_t tileBytes = 0;     // octets compressés des tuiles envoyées
  uint64_t contactMessages = 0;  // messages contacts envoyés (T19e)
};

class Service {
 public:
  Service();
  ~Service();
  Service(const Service&) = delete;
  Service& operator=(const Service&) = delete;

  // WebSocket et pages, puis enregistrement si `recordAtStart` ; false et error() si l'un échoue (rien ne tourne)
  bool start(const ServiceOptions& o);
  // Fin d'enregistrement (session_end, lots en cours fermés) puis tout arrêté (WebSocket, acquisition, journal)
  bool stop();
  bool running() const;
  std::string error() const;

  // Nouvel enregistrement (nouvelle session) ; `o` non nul : réglages d'enregistrement remplacés (raw, connections,
  // forward, recipe, journalDir, batchNs, memoryNs ; réseau et gestionnaires inchangés). Sans effet s'il y en a déjà
  // un. false et error() si l'ouverture échoue (le service reste sans enregistrement).
  bool startRecording(const ServiceOptions* o = nullptr);
  // Fin de l'enregistrement en cours : connexions arrêtées, dernières sondes, session_end, fichiers fermés
  bool stopRecording();
  // Jeton d'accès Signal K de la connexion `connection` (A-VALIDER Q45 c) : pris à sa prochaine ouverture, sans
  // changer de session ; gardé pour les enregistrements suivants
  void setSignalKToken(const std::string& connection, const std::string& token);
  bool recording() const;
  // Rejeu servi : toutes les phrases ont été lues (ou erreur : replayError()) ; l'appelant ferme par stopRecording
  bool replayFinished() const;
  std::string replayError() const;

  // Envoi à un client (commandes) ; false s'il n'existe plus
  bool sendTo(uint64_t client, const std::string& text);
  // Produits d'imagerie de la session `session` (celle du service, sinon refusé) : remplacent les précédents ;
  // nouveaux ou recalculés (`rev`) : tuiles poussées aux clients abonnés à « tiles » ; status envoyé
  bool setProducts(const std::string& session, std::vector<std::shared_ptr<const ImageryProduct>> list);
  std::vector<std::shared_ptr<const ImageryProduct>> products() const;
  // Lit le produit `id` sous le verrou du service (une mosaïque en direct change au fil du levé : ne jamais lire ses
  // lots autrement) ; `f` court, sans appel au service ; false : produit absent
  bool readProduct(const std::string& id, const std::function<void(const ImageryProduct&)>& f) const;
  // Mosaïque en direct (T19b, A-VALIDER Q56 a 1, b 1) de la session `session` (celle du service, sinon refusé) :
  // tuiles changées ajoutées en lots d'au plus c2::kMaxTilesPerMessage (un appel par seconde au plus : à l'appelant),
  // poussées aussitôt aux clients abonnés à « tiles » (même en rejeu servi), `rev` fixe ; status au premier envoi, au
  // dernier (`final`) et au plus toutes les statusMinNs quand l'emprise grandit. Un produit de setProducts de même
  // identifiant (mosaïque de post-traitement) le remplace. false si refusé ou déjà final.
  bool updateLiveProduct(const std::string& session, LiveProductUpdate u, LiveProductResult* r = nullptr);
  // Rejeu servi : heure de réception rejouée atteinte (ns UTC) ; -1 sans rejeu servi en cours
  int64_t replayClockNs() const;
  // Sonars au protocole Ping de la session en cours ou de la dernière (T19d : échogramme et mosaïque en direct) ;
  // nul si elle n'en a pas
  std::shared_ptr<OpenSonar> openSonar() const;
  // Sondes des journaux d'écran de la session `session` (T14f, setSoundingSets ; celle du service, sinon refusé) :
  // remplacent les précédentes ; listées dans `status.streams`, servies par fetch / resume ; flux nouveaux poussés
  // aux clients abonnés à « soundings » (en rejeu servi : une fois la session rejouée) ; status envoyé
  bool setSoundingSets(const std::string& session, std::vector<std::shared_ptr<const SoundingSet>> list);
  std::vector<std::shared_ptr<const SoundingSet>> soundingSets() const;
  // Contacts à servir (T19e) : remplacent les précédents, de toute session (même sans enregistrement) ; changements
  // poussés aux clients abonnés à « contacts » ; status envoyé
  void setContacts(std::vector<ContactSetPtr> list);
  // Dernier numéro envoyé à un abonné, par produit (depuis start)
  std::map<std::string, int64_t> contactsSent() const;
  // Des tuiles ou des sondes de journaux d'écran restent à envoyer à un client
  bool tilesPending() const;
  // Envoi aux clients qui ont fait hello en s'abonnant à `topic`
  void publish(const std::string& topic, const std::string& text);
  // Clients à qui publish(topic, …) enverrait (texte propre à chacun : langue de l'appareil, A-VALIDER Q45 b)
  std::vector<uint64_t> subscribers(const std::string& topic) const;

  int wsPort() const;
  // Session en cours, ou dernière session (vide avant le premier enregistrement) ; accesseurs suivants : idem
  std::string session() const;
  std::vector<std::string> journalFiles() const;
  std::vector<process::RecipeStream> streams() const;
  process::RecipeCounters recipeCounters() const;
  process::RecipeNav recipeNav() const;  // sources de cap, d'assiette et de pilonnement (T08)
  process::RecipeClock recipeClock() const;  // horloge de la recette (T10)
  process::RecipeGnss recipeGnss() const;    // récepteur GNSS suivi, fix, estime (T11)
  process::RecipeGnssSummary recipeGnssSummary() const;  // qualité GNSS depuis le début de la session (T11)
  std::vector<process::RecipePathOffset> pathOffsets() const;  // écarts entre chemins (T10b)
  process::RecipeOptions recipeOptions() const;  // latences appliquées (T10b)
  std::vector<process::RecipeSource> recipeSources() const;  // connexions vues par la recette
  std::vector<io::ConnectionStatus> connections() const;
  io::ForwardStatus forwardStatus() const;
  std::vector<io::RawFileInfo> rawFiles() const;  // fichiers du brut fermés
  int64_t sessionStartUs() const;                 // µs UTC du début de la session ; 0 sans session
  bool simulated() const;                         // vrai si la session ou une de ses sources est simulée
  ServiceStats stats() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

// Identifiant de la recette « direct » (empreinte de sa description) et sa description JSON
// 0.2 : corrections navire (T08) ; 0.3 : NMEA 2000 (T09) ; 0.4 : horloge et latences (T10) ; 0.5 : écart
// d'interpolation selon la cadence de la source (T10b) ; 0.6 : qualité GNSS et estime (T11a) ; 0.7 : thu (T11b)
// 0.12 : sonars au protocole Ping, sondes du Ping 1D avec bi, e1, e2 (T19d)
constexpr const char* kDirectRecipeVersion = "0.12";
std::string DirectRecipeJson(const process::RecipeOptions& o);
std::string DirectRecipeId(const process::RecipeOptions& o);

// Rejeu hors ligne : phrases de `feed` → recette « direct » (`recipe`, sessionSimulated pris de `store.simulated`) →
// journal `.hbj` (`store` : dossier, session, version… ; recette remplie ici). Même chemin que le direct, temps =
// heure de réception enregistrée. false et `err` si le brut est illisible ou le journal impossible à écrire.
struct ReplayJournalResult {
  std::vector<std::string> files;  // journaux écrits (chemins complets)
  uint64_t records = 0;
  uint64_t sentences = 0;
  process::RecipeCounters counters;
  std::vector<process::RecipeStream> streams;
  bool simulated = false;  // session ou source simulée
  bool pashrVariantMissing = false;  // $PASHR sans variante réglée : pilonnement écarté
  process::RecipeClock clock;        // horloge de la recette à la fin du rejeu (T10)
  std::vector<process::RecipePathOffset> pathOffsets;  // écarts entre chemins à la fin du rejeu (T10b)
  process::RecipeGnssSummary gnss;                     // qualité GNSS de la session rejouée (T11)
};
bool ReplayToJournal(const ReplayFeed& feed, const process::RecipeOptions& recipe, const StoreOptions& store,
                     ReplayJournalResult& result, std::string& err);
// Qualité GNSS d'une session (T11, `info`) : la recette rejoue le brut comme ReplayToJournal (mêmes instants de
// résolution), sans écrire de journal. false et `err` si le brut est illisible.
bool ReplayGnssSummary(const ReplayFeed& feed, const process::RecipeOptions& recipe,
                       process::RecipeGnssSummary& out, std::string& err);

// Piste de navigation et sondes d'une session (T14c, `hydrobridge sonar`) : la recette (`recipe`, sessionSimulated
// pris de `simulated`) rejoue le brut comme ReplayToJournal (mêmes instants de résolution), avec un point de
// navigation toutes les `navStepNs` (heure de réception) ; rien n'est écrit. false et `err` si le brut est illisible.
struct ReplayNavigationResult {
  std::vector<process::RecipeNavPoint> nav;           // dans l'ordre du temps
  std::vector<bathycore::model::Sounding> soundings;  // sondes de tous les flux (champ `stream`)
  std::vector<process::RecipeStream> streams;
  uint64_t sentences = 0;
  bool simulated = false;  // session ou source simulée
  process::RecipeGnss gnss;
  process::RecipeNav navSources;
  process::RecipeClock clock;
};
bool ReplayNavigation(const ReplayFeed& feed, const process::RecipeOptions& recipe, bool simulated, int64_t navStepNs,
                      ReplayNavigationResult& out, std::string& err);

}  // namespace hb::service
