// OpenBathy - BathyView : fenêtre d'export d'un levé en GeoTIFF ou en XYZ (T22, T23 ; A-VALIDER Q83, Q84)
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

#include "ExportDialog.h"

#include <wx/statline.h>

#include <algorithm>

#include "BathyView_pi.h"
#include "NightWindows.h"
#include "bathycore/util/FileOpen.h"
#include "core/Lang.h"
#include "core/LiveGrid.h"

#define U8(s) wxString::FromUTF8(pd::tr(s))
#define W8(s) wxString::FromUTF8(s)  // données : pas de traduction

ExportDialog::ExportDialog(wxWindow* parent, BathyView_pi* pi, const pd::DbSource& d)
    : wxDialog(parent, wxID_ANY, U8("BathyView — exporter un levé")), m_pi(pi), m_src(d) {
  FollowScheme(this);
  m_boxOk = m_pi->ViewBox(m_box);
  auto* col = new wxBoxSizer(wxVERTICAL);
  auto* g = new wxFlexGridSizer(2, 8, 12);
  g->AddGrowableCol(1, 1);
  const auto label = [&](const wxString& t) { g->Add(new wxStaticText(this, wxID_ANY, t), 0, wxALIGN_CENTER_VERTICAL); };

  label(U8("Levé"));
  auto* id = new wxBoxSizer(wxVERTICAL);
  wxString name = W8(d.name.c_str());
  name.Replace("&", "&&");  // pas un raccourci clavier
  auto* n = new wxStaticText(this, wxID_ANY, name, wxDefaultPosition, wxSize(FromDIP(330), -1),
                             wxST_ELLIPSIZE_MIDDLE | wxST_NO_AUTORESIZE);
  n->SetToolTip(W8(d.name.c_str()));
  n->SetFont(n->GetFont().Bold());
  id->Add(n, 0, wxEXPAND);
  id->Add(new wxStaticText(this, wxID_ANY, wxString::Format(U8("%s, résolution %.2f m"), W8(d.date.c_str()), d.res)));
  if (pd::IsSimulatedSource(d)) {
    auto* sim = new wxStaticText(this, wxID_ANY, " " + U8("SIMULATION") + " ");
    sim->SetBackgroundColour(wxColour(200, 30, 30));
    sim->SetForegroundColour(*wxWHITE);
    id->Add(sim, 0, wxTOP, 2);
  }
  g->Add(id, 0, wxEXPAND);

  label(U8("Format"));
  wxArrayString formats;
  formats.Add("GeoTIFF (.tif)");
  formats.Add("XYZ (.xyz)");
  m_format = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, formats);
  m_format->SetToolTip(U8("GeoTIFF : image, pour QGIS et les logiciels de cartographie. XYZ : texte, un point par case, bien plus gros."));
  g->Add(m_format, 0, wxEXPAND);

  label(U8("Coordonnées"));
  m_utm = pd::SurveyUtmEpsg(d);
  wxArrayString coords;
  coords.Add(U8("WGS84 : longitude et latitude (degrés)"));
  coords.Add(U8("Web Mercator (mètres, EPSG:3857)"));
  if (m_utm)
    coords.Add(wxString::Format(U8("UTM, fuseau %d %s (mètres, EPSG:%d)"), m_utm % 100, m_utm >= 32700 ? "S" : "N", m_utm));
  m_coords = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, coords);
  m_coords->SetToolTip(U8("Au choix pour un XYZ. Un GeoTIFF est toujours en Web Mercator, comme la base : aucune valeur n'est recalculée."));
  g->Add(m_coords, 0, wxEXPAND);

  label(U8("Zone"));
  auto* zone = new wxBoxSizer(wxVERTICAL);
  m_whole = new wxRadioButton(this, wxID_ANY, U8("Levé entier"), wxDefaultPosition, wxDefaultSize, wxRB_GROUP);
  m_view = new wxRadioButton(this, wxID_ANY, U8("Zone affichée sur la carte"));
  m_view->Enable(m_boxOk);
  zone->Add(m_whole);
  zone->Add(m_view, 0, wxTOP, 4);
  g->Add(zone);

  label(U8("Référence verticale"));
  m_others = pd::SurveyOtherDatums(d);
  wxArrayString refs;
  refs.Add(wxString::Format(U8("Celle du levé : %s"), W8(pd::DatumName(pd::SurveyOwnDatum(d)).c_str())));
  for (size_t i = 0; i < m_others.size(); i++) refs.Add(W8(pd::DatumName(m_others[i]).c_str()));
  m_datum = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, refs);
  m_datum->Enable(!m_others.empty());
  g->Add(m_datum, 0, wxEXPAND);

  label(U8("Valeurs"));
  wxArrayString signs;
  signs.Add(U8("Altitudes (fond négatif)"));
  signs.Add(U8("Profondeurs (positives vers le bas)"));
  m_sign = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, signs);
  g->Add(m_sign, 0, wxEXPAND);

  g->AddSpacer(0);
  m_interp = new wxCheckBox(this, wxID_ANY, U8("Inclure les cases interpolées"));
  g->Add(m_interp);

  label(U8("Taille"));
  m_size = new wxStaticText(this, wxID_ANY, "");
  g->Add(m_size, 0, wxEXPAND);
  col->Add(g, 0, wxEXPAND | wxALL, 12);

  col->Add(new wxStaticLine(this), 0, wxEXPAND | wxLEFT | wxRIGHT, 12);
  auto* lic = new wxStaticText(this, wxID_ANY,
                               U8("Avant de partager ce fichier, vérifier la licence du levé : BathyView ne la connaît pas."));
  lic->Wrap(FromDIP(470));
  col->Add(lic, 0, wxALL, 12);
  auto* br = new wxBoxSizer(wxHORIZONTAL);
  m_ok = new wxButton(this, wxID_ANY, U8("Exporter…"));
  m_ok->SetDefault();
  br->AddStretchSpacer();
  br->Add(m_ok, 0, wxRIGHT, 6);
  br->Add(new wxButton(this, wxID_CANCEL, U8("Annuler")));
  col->Add(br, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

  m_whole->SetValue(true);
  m_datum->SetSelection(0);
  m_sign->SetSelection(0);
  m_format->SetSelection(0);
  RefreshFormat();
  SetSizerAndFit(col);
  CentreOnParent();

  const auto changed = [this](wxCommandEvent&) { RefreshSize(); };
  m_whole->Bind(wxEVT_RADIOBUTTON, changed);
  m_view->Bind(wxEVT_RADIOBUTTON, changed);
  m_interp->Bind(wxEVT_CHECKBOX, changed);
  m_format->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { RefreshFormat(); });
  m_coords->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { m_xyzCoords = m_coords->GetSelection(); });
  m_ok->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnExport(); });
}

void ExportDialog::ReadControls() {
  m_opt = pd::SurveyExportOptions();
  m_opt.id = m_src.id;
  m_opt.format = m_format->GetSelection() == 1 ? pd::SurveyFormat::Xyz : pd::SurveyFormat::GeoTiff;
  const int c = m_coords->GetSelection();
  m_opt.coords = c == 2 ? pd::SurveyCoords::Utm : c == 1 ? pd::SurveyCoords::WebMercator : pd::SurveyCoords::Wgs84;
  m_opt.box = m_boxOk && m_view->GetValue();
  m_opt.lonMin = m_box[0];
  m_opt.lonMax = m_box[1];
  m_opt.latMin = m_box[2];
  m_opt.latMax = m_box[3];
  const int k = m_datum->GetSelection();
  m_opt.ownDatum = k <= 0 || (size_t)k > m_others.size();
  if (!m_opt.ownDatum) m_opt.datum = m_others[(size_t)k - 1];
  m_opt.elevation = m_sign->GetSelection() != 1;
  m_opt.interpolated = m_interp->GetValue();
}

void ExportDialog::RefreshFormat() {
  const bool xyz = m_format->GetSelection() == 1;
  m_coords->Enable(xyz);
  m_coords->SetSelection(xyz ? m_xyzCoords : 1);
  m_interp->SetToolTip(xyz ? U8("Une quatrième colonne les marque : 0 mesurée, 1 interpolée.")
                           : U8("Une deuxième bande du fichier les marque : 0 mesurée, 1 interpolée."));
  RefreshSize();
}

void ExportDialog::RefreshSize() {
  ReadControls();
  const bool xyz = m_opt.format == pd::SurveyFormat::Xyz;
  long long w = 0, h = 0, b = 0;
  const bool ok = xyz ? pd::EstimateSurveyXyz(m_src, m_opt, w, b) : pd::EstimateSurveyExport(m_src, m_opt, w, h, b);
  m_ok->Enable(ok);
  if (!ok) {
    m_size->SetLabel(U8("Aucune case du levé dans la zone affichée"));
    return;
  }
  const wxString size = b >= (1LL << 30) ? wxString::Format(U8("%.2f Go"), (double)b / (double)(1LL << 30))
                                         : wxString::Format(U8("%.0f Mo"), std::max(1.0, (double)b / (double)(1LL << 20)));
  m_size->SetLabel(xyz ? wxString::Format(U8("%lld points, %s au plus"), w, size)
                       : wxString::Format(U8("%lld × %lld cases, %s au plus"), w, h, size));
}

void ExportDialog::OnExport() {
  ReadControls();
  const bool sim = pd::IsSimulatedSource(m_src), xyz = m_opt.format == pd::SurveyFormat::Xyz;
  std::string base = pd::SurveyFileName(m_src);
  if (sim) base += "_SIMULATION";
  wxFileDialog fd(this, U8("Exporter le levé…"), "", W8(base.c_str()) + (xyz ? ".xyz" : ".tif"),
                  xyz ? "XYZ (*.xyz)|*.xyz" : "GeoTIFF (*.tif)|*.tif",
                  wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
  if (fd.ShowModal() != wxID_OK) return;
  const std::string asked = fd.GetPath().ToUTF8().data();
  const wxString low = fd.GetPath().Lower();
  std::string path = asked;
  if (xyz ? !low.EndsWith(".xyz") && !low.EndsWith(".txt") : !low.EndsWith(".tif") && !low.EndsWith(".tiff"))
    path += xyz ? ".xyz" : ".tif";
  if (sim) path = bathycore::util::SimulationName(path);
  if (path != asked && bathycore::util::FileSize(path) >= 0 &&  // autre nom que celui confirmé dans la fenêtre
      wxMessageBox(wxString::Format(U8("Le fichier existe déjà : %s\nLe remplacer ?"), W8(path.c_str())), "BathyView",
                   wxYES_NO | wxICON_QUESTION, this) != wxYES)
    return;
  m_path = path;
  EndModal(wxID_OK);
}
