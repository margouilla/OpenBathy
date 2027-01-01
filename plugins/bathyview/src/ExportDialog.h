// OpenBathy - BathyView : fenêtre d'export d'un levé en GeoTIFF (T22, A-VALIDER Q83)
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

// Fenêtre modale ouverte depuis « Gestion des données » : format, coordonnées, zone, référence verticale, sens des valeurs, cases
// interpolées, taille annoncée, rappel de la licence ; puis choix du fichier. L'export lui-même est une opération de la
// base (BathyView_pi::DbExportSurvey).
#pragma once
#include <wx/wx.h>

#include <string>
#include <vector>

#include "core/SurveyExport.h"

class BathyView_pi;

class ExportDialog : public wxDialog {
 public:
  // sel : levés sélectionnés ; plusieurs : un fichier par levé dans un dossier ; aucun : surface fusionnée seulement (T24)
  ExportDialog(wxWindow* parent, BathyView_pi* pi, const std::vector<pd::DbSource>& sel);
  // Après wxID_OK : fichiers à écrire, chemins en UTF-8
  const std::vector<std::pair<pd::SurveyExportOptions, std::string>>& Files() const { return m_files; }

 private:
  void ReadControls();
  bool Merged() const { return m_all->GetValue(); }
  bool Several() const { return !Merged() && m_sel.size() > 1; }
  pd::SurveyExportOptions OptionsOf(const pd::DbSource& d) const;  // m_opt pour ce levé (plusieurs levés)
  void ExportSeveral();
  void RefreshWhat();    // levé ou surface fusionnée : lignes montrées, références
  void RefreshZone();    // levés de la zone, tailles de case, fuseau UTM
  void RefreshLicence();  // rappel avant partage
  void RefreshFormat();
  void RefreshSize();
  void OnExport();

  BathyView_pi* m_pi;
  pd::DbSource m_src;
  pd::DatumList m_others;  // références proposées après celle du levé
  pd::SurveyExportOptions m_opt;
  bool m_boxOk = false;
  double m_box[4] = {0, 0, 0, 0};  // zone affichée à l'ouverture (lon min, max, lat min, max)
  std::vector<std::pair<pd::SurveyExportOptions, std::string>> m_files;
  wxRadioButton *m_whole = nullptr, *m_view = nullptr;
  std::vector<pd::DbSource> m_sel;   // levés sélectionnés
  std::vector<pd::DbSource> m_part;  // plusieurs levés : ceux qui touchent la zone
  std::vector<pd::DbSource> m_cand;  // surface fusionnée : levés de la zone
  std::vector<int> m_levels;         // surface fusionnée : niveaux proposés
  int m_level = 0;                   // niveau choisi à la main ; 0 : le plus fin de la zone
  long long m_bytes = 0;             // taille annoncée
  wxFlexGridSizer* m_grid = nullptr;
  wxSizer* m_oneId = nullptr;
  wxRadioButton *m_one = nullptr, *m_all = nullptr;
  wxStaticText *m_lOne = nullptr, *m_lCand = nullptr, *m_lLevel = nullptr, *m_lOrigin = nullptr, *m_lic = nullptr;
  wxTextCtrl* m_list = nullptr;
  wxChoice* m_levelBox = nullptr;
  wxCheckBox* m_origin = nullptr;
  wxChoice *m_format = nullptr, *m_coords = nullptr;
  int m_utm = 0;       // code EPSG du fuseau du levé ; 0 : UTM non proposé
  int m_xyzCoords = 0;  // choix gardé pendant que le format GeoTIFF impose Web Mercator
  wxChoice *m_datum = nullptr, *m_sign = nullptr;
  wxCheckBox *m_interp = nullptr, *m_personal = nullptr;
  wxStaticText* m_size = nullptr;
  wxButton* m_ok = nullptr;
};
