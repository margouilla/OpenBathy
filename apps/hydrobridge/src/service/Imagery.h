// OpenBathy - HydroBridge : produits d'imagerie servis à BathyView en tuiles (messages `tiles`, tâche T14e)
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

// Mosaïque du sonar latéral calculée par `hydrobridge sonar --mosaique` (GeoTIFF 8 bits et recette « sonar » du
// dossier `<session>/sonar`) → produit d'imagerie (contrat C2 § 2, § 4.3) : description de `status.products` et
// messages `tiles` préparés une fois pour toutes (tuiles du niveau natif découpées par libs/geo, compressées zlib,
// lots de c2::kMaxTilesPerMessage tuiles rangés par rangée puis colonne ; le dernier lot porte `final`).
// HydroBridge n'écrit jamais dans la base de BathyView (§ 4 bis) : il ne fait que décrire et envoyer.
// Identifiant du produit : UUID tiré de l'empreinte de la session et du journal (stable d'un lancement à l'autre,
// un par journal) ; `rev` : empreinte du GeoTIFF (change si la mosaïque est recalculée).
// Sondes d'un journal d'écran (T14f, `hydrobridge sonar --sondes`, journal `.sondes.hbj` décrit par la recette) :
// flux de sondes en plus de ceux de la session (identifiants 3000 à 4095 choisis par la commande), lots de
// c2::kMaxBatch sondes préparés une fois pour toutes (colonnes bi, e1, e2, chan, f_khz) ; servis comme les autres flux
// (status.streams, fetch, resume), poussés aux abonnés de « soundings » (marqués rejeu).
#pragma once

#include "bathycore/c2/Messages.h"
#include "bathycore/util/Json.h"
#include "bathycore/geo/GeoTiffWriter.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace hb::service {

struct ImageryProduct {
  bathycore::c2::StatusProduct info;  // seq = nombre de lots ; tiles ; final
  struct Batch {
    std::vector<bathycore::c2::TileRef> refs;  // bin = 1, 2…
    double bbox[4] = {0, 0, 0, 0};             // emprise des tuiles du lot (ouest, sud, est, nord)
    std::vector<std::string> z;                // tuiles compressées, dans l'ordre de refs
  };
  std::vector<Batch> batches;  // message de seq k = batches[k − 1]
  uint64_t bytes = 0;          // octets compressés
  double encodeS = 0;          // durée du découpage et de la compression (s)
  std::string tifName;         // GeoTIFF d'origine (nom du fichier)
  // Mosaïque en direct (T19b, Service::updateLiveProduct) : lots ajoutés au fil du levé ; une tuile renvoyée est
  // retirée des lots précédents (une redemande d'un ancien seq ne ramène jamais une version périmée)
  bool live = false;
};

// Emprise d'un lot (ouest, sud, est, nord) : union des tuiles de `b.refs` au niveau `level` ; inchangée si vide
void BatchBounds(ImageryProduct::Batch& b, int level);

// Image → produit (info.id, rev, log, t0, simulated… remplis par l'appelant avant ou après) ; false si vide
bool BuildMosaicProduct(const bathycore::geo::GeoRaster8& r, ImageryProduct& p, std::string& err);

// Identifiant stable d'un produit : UUID (forme 8-4-4-4-12, version 5) de l'empreinte SHA-256 de `key`
std::string StableUuid(const std::string& key);

// Sondes d'un journal d'écran prêtes à servir
struct SoundingSet {
  std::string file;  // journal `.sondes.hbj` (nom du fichier)
  std::string rev;   // empreinte du journal (16 caractères)
  struct Stream {
    bathycore::c2::StatusStream info;
    std::vector<bathycore::c2::Soundings> batches;  // seq k = batches[k − 1] (session, stream, seq, simulated remplis)
    std::vector<int64_t> tLast;                     // heure de la dernière sonde de chaque lot (fetch depuis t)
  };
  std::vector<Stream> streams;
  uint64_t soundings = 0;
};

// Journal `.sondes.hbj` → flux à servir ; false (et `err`) s'il est illisible ou d'une autre session
bool LoadSoundingSet(const std::string& path, const std::string& sessionId, bool sessionSimulated, SoundingSet& set,
                     std::string& err);

// Mosaïques d'une session trouvées dans un dossier `sonar` (recettes « sonar » de cette session qui décrivent une
// mosaïque, GeoTIFF contrôlé par l'empreinte de la recette) ; fichiers relus seulement s'ils ont changé
class MosaicCatalog {
 public:
  // Relit le dossier ; true si la liste des produits a changé. `notes` : une ligne par mosaïque écartée (traduite)
  bool scan(const std::string& sonarDir, const std::string& sessionId, bool sessionSimulated,
            std::vector<std::string>* notes = nullptr);
  const std::vector<std::shared_ptr<const ImageryProduct>>& products() const { return list_; }
  // sondes des journaux d'écran de la session (T14f) ; scan() rend vrai aussi quand elles changent
  const std::vector<std::shared_ptr<const SoundingSet>>& soundingSets() const { return sets_; }
  void clear();

 private:
  struct Entry {
    int64_t recipeTime = 0, recipeSize = -1, tifTime = 0, tifSize = -1;
    std::shared_ptr<const ImageryProduct> product;  // nul : écartée
    int64_t hbjTime = 0, hbjSize = -1;
    bool hbjRetry = false;  // journal différent de sa recette : relu au prochain passage
    std::shared_ptr<const SoundingSet> set;  // nul : pas de sondes, ou écartées
  };
  std::string dir_, session_;
  std::map<std::string, Entry> files_;  // recette → produit
  std::vector<std::shared_ptr<const ImageryProduct>> list_;
  std::vector<std::shared_ptr<const SoundingSet>> sets_;
  // classes de fond (T19i, Seabed.h) : fichier des classes relu s'il a changé ; rend vrai si les produits ont changé
  bool scanClasses(const std::string& sonarDir, bool sessionSimulated, std::vector<std::string>* notes);
  std::string classesSeen_;  // texte du dernier fichier des classes relu
  std::vector<std::shared_ptr<const ImageryProduct>> classes_;
  // sondes de la recette `j` (relue) : rend vrai si elles ont changé
  bool scanSoundings(const std::string& sonarDir, const bathycore::util::Json& j, bool sessionSimulated, Entry& e,
                     std::vector<std::string>* notes);
};

}  // namespace hb::service
