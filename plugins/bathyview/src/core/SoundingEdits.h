// OpenBathy - BathyView : éditions manuelles des sondes (rejet / rétablissement d'une zone), surcouche de la base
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

// Édition manuelle (tâche T20) : un polygone, une action (rejeter ou rétablir les sondes qu'il contient) et les
// sources visées (par leur nom, vide = toutes). Les éditions sont rangées en surcouche dans le dossier de la base
// (`BathyView_edits.json`, une par UUID, dans l'ordre où elles ont été faites), jamais dans les tuiles : c'est le
// polygone qui est réappliqué à chaque import ou réimport d'une source de ce nom, pas une liste de sondes (les
// sondes et leurs numéros changent d'un import à l'autre). Appliquées dans l'ordre, après le filtre automatique :
// la dernière édition qui contient une sonde décide, quels que soient les réglages du filtre.
// Une sonde est « dans » le polygone quand le centre de son pixel au niveau natif de la source y est : la même règle
// à l'import et à l'édition d'une source déjà rangée (la base ne garde que la plus faible sonde de chaque pixel).
#pragma once
#include <string>
#include <vector>

namespace pd {

struct SoundingEdit {
  std::string uuid;     // identifiant (UUID v4)
  std::string created;  // date de l'édition (UTC, « 2026-12-17T10:00:00Z »)
  bool restore = false;  // false : rejeter les sondes de la zone ; true : les rétablir
  std::vector<std::string> sources;  // noms des sources visées (DbSource::name) ; vide = toutes les sources
  std::vector<double> lon, lat;      // sommets du polygone (WGS84, degrés), au moins 3, sans répéter le premier

  bool valid() const { return lon.size() >= 3 && lon.size() == lat.size(); }
  bool appliesTo(const std::string& sourceName) const;
  // point intérieur (règle pair-impair) ; emprise d'abord
  bool contains(double lo, double la) const;
  void bounds(double& lonMin, double& lonMax, double& latMin, double& latMax) const;
};

// Éditions d'une base, dans l'ordre où elles ont été faites
class SoundingEditSet {
 public:
  static const char* FileName() { return "BathyView_edits.json"; }
  // Lecture de <dossier>/BathyView_edits.json (absent : liste vide, vrai) ; format inconnu ou majeure plus récente :
  // faux et message
  bool load(const std::string& folder, std::string& err);
  // Écriture d'un coup (jamais à moitié écrit : util::WriteFileReplace)
  bool save(const std::string& folder, std::string& err) const;
  const std::vector<SoundingEdit>& edits() const { return edits_; }
  // ajoute (uuid et date remplis s'ils sont vides) ; faux si le polygone est invalide
  bool add(SoundingEdit e);
  bool remove(const std::string& uuid);  // faux si inconnu
  std::vector<SoundingEdit> forSource(const std::string& sourceName) const;

  static std::string ToJson(const std::vector<SoundingEdit>& edits);
  static bool FromJson(const std::string& text, std::vector<SoundingEdit>& edits, std::string& err);

 private:
  std::vector<SoundingEdit> edits_;
};

// Verdict d'une sonde de drapeau automatique `flag` (SoundingFlag) dont le pixel a pour centre (lon, lat) : les
// éditions sont appliquées dans l'ordre ; rend le drapeau final (kSoundManual si rejetée par une édition, kSoundKept
// si rétablie)
unsigned char ApplyEdits(const std::vector<SoundingEdit>& edits, double lon, double lat, unsigned char flag);

}  // namespace pd
