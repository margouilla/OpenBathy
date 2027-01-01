// PersonalDepth_pi - personal bathymetry plugin for OpenCPN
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

// Fenêtre « Gestion des données » : import dans la base, liste des sources
// importées et de leurs métadonnées, priorité, classes, nettoyage, retrait,
// découpage des fichiers .pdb. Non modale, ouverte depuis le panneau principal.
#pragma once
#include <wx/wx.h>
#include <wx/combobox.h>
#include <wx/treelist.h>

#include <set>
#include <string>
#include <vector>

class BathyView_pi;

class DataDialog : public wxDialog {
 public:
  DataDialog(wxWindow* parent, BathyView_pi* pi);
  void RefreshDb();                    // sources et découpage
  void SetDbStatus(const wxString& t);  // opération en cours / dernier résultat
  std::vector<int64_t> SelectedSources() const;  // sources sélectionnées (une classe : toutes ses sources)

 private:
  void UpdateButtons();
  void UpdateDetails();
  void UpdateSplitInfo();
  void OnImport();
  void OnExport();  // un levé en GeoTIFF (T22, A-VALIDER Q83)
  void OnClean();
  void OnEdit();
  void OnCard();  // fiche du levé (T25)
  void OnResplit();

  BathyView_pi* m_pi;
  wxChoice* m_prio = nullptr;
  wxStaticText* m_split = nullptr;
  wxButton* m_splitBtn = nullptr;
  wxTreeListCtrl* m_tree = nullptr;
  wxTextCtrl* m_details = nullptr;
  wxButton *m_import = nullptr, *m_export = nullptr, *m_up = nullptr, *m_down = nullptr, *m_del = nullptr,
           *m_clean = nullptr, *m_zoom = nullptr, *m_edit = nullptr, *m_card = nullptr, *m_setClass = nullptr, *m_stop = nullptr;
  wxButton* m_soundEdit = nullptr;  // « Éditer les sondes… » (T20)
  wxButton* m_convert = nullptr;  // « Convertir en source normale… » : source « Direct » (T07b)
  wxStaticText* m_convertWhy = nullptr;  // raison du bouton grisé (A-VALIDER Q33)
  wxComboBox* m_class = nullptr;
  wxStaticText* m_status = nullptr;
  wxGauge* m_gauge = nullptr;
  std::set<std::string> m_collapsed;  // classes repliées dans la liste
};
