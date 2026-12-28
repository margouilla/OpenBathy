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

// Fenêtre d'import dans la base : fichiers, lecture des colonnes, convention
// de signe, système de coordonnées, référence verticale des Z et
// transformation vers le zéro hydrographique, classe. Les réglages sont
// mémorisés pour l'import suivant.
#pragma once
#include <map>
#include <wx/wx.h>
#include <wx/combobox.h>
#include <wx/spinctrl.h>
#include <wx/datectrl.h>
#include <wx/collpane.h>

#include <string>
#include <vector>

#include "core/BathyDb.h"
#include "core/BathyLayer.h"
#include "core/VerticalRef.h"
#include "BathyView_pi.h"
#include "core/PointCloud.h"

class ImportDialog : public wxDialog {
 public:
  // edit : sources déjà importées à modifier (relues si un réglage de lecture
  // change), sinon import de nouveaux fichiers
  ImportDialog(wxWindow* parent, BathyView_pi* pi,
               const std::vector<pd::DbSource>* edit = nullptr);
  // Conversion d'une source « Direct » en source normale (T07b, A-VALIDER Q32 d) : pas de fichiers ; Params() rend
  // une entrée sans chemin (les sondes sont lues ensuite)
  ImportDialog(wxWindow* parent, BathyView_pi* pi, const pd::DbSource& convert);
  // Valides après ShowModal() == wxID_OK
  const std::vector<pd::LayerParams>& Params() const { return m_out; }
  const std::string& Group() const { return m_group; }
  const std::string& SurveyDate() const { return m_date; }  // vide : non imposée
  bool NeedsReread() const { return m_reread; }  // modification : relire les fichiers
  // modification : fichiers relus même sans réglage changé (suppression d'une édition des sondes, T20)
  void ForceReread() { m_forceReread = true; }
  const std::string& Prefs() const { return m_prefs; }  // réglages d'import validés

 private:
  wxSizer* BuildFiles(wxWindow* p);
  wxSizer* BuildMain(wxWindow* p);
  wxSizer* BuildWater(wxWindow* p);
  wxSizer* BuildAdvanced(wxWindow* p);
  void Build(const std::vector<pd::DbSource>* edit);
  void UpdatePaneLabels();  // titres des sections repliables (résumé du réglage)
  // journaux de HydroBridge (.hbj) seuls, ou conversion : réglages sans objet cachés (WGS84, mètres, marée de
  // l'onglet Marée)
  bool HbjMode() const;
  void UpdateHbjMode();
  void FitToContent();      // taille de la fenêtre selon les sections ouvertes
  wxSizer* BuildCrs(wxWindow* p);
  wxSizer* BuildVref(wxWindow* p);
  void AddPaths(const wxArrayString& paths);
  void UpdateCrsControls();
  void UpdateVrefControls();
  void UpdateSummary();
  bool CurrentCrs(std::string& def, std::string& name);
  bool CurrentVref(pd::VerticalRefParams& v);
  void OnCrsChoice(wxCommandEvent& ev);
  void OnOk(wxCommandEvent&);

  BathyView_pi* m_pi;
  std::vector<pd::LayerParams> m_out;
  std::string m_group, m_date, m_prefs;
  // réglages de départ : ceux du dernier import, ou ceux de la source modifiée
  DisplaySettings m_init;
  bool m_edit = false, m_reread = false, m_prefsKnown = true, m_forceReread = false;
  bool m_convert = false;             // conversion d'une source « Direct »
  pd::DbSource m_convSrc;
  int m_hbjShown = -1;                // mode .hbj appliqué (-1 : pas encore)
  std::vector<wxWindow*> m_textOnly;  // réglages sans objet pour un .hbj
  std::vector<wxSizer*> m_textOnlyRows;
  std::vector<pd::DbSource> m_srcs;
  std::string m_initPrefs;
  wxCheckBox* m_dateOn = nullptr;
  wxDatePickerCtrl* m_datePick = nullptr;
  // Fichiers
  wxListBox* m_files = nullptr;
  wxStaticText* m_count = nullptr;
  // Sondes 3D des .sl3 (T21) : ligne montrée si un fichier de la liste en contient, réglages si la case est cochée
  void BuildSwath(wxWindow* p, wxSizer* box);
  void UpdateSwath();
  wxCheckBox *m_swath = nullptr, *m_swathSwap = nullptr;
  wxSpinCtrlDouble *m_swathAngle = nullptr, *m_swathMount = nullptr;
  wxSizer *m_swathRow = nullptr, *m_swathOpts = nullptr;
  int m_swathShown = -1;                     // 0 cachée, 1 case seule, 2 case et réglages
  std::map<std::string, bool> m_swathFiles;  // fichiers déjà regardés
  // Lecture
  wxChoice *m_order = nullptr, *m_sign = nullptr;
  wxButton* m_fmtBtn = nullptr;            // « Format… » : colonnes choisies
  wxStaticText* m_fmtInfo = nullptr;
  pd::TextFormat m_fmt;                    // format personnalisé des fichiers texte
  // aperçu sur `preview`, sinon sur le premier fichier texte de la liste
  void OnFormat(const wxString& preview = wxString());
  wxSpinCtrlDouble* m_offset = nullptr;
  wxCheckBox* m_antAuto = nullptr;
  wxSpinCtrlDouble *m_antFwd = nullptr, *m_antStbd = nullptr;
  double m_antManF = 0, m_antManS = 0;  // décalage saisi (affiché quand l'estimation est décochée)
  wxChoice* m_zUnit = nullptr;             // unité verticale du fichier : m / ft
  double m_unitF = 1.0;                    // unité affichée -> m (1 ou 0,3048)
  wxStaticText *m_offsetL = nullptr, *m_boundsU = nullptr;
  void OnZUnit();
  wxCheckBox* m_cache = nullptr;
  wxCheckBox *m_nodataOn = nullptr, *m_boundsOn = nullptr;
  wxCheckBox* m_resOn = nullptr;          // résolution de stockage imposée
  wxSpinCtrlDouble* m_res = nullptr;
  wxCheckBox* m_dmaxOn = nullptr;         // distance maximale d'interpolation imposée
  wxSpinCtrlDouble* m_dmax = nullptr;
  wxChoice* m_imethod = nullptr;          // méthode d'interpolation
  wxChoice* m_dtype = nullptr;            // type de données (grille / nuage, instrument)
  wxCheckBox* m_interp = nullptr;         // surface interpolée entre les sondes
  // filtre des sondes aberrantes (T20, A-VALIDER Q64 b) : nuages seulement
  wxCheckBox* m_spikeOn = nullptr;
  wxSpinCtrlDouble *m_spikeRel = nullptr, *m_spikeAbs = nullptr;  // % de la profondeur, m
  wxCheckBox* m_spikeCross = nullptr;     // comparer aussi aux routes voisines
  wxCheckBox* m_waterOn = nullptr;        // hauteurs d'eau observées
  wxTextCtrl* m_water = nullptr;
  wxStaticText* m_waterInfo = nullptr;    // résumé du format des hauteurs
  wxButton* m_waterFmtBtn = nullptr;
  pd::TextFormat m_waterFmt;              // format des fichiers de hauteurs
  int m_waterSignV = 0;                   // 0 sonde − hauteur, 1 sonde + hauteur
  bool m_waterFeet = false;
  void OnWaterFormat();
  void UpdateWaterInfo();
  wxButton* m_waterFile = nullptr;
  wxButton* m_waterDir = nullptr;
  wxButton* m_waterCurve = nullptr;
  wxButton* m_waterRefmar = nullptr;   // téléchargement REFMAR (Shom)
  wxComboBox* m_nodata = nullptr;
  wxSpinCtrlDouble *m_boundMin = nullptr, *m_boundMax = nullptr;
  // Coordonnées
  wxChoice* m_crs = nullptr;
  wxSpinCtrl* m_zone = nullptr;
  wxChoice* m_hemi = nullptr;
  wxTextCtrl* m_crsCustom = nullptr;
  wxCheckBox* m_prj = nullptr;
  // Référence verticale
  wxChoice* m_vref = nullptr;
  wxTextCtrl *m_vrFrance = nullptr, *m_vrZh = nullptr, *m_vrGeoid = nullptr, *m_vrDirect = nullptr;
  wxButton *m_vrFranceBtn = nullptr, *m_vrZhBtn = nullptr, *m_vrGeoidBtn = nullptr,
           *m_vrDirectBtn = nullptr;
  wxCheckBox* m_vrInvert = nullptr;
  wxStaticText* m_vrHelp = nullptr;
  // Classement
  wxComboBox* m_class = nullptr;
  // Disposition : contenu défilant, sections repliables, lignes masquables
  wxScrolledWindow* m_sc = nullptr;
  int m_btnH = 0;
  wxCollapsiblePane *m_paneCrs = nullptr, *m_paneVref = nullptr, *m_paneWater = nullptr,
                    *m_paneAdv = nullptr;
  wxSizer *m_zoneRow = nullptr, *m_customRow = nullptr;
  wxSizer* m_vrRows[4] = {nullptr, nullptr, nullptr, nullptr};
};
