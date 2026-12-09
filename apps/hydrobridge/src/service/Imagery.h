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
#pragma once

#include "bathycore/c2/Messages.h"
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
};

// Image → produit (info.id, rev, log, t0, simulated… remplis par l'appelant avant ou après) ; false si vide
bool BuildMosaicProduct(const bathycore::geo::GeoRaster8& r, ImageryProduct& p, std::string& err);

// Identifiant stable d'un produit : UUID (forme 8-4-4-4-12, version 5) de l'empreinte SHA-256 de `key`
std::string StableUuid(const std::string& key);

// Mosaïques d'une session trouvées dans un dossier `sonar` (recettes « sonar » de cette session qui décrivent une
// mosaïque, GeoTIFF contrôlé par l'empreinte de la recette) ; fichiers relus seulement s'ils ont changé
class MosaicCatalog {
 public:
  // Relit le dossier ; true si la liste des produits a changé. `notes` : une ligne par mosaïque écartée (traduite)
  bool scan(const std::string& sonarDir, const std::string& sessionId, bool sessionSimulated,
            std::vector<std::string>* notes = nullptr);
  const std::vector<std::shared_ptr<const ImageryProduct>>& products() const { return list_; }
  void clear();

 private:
  struct Entry {
    int64_t recipeTime = 0, recipeSize = -1, tifTime = 0, tifSize = -1;
    std::shared_ptr<const ImageryProduct> product;  // nul : écartée
  };
  std::string dir_, session_;
  std::map<std::string, Entry> files_;  // recette → produit
  std::vector<std::shared_ptr<const ImageryProduct>> list_;
};

}  // namespace hb::service
