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

#include "core/Lang.h"
#include "SoundingEditDialog.h"
#include "NightWindows.h"

#include <algorithm>

#include "BathyView_pi.h"
#include "DataDialog.h"
#include "core/SoundingEdits.h"

#define U8(s) wxString::FromUTF8(pd::tr(s))
#define W8(s) wxString::FromUTF8(s)  // données : pas de traduction

SoundingEditDialog::SoundingEditDialog(DataDialog* parent, BathyView_pi* pi)
    : wxDialog(parent, wxID_ANY, U8("BathyView — éditer les sondes"), wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      m_data(parent),
      m_pi(pi) {
  FollowScheme(this);
  auto* col = new wxBoxSizer(wxVERTICAL);
  auto* intro = new wxStaticText(this, wxID_ANY,
                                 U8("Tracer une zone sur la carte, puis en rejeter ou en rétablir les sondes. Les "
                                    "éditions sont gardées avec la base et réappliquées à chaque réimport ; elles "
                                    "l'emportent toujours sur le filtre des sondes aberrantes."));
  intro->Wrap(FromDIP(460));
  col->Add(intro, 0, wxALL, 8);

  auto* zr = new wxBoxSizer(wxHORIZONTAL);
  m_draw = new wxButton(this, wxID_ANY, U8("Tracer une zone"));
  m_zone = new wxStaticText(this, wxID_ANY, "");
  zr->Add(m_draw, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
  zr->Add(m_zone, 1, wxALIGN_CENTER_VERTICAL);
  col->Add(zr, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

  auto* sb = new wxStaticBoxSizer(wxVERTICAL, this, U8("Sources"));
  m_sel = new wxRadioButton(sb->GetStaticBox(), wxID_ANY, U8("Sources sélectionnées dans Gestion des données"),
                            wxDefaultPosition, wxDefaultSize, wxRB_GROUP);
  m_all = new wxRadioButton(sb->GetStaticBox(), wxID_ANY, U8("Toutes les sources"));
  m_sel->SetValue(true);
  m_all->SetToolTip(U8("Aussi les sources importées plus tard sous un autre nom, quand elles couvrent la zone"));
  sb->Add(m_sel, 0, wxALL, 4);
  sb->Add(m_all, 0, wxLEFT | wxRIGHT | wxBOTTOM, 4);
  col->Add(sb, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

  auto* ar = new wxBoxSizer(wxHORIZONTAL);
  m_reject = new wxButton(this, wxID_ANY, U8("Rejeter les sondes de la zone"));
  m_restore = new wxButton(this, wxID_ANY, U8("Rétablir les sondes de la zone"));
  m_restore->SetToolTip(U8("Remet les sondes rejetées de la zone (par le filtre ou par une édition)"));
  ar->Add(m_reject, 0, wxRIGHT, 8);
  ar->Add(m_restore, 0);
  col->Add(ar, 0, wxLEFT | wxRIGHT | wxBOTTOM, 8);

  auto* lb = new wxStaticBoxSizer(wxVERTICAL, this, U8("Éditions de la base"));
  m_list = new wxListCtrl(lb->GetStaticBox(), wxID_ANY, wxDefaultPosition, wxSize(-1, FromDIP(150)),
                          wxLC_REPORT | wxLC_SINGLE_SEL);
  m_list->AppendColumn(U8("Date"), wxLIST_FORMAT_LEFT, FromDIP(130));
  m_list->AppendColumn(U8("Action"), wxLIST_FORMAT_LEFT, FromDIP(100));
  m_list->AppendColumn(U8("Sources"), wxLIST_FORMAT_LEFT, FromDIP(200));
  m_list->AppendColumn(U8("Sommets"), wxLIST_FORMAT_RIGHT, FromDIP(60));
  lb->Add(m_list, 1, wxEXPAND | wxALL, 4);
  m_delete = new wxButton(lb->GetStaticBox(), wxID_ANY, U8("Supprimer l'édition…"));
  m_delete->SetToolTip(U8("Retire l'édition de la base et réimporte les sources concernées depuis leurs fichiers "
                          "d'origine"));
  lb->Add(m_delete, 0, wxLEFT | wxRIGHT | wxBOTTOM, 4);
  col->Add(lb, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

  auto* close = new wxButton(this, wxID_CLOSE, U8("Fermer"));
  col->Add(close, 0, wxALIGN_RIGHT | wxRIGHT | wxBOTTOM, 8);
  SetSizerAndFit(col);
  SetMinSize(GetSize());

  // fermer la fenêtre abandonne la zone tracée (elle n'est plus dessinée)
  auto hide = [this]() {
    m_pi->CancelEditDraw();
    Hide();
  };
  close->Bind(wxEVT_BUTTON, [hide](wxCommandEvent&) { hide(); });
  Bind(wxEVT_CLOSE_WINDOW, [hide](wxCloseEvent&) { hide(); });
  // Échap : tracé annulé (la carte n'a pas toujours le clavier)
  Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& e) {
    if (e.GetKeyCode() == WXK_ESCAPE && m_pi->EditDrawState() == 1) {
      m_pi->CancelEditDraw();
      return;
    }
    e.Skip();
  });
  m_draw->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    if (m_pi->EditDrawState() == 1) m_pi->CancelEditDraw();
    else m_pi->StartEditDraw();
  });
  m_reject->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Apply(false); });
  m_restore->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Apply(true); });
  m_delete->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnDelete(); });
  m_list->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent&) { UpdateState(); });
  m_list->Bind(wxEVT_LIST_ITEM_DESELECTED, [this](wxListEvent&) { UpdateState(); });
  RefreshAll();
}

SoundingEditDialog::~SoundingEditDialog() { m_pi->EditDialogGone(this); }

void SoundingEditDialog::RefreshAll() {
  RefreshList();
  UpdateState();
}

void SoundingEditDialog::UpdateState() {
  const int st = m_pi->EditDrawState();
  const size_t n = m_pi->EditPolygon().size();
  wxString z;
  if (st == 1)
    z = wxString::Format(U8("Tracé en cours : %d sommet(s). Clic sur la carte : sommet ; double-clic : fermer ; "
                            "Échap : annuler."),
                         (int)n);
  else if (st == 2)
    z = wxString::Format(U8("Zone tracée : %d sommets."), (int)n);
  else
    z = U8("Aucune zone tracée.");
  if (m_zone->GetLabel() != z) {
    m_zone->SetLabel(z);
    m_zone->Wrap(FromDIP(330));
    Layout();
  }
  m_draw->SetLabel(st == 1 ? U8("Annuler le tracé") : st == 2 ? U8("Tracer une autre zone") : U8("Tracer une zone"));
  const bool busy = m_pi->DbBusy();
  m_reject->Enable(st == 2 && !busy);
  m_restore->Enable(st == 2 && !busy);
  m_delete->Enable(!busy && m_list->GetSelectedItemCount() == 1);
}

void SoundingEditDialog::RefreshList() {
  m_list->DeleteAllItems();
  m_uuids.clear();
  if (m_pi->Settings().dbFolder.empty()) return;
  pd::SoundingEditSet set;
  std::string err;
  if (!set.load(m_pi->Settings().dbFolder, err)) {
    m_list->InsertItem(0, W8(err.c_str()));
    m_uuids.emplace_back();
    return;
  }
  for (const pd::SoundingEdit& e : set.edits()) {
    wxString date = W8(e.created.c_str());  // « 2026-12-17T10:00:00Z » -> « 2026-12-17 10:00 UTC »
    if (date.size() >= 16) date = date.Left(10) + " " + date.Mid(11, 5) + " UTC";
    wxString src;
    for (const std::string& s : e.sources) src << (src.empty() ? "" : ", ") << W8(s.c_str());
    const long row = m_list->InsertItem(m_list->GetItemCount(), date);
    m_list->SetItem(row, 1, e.restore ? U8("rétablissement") : U8("rejet"));
    m_list->SetItem(row, 2, e.sources.empty() ? U8("toutes") : src);
    m_list->SetItem(row, 3, wxString::Format("%d", (int)e.lon.size()));
    m_uuids.push_back(e.uuid);
  }
}

std::vector<std::string> SoundingEditDialog::TargetNames(bool& all) const {
  all = m_all->GetValue();
  std::vector<std::string> names;
  if (all) return names;
  for (int64_t id : m_data->SelectedSources())
    for (const auto& d : m_pi->DbSources())
      if (d.id == id && std::find(names.begin(), names.end(), d.name) == names.end()) names.push_back(d.name);
  return names;
}

void SoundingEditDialog::Apply(bool restore) {
  if (m_pi->EditDrawState() != 2 || m_pi->DbBusy()) return;
  bool all = false;
  const std::vector<std::string> names = TargetNames(all);
  if (!all && names.empty()) {
    wxMessageBox(U8("Sélectionner des sources dans Gestion des données, ou choisir « Toutes les sources »."),
                 "BathyView", wxOK | wxICON_INFORMATION, this);
    return;
  }
  pd::SoundingEdit e;
  e.restore = restore;
  e.sources = names;
  for (const wxRealPoint& p : m_pi->EditPolygon()) {
    e.lon.push_back(p.x);
    e.lat.push_back(p.y);
  }
  m_pi->DbEditSoundings(e);
  m_pi->CancelEditDraw();  // zone appliquée : plus dessinée
  RefreshAll();
}

void SoundingEditDialog::OnDelete() {
  const long row = m_list->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
  if (row < 0 || row >= (long)m_uuids.size() || m_uuids[(size_t)row].empty()) return;
  m_pi->DbRemoveSoundingEdit(m_uuids[(size_t)row], this);
  RefreshAll();
}
