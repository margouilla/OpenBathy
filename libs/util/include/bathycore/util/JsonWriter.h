// OpenBathy - libs/util : écriture JSON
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

// Écriture JSON compacte (événements du brut, messages du contrat C2…). Partie bathycore::util ; pendant de Json
// (lecture). Texte UTF-8 recopié tel quel ; guillemets, barre oblique inverse et caractères de commande échappés ;
// nombres écrits sans dépendre de la locale (point décimal) ; réel non fini écrit null.
// Usage : JsonWriter w; w.beginObject().key("type").value("note").key("line").value(3).endObject();
// w.str() -> {"type":"note","line":3}. Les virgules sont placées par l'écrivain ; ok() contrôle que l'appelant a
// tout fermé et n'a pas mis de valeur sans clé (ou de clé hors d'un objet).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace bathycore::util {

class JsonWriter {
 public:
  JsonWriter& beginObject();
  JsonWriter& endObject();
  JsonWriter& beginArray();
  JsonWriter& endArray();
  // Nom du membre suivant (dans un objet seulement)
  JsonWriter& key(const std::string& k);
  JsonWriter& value(const std::string& s);
  JsonWriter& value(const char* s) { return value(std::string(s ? s : "")); }
  JsonWriter& value(int64_t v);
  JsonWriter& value(uint64_t v);
  JsonWriter& value(int v) { return value(static_cast<int64_t>(v)); }
  JsonWriter& value(unsigned v) { return value(static_cast<uint64_t>(v)); }
  JsonWriter& value(bool b);
  // Réel : le plus court de 15 à 17 chiffres significatifs qui se relit à l'identique
  JsonWriter& value(double v);
  JsonWriter& null();

  // Texte écrit jusqu'ici
  const std::string& str() const { return out_; }
  // Vrai si une valeur complète a été écrite, tout fermé, sans erreur d'emploi
  bool ok() const { return !bad_ && stack_.empty() && !out_.empty(); }

  // Chaîne JSON entre guillemets, échappée
  static std::string Quote(const std::string& s);

 private:
  void beforeValue();
  struct Level {
    bool object;
    bool first;
    bool keyDone;
  };
  std::string out_;
  std::vector<Level> stack_;
  bool bad_ = false;
};

}  // namespace bathycore::util
