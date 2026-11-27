// bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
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

// Lecture JSON minimale (catalogues, listes de stations). Partie bathycore::util.
// Reprise de PersonalDepth_pi (pd::Json), comportement inchangé : UTF-8, BOM accepté, \u et paires
// de substitution, 65 niveaux d'imbrication au plus, nombres lus sans dépendre de la locale.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace bathycore::util {

class Json {
 public:
  enum Type { Null, Bool, Number, String, Array, Object };

  Type type() const { return t_; }
  bool isNull() const { return t_ == Null; }
  bool isArray() const { return t_ == Array; }
  bool isObject() const { return t_ == Object; }
  // Valeurs (valeur par défaut si le type ne correspond pas ; un nombre écrit
  // entre guillemets est accepté par num())
  double num(double def = 0) const;
  long long integer(long long def = 0) const { return (long long)num((double)def); }
  bool boolean(bool def = false) const { return t_ == Bool ? b_ : def; }
  std::string str(const std::string& def = std::string()) const;
  // Tableau
  size_t size() const { return t_ == Array ? a_.size() : t_ == Object ? o_.size() : 0; }
  const Json& operator[](size_t i) const;
  // Objet : membre absent -> valeur nulle
  const Json& operator[](const std::string& k) const;
  const Json& operator[](const char* k) const { return (*this)[std::string(k)]; }
  bool has(const std::string& k) const { return t_ == Object && o_.count(k); }
  const std::map<std::string, Json>& members() const { return o_; }
  const std::vector<Json>& items() const { return a_; }

  // Texte UTF-8 -> arbre ; false et message en cas d'erreur
  static bool Parse(const std::string& text, Json& out, std::string& err);

 private:
  friend class JsonParser;
  Type t_ = Null;
  bool b_ = false;
  double n_ = 0;
  std::string s_;
  std::vector<Json> a_;
  std::map<std::string, Json> o_;
};

}  // namespace bathycore::util
