// OpenBathy - BathyView : fenêtre d'export d'un levé ou de la surface fusionnée, en GeoTIFF ou en XYZ (T22 à T24 ; A-VALIDER
// Q83 à Q85)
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
#include <filesystem>

#include "BathyView_pi.h"
#include "NightWindows.h"
#include "bathycore/util/FileOpen.h"
#include "core/Lang.h"
#include "core/LiveGrid.h"
#include "core/WebMerc.h"

#define U8(s) wxString::FromUTF8(pd::tr(s))
#define W8(s) wxString::FromUTF8(s)  // données : pas de traduction

static wxString SizeText(long long b) {
  return b >= (1LL << 30) ? wxString::Format(U8("%.2f Go"), (double)b / (double)(1LL << 30))
                          : wxString::Format(U8("%.0f Mo"), std::max(1.0, (double)b / (double)(1LL << 20)));
}

ExportDialog::ExportDialog(wxWindow* parent, BathyView_pi* pi, const std::vector<pd::DbSource>& sel)
    : wxDialog(parent, wxID_ANY, U8("BathyView — exporter")), m_pi(pi), m_sel(sel) {
  if (sel.size() == 1) m_src = sel.front();
  const pd::DbSource& d = m_src;
  FollowScheme(this);
  m_boxOk = m_pi->ViewBox(m_box);
  auto* col = new wxBoxSizer(wxVERTICAL);
  auto* g = m_grid = new wxFlexGridSizer(2, 8, 12);
  g->AddGrowableCol(1, 1);
  const auto label = [&](const wxString& t) {
    auto* l = new wxStaticText(this, wxID_ANY, t);
    g->Add(l, 0, wxALIGN_CENTER_VERTICAL);
    return l;
  };

  label(U8("Exporter"));
  auto* what = new wxBoxSizer(wxVERTICAL);
  m_one = new wxRadioButton(this, wxID_ANY,
                            sel.size() > 1 ? wxString::Format(U8("Levés sélectionnés : %d (un fichier par levé)"), (int)sel.size())
                                           : U8("Levé sélectionné"),
                            wxDefaultPosition, wxDefaultSize, wxRB_GROUP);
  m_all = new wxRadioButton(this, wxID_ANY, U8("Surface fusionnée (carte)"));
  m_one->Enable(!sel.empty());
  m_one->SetToolTip(U8("Sélectionner un ou plusieurs levés dans la liste ; chacun donne un fichier"));
  m_all->SetToolTip(U8("Ce que montre la carte : dans chaque pixel, la valeur du levé prioritaire parmi les levés visibles"));
  what->Add(m_one);
  what->Add(m_all, 0, wxTOP, 4);
  g->Add(what);

  m_lOne = label(U8("Levé"));
  auto* id = new wxBoxSizer(wxVERTICAL);
  m_oneId = id;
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

  m_lCand = label(U8("Levés de la zone"));
  m_list = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(330), FromDIP(74)),
                          wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
  g->Add(m_list, 0, wxEXPAND);

  label(U8("Format"));
  wxArrayString formats;
  formats.Add("GeoTIFF (.tif)");
  formats.Add("XYZ (.xyz)");
  m_format = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, formats);
  m_format->SetToolTip(U8("GeoTIFF : image, pour QGIS et les logiciels de cartographie. XYZ : texte, un point par pixel, bien plus gros."));
  g->Add(m_format, 0, wxEXPAND);

  label(U8("Coordonnées"));
  m_coords = new wxChoice(this, wxID_ANY);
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

  m_lLevel = label(U8("Taille des pixels"));
  m_levelBox = new wxChoice(this, wxID_ANY);
  m_levelBox->SetToolTip(U8("Un levé plus grossier est répété sur les petits pixels : le fichier grossit sans gagner en précision"));
  g->Add(m_levelBox, 0, wxEXPAND);

  label(U8("Référence verticale"));
  m_datum = new wxChoice(this, wxID_ANY);
  g->Add(m_datum, 0, wxEXPAND);

  label(U8("Valeurs"));
  wxArrayString signs;
  signs.Add(U8("Altitudes (fond négatif)"));
  signs.Add(U8("Profondeurs (positives vers le bas)"));
  m_sign = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, signs);
  g->Add(m_sign, 0, wxEXPAND);

  g->AddSpacer(0);
  m_interp = new wxCheckBox(this, wxID_ANY, U8("Inclure les pixels interpolés"));
  g->Add(m_interp);

  m_lOrigin = label("");
  m_origin = new wxCheckBox(this, wxID_ANY, U8("Écrire de quel levé vient chaque pixel"));
  m_origin->SetValue(true);
  g->Add(m_origin);

  g->AddSpacer(0);
  m_personal = new wxCheckBox(this, wxID_ANY, U8("Écrire l'auteur et la remarque (peuvent contenir des données personnelles)"));
  g->Add(m_personal);

  label(U8("Taille"));
  m_size = new wxStaticText(this, wxID_ANY, "");
  g->Add(m_size, 0, wxEXPAND);
  col->Add(g, 0, wxEXPAND | wxALL, 12);

  col->Add(new wxStaticLine(this), 0, wxEXPAND | wxLEFT | wxRIGHT, 12);
  m_lic = new wxStaticText(this, wxID_ANY, "");
  col->Add(m_lic, 0, wxALL, 12);
  auto* br = new wxBoxSizer(wxHORIZONTAL);
  m_ok = new wxButton(this, wxID_ANY, U8("Exporter…"));
  m_ok->SetDefault();
  br->AddStretchSpacer();
  br->Add(m_ok, 0, wxRIGHT, 6);
  br->Add(new wxButton(this, wxID_CANCEL, U8("Annuler")));
  col->Add(br, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

  (m_sel.empty() ? m_all : m_one)->SetValue(true);
  m_sign->SetSelection(0);
  m_format->SetSelection(0);
  SetSizer(col);
  RefreshWhat();
  CentreOnParent();

  const auto zoned = [this](wxCommandEvent&) { RefreshZone(); };
  const auto changed = [this](wxCommandEvent&) { RefreshSize(); };
  const auto switched = [this](wxCommandEvent&) { RefreshWhat(); };
  m_one->Bind(wxEVT_RADIOBUTTON, switched);
  m_all->Bind(wxEVT_RADIOBUTTON, switched);
  m_whole->Bind(wxEVT_RADIOBUTTON, zoned);
  m_view->Bind(wxEVT_RADIOBUTTON, zoned);
  m_interp->Bind(wxEVT_CHECKBOX, changed);
  m_origin->Bind(wxEVT_CHECKBOX, changed);
  m_personal->Bind(wxEVT_CHECKBOX, changed);
  m_levelBox->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
    const int k = m_levelBox->GetSelection();
    m_level = k > 0 && (size_t)k < m_levels.size() ? m_levels[(size_t)k] : 0;
    RefreshSize();
  });
  m_format->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { RefreshFormat(); });
  m_coords->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { m_xyzCoords = m_coords->GetSelection(); });
  m_ok->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnExport(); });
}

void ExportDialog::ReadControls() {
  m_opt = pd::SurveyExportOptions();
  m_opt.id = m_src.id;
  m_opt.personal = m_personal->GetValue();
  m_opt.format = m_format->GetSelection() == 1 ? pd::SurveyFormat::Xyz : pd::SurveyFormat::GeoTiff;
  const int c = m_coords->GetSelection();
  m_opt.coords = c == 2 ? pd::SurveyCoords::Utm : c == 1 ? pd::SurveyCoords::WebMercator : pd::SurveyCoords::Wgs84;
  m_opt.box = m_boxOk && m_view->GetValue();
  m_opt.lonMin = m_box[0];
  m_opt.lonMax = m_box[1];
  m_opt.latMin = m_box[2];
  m_opt.latMax = m_box[3];
  const int k = m_datum->GetSelection();
  m_opt.merged = Merged();
  if (m_opt.merged) {
    constexpr pd::Datum refs[] = {pd::Datum::Cd, pd::Datum::Lat, pd::Datum::Msl, pd::Datum::Ell};  // ordre de la liste
    m_opt.datum = refs[k > 0 && k < 4 ? k : 0];
    const int l = m_levelBox->GetSelection();
    m_opt.level = l >= 0 && (size_t)l < m_levels.size() ? m_levels[(size_t)l] : 0;
    m_opt.origin = m_origin->GetValue();
    m_opt.elevation = m_sign->GetSelection() != 1;
    m_opt.interpolated = m_interp->GetValue();
    return;
  }
  if (Several()) {
    constexpr pd::Datum refs[] = {pd::Datum::Cd, pd::Datum::Lat, pd::Datum::Msl, pd::Datum::Ell};
    m_opt.ownDatum = k <= 0 || k > 4;
    if (!m_opt.ownDatum) m_opt.datum = refs[k - 1];
    m_opt.elevation = m_sign->GetSelection() != 1;
    m_opt.interpolated = m_interp->GetValue();
    return;
  }
  m_opt.ownDatum = k <= 0 || (size_t)k > m_others.size();
  if (!m_opt.ownDatum) m_opt.datum = m_others[(size_t)k - 1];
  m_opt.elevation = m_sign->GetSelection() != 1;
  m_opt.interpolated = m_interp->GetValue();
}

pd::SurveyExportOptions ExportDialog::OptionsOf(const pd::DbSource& d) const {
  pd::SurveyExportOptions o = m_opt;
  o.id = d.id;
  if (!o.ownDatum && o.datum == pd::SurveyOwnDatum(d)) o.ownDatum = true;
  return o;
}

void ExportDialog::RefreshWhat() {
  const bool all = Merged(), several = Several();
  m_grid->Show(m_oneId, !all && !several, true);
  m_lOne->Show(!all && !several);
  for (wxWindow* w : std::initializer_list<wxWindow*>{m_lCand, m_list}) w->Show(all || several);
  for (wxWindow* w : std::initializer_list<wxWindow*>{m_lLevel, m_levelBox, m_lOrigin, m_origin}) w->Show(all);
  m_whole->SetLabel(all ? U8("Base entière") : several ? U8("Levés entiers") : U8("Levé entier"));
  // surface fusionnée : zone affichée par défaut (la base entière peut donner un fichier énorme) ; un levé : entier
  (all && m_boxOk ? m_view : m_whole)->SetValue(true);
  m_datum->Clear();
  if (all) {
    for (pd::Datum k : {pd::Datum::Cd, pd::Datum::Lat, pd::Datum::Msl, pd::Datum::Ell})
      m_datum->Append(W8(pd::DatumName(k).c_str()));
    m_datum->Enable();
  } else if (several) {
    m_datum->Append(U8("Celle de chaque levé"));
    for (pd::Datum k : {pd::Datum::Cd, pd::Datum::Lat, pd::Datum::Msl, pd::Datum::Ell})
      m_datum->Append(W8(pd::DatumName(k).c_str()));
    m_datum->Enable();
  } else {
    m_others = pd::SurveyOtherDatums(m_src);
    m_datum->Append(wxString::Format(U8("Celle du levé : %s"), W8(pd::DatumName(pd::SurveyOwnDatum(m_src)).c_str())));
    for (size_t i = 0; i < m_others.size(); i++) m_datum->Append(W8(pd::DatumName(m_others[i]).c_str()));
    m_datum->Enable(!m_others.empty());
  }
  m_datum->SetSelection(0);
  m_datum->SetToolTip(all ? U8("Un pixel sans lien avec cette référence reste vide ; leur nombre est donné à la fin. Les lacs ne sont pas exportés.")
                      : several ? U8("Un levé sans lien avec la référence choisie n'est pas exporté ; les autres le sont.")
                                : wxString());
  RefreshZone();
  GetSizer()->SetSizeHints(this);
  Fit();
}

// Licence et accord d'un levé dans une liste
static wxString CardText(const pd::DbSource& d) {
  return wxString::Format(U8("licence : %s ; partage : %s"), W8(pd::SurveyLicenceName(d.card).c_str()),
                          W8(pd::SurveySharingName(d.card).c_str()));
}

void ExportDialog::RefreshLicence() {
  wxString t;
  if (Merged() || Several()) {
    const std::vector<pd::DbSource>& v = Merged() ? m_cand : m_part;
    int unknown = 0, refused = 0;
    for (const auto& d : v) {
      unknown += !d.card.licenceKnown();
      refused += d.card.sharing != pd::SurveySharing::Yes;
    }
    t = wxString::Format(U8("Licence inconnue : %d levé(s) sur %d. Partage non accepté ou non précisé : %d sur %d."), unknown,
                         (int)v.size(), refused, (int)v.size()) +
        "\n" + (Merged() ? U8("Avant de partager ce fichier, vérifier la licence de chaque levé de la liste.")
                         : U8("Avant de partager ces fichiers, vérifier la licence de chaque levé de la liste."));
  } else {
    t = wxString::Format(U8("Licence de ce levé : %s. Accord de partage : %s."), W8(pd::SurveyLicenceName(m_src.card).c_str()),
                         W8(pd::SurveySharingName(m_src.card).c_str())) +
        "\n" + (m_src.card.licenceKnown() ? U8("Avant de partager ce fichier, vérifier que la licence le permet.")
                                          : U8("Avant de partager ce fichier, demander à l'auteur du levé."));
  }
  t.Replace("&", "&&");  // texte libre de la licence
  m_lic->SetLabel(t);
  m_lic->Wrap(FromDIP(470));
  GetSizer()->SetSizeHints(this);
  Fit();
}

void ExportDialog::RefreshZone() {
  ReadControls();
  pd::DbSource area = m_src;
  if (Merged()) {
    m_cand = pd::MergedCandidates(m_pi->DbSources(), m_opt);
    wxString names;
    int finest = 0;
    for (const auto& c : m_cand) {
      names += (names.empty() ? "" : "\n") + W8(c.name.c_str()) + (c.date.empty() ? "" : "  " + W8(c.date.c_str())) + "  " + CardText(c);
      finest = std::max(finest, c.level);
    }
    m_list->ChangeValue(names);
    area = pd::MergedArea(m_cand, m_opt);
    m_levels.clear();
    m_levelBox->Clear();
    int sel = 0;
    for (int z = finest; z >= pd::kDbMinLevel && z > finest - 9; --z) {
      if (z == m_level) sel = (int)m_levels.size();
      m_levels.push_back(z);
      const double m = pd::PixelGroundSize(z, (area.latMin + area.latMax) / 2);
      m_levelBox->Append(wxString::Format(z == finest ? U8("%.2f m (levé le plus fin)") : U8("%.2f m"), m));
    }
    if (!m_levels.empty()) m_levelBox->SetSelection(sel);
  }
  m_utm = Merged() && m_cand.empty() ? 0 : pd::SurveyUtmEpsg(area);
  if (Several()) {
    m_part.clear();
    wxString names;
    bool utm = true;
    for (const auto& d : m_sel) {
      long long w, h, b;
      if (!pd::EstimateSurveyExport(d, m_opt, w, h, b)) continue;  // hors de la zone
      m_part.push_back(d);
      names += (names.empty() ? "" : "\n") + W8(d.name.c_str()) + (d.date.empty() ? "" : "  " + W8(d.date.c_str())) + "  " + CardText(d);
      utm = utm && pd::SurveyUtmEpsg(d) != 0;
    }
    m_list->ChangeValue(names);
    m_utm = utm && !m_part.empty() ? 1 : 0;  // fuseau propre à chaque levé
  }
  m_coords->Clear();
  m_coords->Append(U8("WGS84 : longitude et latitude (degrés)"));
  m_coords->Append(U8("Web Mercator (mètres, EPSG:3857)"));
  if (m_utm && Several())
    m_coords->Append(U8("UTM, fuseau de chaque levé (mètres)"));
  else if (m_utm)
    m_coords->Append(wxString::Format(U8("UTM, fuseau %d %s (mètres, EPSG:%d)"), m_utm % 100, m_utm >= 32700 ? "S" : "N", m_utm));
  else if (m_xyzCoords == 2)
    m_xyzCoords = 0;
  RefreshLicence();
  RefreshFormat();
}

void ExportDialog::RefreshFormat() {
  const bool xyz = m_format->GetSelection() == 1;
  m_coords->Enable(xyz);
  m_coords->SetSelection(xyz ? m_xyzCoords : 1);
  m_interp->SetToolTip(xyz ? U8("Une quatrième colonne les marque : 0 mesuré, 1 interpolé.")
                           : U8("Une deuxième bande du fichier les marque : 0 mesuré, 1 interpolé."));
  m_origin->SetToolTip(xyz ? U8("La dernière colonne donne le numéro du levé ; les levés sont nommés au début du fichier")
                           : U8("La dernière bande donne le numéro du levé ; les levés sont nommés dans les informations du fichier"));
  RefreshSize();
}

void ExportDialog::RefreshSize() {
  m_personal->Enable(!Merged() || m_origin->GetValue());  // sans liste des levés, aucun nom n'est écrit
  ReadControls();
  const bool xyz = m_opt.format == pd::SurveyFormat::Xyz;
  long long w = 0, h = 0, b = 0, cells = 0;
  if (Several()) {
    m_bytes = 0;
    for (const auto& d : m_part)
      if (xyz ? pd::EstimateSurveyXyz(d, m_opt, w, b) : pd::EstimateSurveyExport(d, m_opt, w, h, b)) m_bytes += b;
    m_ok->Enable(!m_part.empty());
    const int away = (int)(m_sel.size() - m_part.size());
    m_size->SetLabel(m_part.empty() ? U8("Aucun pixel de ces levés dans la zone affichée")
                                    : wxString::Format(U8("%d fichiers, %s au plus"), (int)m_part.size(), SizeText(m_bytes)) +
                                          (away ? wxString::Format(U8(" (levés hors de la zone : %d)"), away) : wxString()));
    return;
  }
  bool big = false;
  const bool ok = Merged() ? pd::EstimateMerged(m_cand, m_opt, w, h, cells, b, big)
                  : xyz    ? pd::EstimateSurveyXyz(m_src, m_opt, w, b)
                           : pd::EstimateSurveyExport(m_src, m_opt, w, h, b);
  if (Merged() && xyz) w = cells;
  m_bytes = b;
  m_ok->Enable(ok && !big);
  if (!ok || big) {
    m_size->SetLabel(big        ? U8("Trop de pixels pour un seul fichier : choisir des pixels plus grands")
                     : Merged() ? U8("Aucun levé visible dans cette zone")
                                : U8("Aucun pixel du levé dans la zone affichée"));
    return;
  }
  const wxString size = SizeText(b);
  m_size->SetLabel(xyz ? wxString::Format(U8("%lld points, %s au plus"), w, size)
                       : wxString::Format(U8("%lld × %lld pixels, %s au plus"), w, h, size));
}

// Un fichier par levé, dans un dossier choisi
void ExportDialog::ExportSeveral() {
  const bool xyz = m_opt.format == pd::SurveyFormat::Xyz;
  if (m_bytes >= (1LL << 30) &&
      wxMessageBox(wxString::Format(U8("Ces fichiers peuvent atteindre %.1f Go en tout, et l'export durer longtemps.\n\nContinuer ?"),
                                    (double)m_bytes / (double)(1LL << 30)),
                   "BathyView", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) != wxYES)
    return;
  wxDirDialog dd(this, wxString::Format(U8("Dossier où écrire les fichiers (%d)"), (int)m_part.size()), "", wxDD_DEFAULT_STYLE);
  if (dd.ShowModal() != wxID_OK) return;
  const std::filesystem::path dir = std::filesystem::u8path(std::string(dd.GetPath().ToUTF8().data()));
  const std::vector<std::string> names = pd::SurveyFileNames(m_part);
  m_files.clear();
  int there = 0;
  wxString list;
  for (size_t k = 0; k < m_part.size(); ++k) {
    const std::string path = (dir / std::filesystem::u8path(names[k] + (xyz ? ".xyz" : ".tif"))).u8string();
    if (bathycore::util::FileSize(path) >= 0 && ++there <= 10) list += "\n- " + W8((names[k] + (xyz ? ".xyz" : ".tif")).c_str());
    m_files.push_back({OptionsOf(m_part[k]), path});
  }
  if (there > 10) list += "\n…";
  if (there && wxMessageBox(wxString::Format(U8("Fichiers déjà présents dans ce dossier : %d"), there) + list + "\n\n" + U8("Les remplacer ?"),
                            "BathyView", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this) != wxYES)
    return;
  EndModal(wxID_OK);
}

void ExportDialog::OnExport() {
  ReadControls();
  if (Several()) return ExportSeveral();
  const bool all = Merged(), xyz = m_opt.format == pd::SurveyFormat::Xyz;
  if (all && m_bytes >= (1LL << 30) &&
      wxMessageBox(wxString::Format(U8("Ce fichier peut atteindre %.1f Go, et l'export durer longtemps.\nPour un fichier plus petit, choisir "
                                       "la zone affichée ou des pixels plus grands.\n\nContinuer ?"),
                                    (double)m_bytes / (double)(1LL << 30)),
                   "BathyView", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) != wxYES)
    return;
  const bool sim = all ? std::any_of(m_cand.begin(), m_cand.end(), [](const pd::DbSource& c) { return pd::IsSimulatedSource(c); })
                       : pd::IsSimulatedSource(m_src);
  std::string base = all ? pd::tr("surface_fusionnee") + ("_" + wxDateTime::Now().FormatISODate().ToStdString())
                         : pd::SurveyFileName(m_src);
  if (sim) base += "_SIMULATION";
  wxFileDialog fd(this, all ? U8("Exporter la surface fusionnée…") : U8("Exporter le levé…"), "", W8(base.c_str()) + (xyz ? ".xyz" : ".tif"),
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
  m_files = {{m_opt, path}};
  EndModal(wxID_OK);
}
