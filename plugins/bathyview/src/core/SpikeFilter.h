// OpenBathy - BathyView : filtre des sondes aberrantes à l'import (pics le long des routes)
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

// Filtre automatique des sondes aberrantes d'un nuage levé le long de routes (tâche T20) : sondeur aéré (sondes trop
// profondes en rafales), double écho (profondeur doublée), écho de surface. Deux essais, dans l'ordre du fichier :
//  1. le long de la route : chaque sonde est comparée au centre robuste de ses voisines de la même route (fenêtre de
//     `window` sondes, coupée aux trous de plus de `gapM`), après retrait de la pente locale le long de la route
//     (médianes des deux demi-fenêtres) : sur une pente régulière la sonde vraie tombe sur la droite ;
//  2. entre routes : chaque sonde est comparée à la surface locale (plan ajusté aux moyennes des cases voisines,
//     3 × 3 cases de `cellM`, faites des sondes gardées par l'essai 1 de toutes les routes).
// Seuil = abs + rel × profondeur + madK × dispersion robuste locale + slopeK × pente × espacement : relatif à la
// profondeur et ouvert sur les pentes raides (le vrai fond n'y est pas rejeté).
// Les sondes rejetées sont marquées (drapeau), jamais retirées : la base les range à part (BathyDb, table
// `rejected`), on peut les afficher et les rétablir.
// Lecture par blocs : mêmes verdicts qu'en mémoire (fenêtre continue d'un bloc au suivant, sondes rendues avec un
// retard de window / 2) ; la surface entre routes demande une passe de plus sur le fichier (`survey`).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace pd {

class PointCloud;

// Drapeau d'une sonde (PointCloud::flag, table `rejected` de la base)
enum SoundingFlag : uint8_t {
  kSoundKept = 0,    // gardée
  kSoundAlong = 1,   // rejetée par le filtre : écart à ses voisines de la même route
  kSoundCross = 2,   // rejetée par le filtre : écart à la surface locale des routes voisines
  kSoundManual = 3,  // rejetée par une édition manuelle (polygone)
};

struct SpikeParams {
  bool on = false;      // filtre actif (choix de l'utilisateur, A-VALIDER Q64)
  bool along = true;    // essai le long de la route
  bool cross = true;    // essai entre routes (une lecture de plus du fichier en lecture par blocs)
  double rel = 0.10;    // part de la profondeur
  double abs = 0.5;     // m
  double madK = 4.0;    // × dispersion robuste locale (écart absolu médian × 1,4826)
  double slopeK = 2.0;  // × pente locale × espacement des sondes
  int window = 31;      // sondes de la fenêtre le long de la route (impair, 7 à 101)
  double cellM = 0;     // case de la surface entre routes (m) ; 0 = d'après le levé
  double gapM = 0;      // trou qui coupe une route (m) ; 0 = d'après le levé
  bool operator==(const SpikeParams& o) const;
};

struct SpikeStats {
  long long seen = 0;         // sondes vues (passe de classement)
  long long alongTested = 0;  // sondes essayées le long de la route (route assez longue)
  long long crossTested = 0;  // sondes essayées contre la surface locale (assez de cases voisines)
  long long along = 0, cross = 0;  // rejetées par chaque essai
  double cellM = 0, gapM = 0;      // valeurs employées (m)
  size_t cells = 0;                // cases de la surface entre routes
  double seconds = 0;              // temps de calcul du filtre (hors lecture du fichier)
};

class SpikeFilter {
 public:
  // midLat : latitude moyenne (mètres par degré) ; nn50 / gap95 : analyse du levé (SurveyShape, m), pour les
  // valeurs automatiques de cellM et gapM
  SpikeFilter(const SpikeParams& p, double midLat, double nn50, double gap95);

  // Tout en mémoire : les deux passes ; pc.flag rempli (une valeur par sonde)
  void run(PointCloud& pc);

  // Lecture par blocs. Passe 1 (seulement si params().cross) : blocs dans l'ordre du fichier, puis endSurvey().
  void survey(const PointCloud& blk);
  void endSurvey();
  // Passe 2 : les sondes décidées (retard de window / 2) sont ajoutées à `out` avec leur drapeau (out.flag) ;
  // endClassify() rend les dernières. Mêmes verdicts que run() sur le fichier entier.
  void classify(const PointCloud& in, PointCloud& out);
  void endClassify(PointCloud& out);

  const SpikeParams& params() const { return p_; }
  const SpikeStats& stats() const { return st_; }
  // « seuil 10 % + 0,5 m, fenêtre 31 sondes, case 40 m » (texte traduit, analyse de la source)
  std::string describe() const;

 private:
  struct Pt { int32_t qlon, qlat; float z; };
  struct Along { bool tested; bool reject; };
  // fenêtre le long de la route autour de i dans pts[0, n) (les bords du tableau sont ceux de la route)
  Along decideAlong(const Pt* pts, size_t n, size_t i);
  double distM(const Pt& a, const Pt& b) const;
  void accumulate(const Pt& p);
  bool crossReject(const Pt& p, bool& tested) const;
  uint64_t cellKey(double x, double y) const;
  void coarsen();
  // passe de fenêtre continue sur des blocs successifs (survey : sans sortie ; classify : out)
  void pushBlock(const PointCloud& in, PointCloud* out, bool final);
  void pushRange(const PointCloud& in, size_t from, size_t to, PointCloud* out, bool final);

  SpikeParams p_;
  double kx_ = 0, ky_ = 0;  // mètres par 1e-7 degré
  double nn_ = 2;           // espacement des sondes (m)
  int h_ = 15;
  SpikeStats st_;
  // passe en cours : sondes en attente (contexte gauche de h_ sondes décidées, puis non décidées)
  std::vector<Pt> buf_;
  size_t decided_ = 0;  // sondes de buf_ déjà décidées
  bool surveying_ = false;
  // tampons de decideAlong
  std::vector<double> ws_, wz_, wr_;
  // surface entre routes
  struct Acc { double sx = 0, sy = 0, sz = 0; uint32_t n = 0; };
  std::unordered_map<uint64_t, Acc> acc_;
  size_t maxCells_ = 0;
  struct Plane { uint64_t key; float xc, yc, a, bx, by, tol; };  // xc, yc : centroïde dans la case (m)
  std::vector<Plane> planes_;  // triées par clé
  bool surveyed_ = false;
};

}  // namespace pd
