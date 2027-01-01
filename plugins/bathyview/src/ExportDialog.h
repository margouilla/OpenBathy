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
  ExportDialog(wxWindow* parent, BathyView_pi* pi, const pd::DbSource& d);
  const pd::SurveyExportOptions& Options() const { return m_opt; }  // après wxID_OK
  const std::string& Path() const { return m_path; }                // UTF-8

 private:
  void ReadControls();
  void RefreshFormat();
  void RefreshSize();
  void OnExport();

  BathyView_pi* m_pi;
  pd::DbSource m_src;
  pd::DatumList m_others;  // références proposées après celle du levé
  pd::SurveyExportOptions m_opt;
  bool m_boxOk = false;
  double m_box[4] = {0, 0, 0, 0};  // zone affichée à l'ouverture (lon min, max, lat min, max)
  std::string m_path;
  wxRadioButton *m_whole = nullptr, *m_view = nullptr;
  wxChoice *m_format = nullptr, *m_coords = nullptr;
  int m_utm = 0;       // code EPSG du fuseau du levé ; 0 : UTM non proposé
  int m_xyzCoords = 0;  // choix gardé pendant que le format GeoTIFF impose Web Mercator
  wxChoice *m_datum = nullptr, *m_sign = nullptr;
  wxCheckBox* m_interp = nullptr;
  wxStaticText* m_size = nullptr;
  wxButton* m_ok = nullptr;
};
