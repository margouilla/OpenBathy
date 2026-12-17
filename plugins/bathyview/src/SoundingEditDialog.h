// OpenBathy - BathyView : fenêtre « Éditer les sondes » (rejet et rétablissement d'une zone, liste des éditions)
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

// Édition manuelle des sondes (tâche T20, A-VALIDER Q64 e) : non modale, ouverte par « Éditer les sondes… » de
// Gestion des données. Une zone est tracée sur la carte (clic par sommet, double-clic pour fermer, Échap pour
// annuler), puis ses sondes sont rejetées ou rétablies pour les sources sélectionnées dans la liste de Gestion des
// données ou pour toutes. Liste des éditions de la base ; « Supprimer l'édition » réimporte les sources concernées
// (seul retour exact en arrière).
#pragma once
#include <wx/wx.h>
#include <wx/listctrl.h>

#include <string>
#include <vector>

class BathyView_pi;
class DataDialog;

class SoundingEditDialog : public wxDialog {
 public:
  SoundingEditDialog(DataDialog* parent, BathyView_pi* pi);
  ~SoundingEditDialog() override;  // supprimée avec Gestion des données : le plugin l'oublie
  // zone tracée, boutons et liste des éditions (fin d'une opération de la base)
  void RefreshAll();
  void UpdateState();  // zone tracée et boutons (pendant le tracé)

 private:
  void RefreshList();
  void Apply(bool restore);
  void OnDelete();
  // sources visées : noms des sources sélectionnées dans Gestion des données (all = toutes)
  std::vector<std::string> TargetNames(bool& all) const;

  DataDialog* m_data;
  BathyView_pi* m_pi;
  wxButton* m_draw = nullptr;
  wxStaticText* m_zone = nullptr;
  wxRadioButton *m_sel = nullptr, *m_all = nullptr;
  wxButton *m_reject = nullptr, *m_restore = nullptr, *m_delete = nullptr;
  wxListCtrl* m_list = nullptr;
  std::vector<std::string> m_uuids;  // éditions de la liste, dans l'ordre affiché
};
