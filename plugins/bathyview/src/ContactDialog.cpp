// OpenBathy - BathyView : fenêtre « Contacts » (T19e)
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
#include "ContactDialog.h"
#include "NightWindows.h"
#include "core/NightColors.h"

#include <algorithm>
#include <cmath>

#include <bathycore/c2/ContactExport.h>
#include <bathycore/util/FileOpen.h>
#include <bathycore/util/Png.h>

#include <wx/filedlg.h>

#include "BathyView_pi.h"
#include "core/WaterLevel.h"

#define U8(s) wxString::FromUTF8(pd::tr(s))
#define W8(s) wxString::FromUTF8(s)  // données : pas de traduction

namespace {
constexpr int kThumbPx = 192;

wxString Moment(int64_t us) {  // « AAAA-MM-JJ hh:mm UTC »
  const std::string s = pd::FormatTime((long long)(us / 1000000), true);
  return us > 0 ? W8(s.substr(0, 16).c_str()) + " UTC" : wxString();
}

// Vignette PNG de HydroBridge (contrôlée à la réception), pixels agrandis sans lissage
wxBitmap ThumbBitmap(const std::string& png, int side) {
  int w = 0, h = 0;
  std::vector<uint8_t> px, rgb;
  std::string err;
  if (png.empty() || !bathycore::util::DecodePngIndexed(png, 512, w, h, px, rgb, err)) return wxBitmap();
  wxImage img(w, h, false);
  unsigned char* d = img.GetData();
  for (size_t k = 0; k < px.size(); ++k) std::copy_n(&rgb[3 * (size_t)px[k]], 3, d + 3 * k);
  if (const float dim = pd::LayerDim(); dim < 1.f)  // assombrie comme la mosaïque de la carte
    for (size_t k = 0; k < 3 * px.size(); ++k) d[k] = (unsigned char)(d[k] * dim);
  return wxBitmap(img.Scale(side, side, wxIMAGE_QUALITY_NEAREST));
}
}  // namespace

ContactDialog::ContactDialog(wxWindow* parent, BathyView_pi* pi)
    : wxDialog(parent, wxID_ANY, U8("BathyView — contacts"), wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      m_pi(pi) {
  FollowScheme(this, [this] { RefreshCard(); });  // vignette
  auto* col = new wxBoxSizer(wxVERTICAL);
  m_status = new wxStaticText(this, wxID_ANY, "");
  col->Add(m_status, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);
  m_list = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(640), FromDIP(200)),
                          wxLC_REPORT | wxLC_SINGLE_SEL);
  m_list->AppendColumn(U8("Nom"), wxLIST_FORMAT_LEFT, FromDIP(150));
  m_list->AppendColumn(U8("Type"), wxLIST_FORMAT_LEFT, FromDIP(75));
  m_list->AppendColumn(U8("État"), wxLIST_FORMAT_LEFT, FromDIP(75));
  m_list->AppendColumn(U8("Hauteur"), wxLIST_FORMAT_RIGHT, FromDIP(75));
  m_list->AppendColumn(U8("Date"), wxLIST_FORMAT_LEFT, FromDIP(145));
  m_list->AppendColumn(U8("Session"), wxLIST_FORMAT_LEFT, FromDIP(90));
  col->Add(m_list, 1, wxEXPAND | wxALL, 8);

  auto* card = new wxBoxSizer(wxHORIZONTAL);
  auto* pic = new wxBoxSizer(wxVERTICAL);
  const int side = FromDIP(kThumbPx);
  m_thumb = new wxStaticBitmap(this, wxID_ANY, wxBitmap(side, side), wxDefaultPosition, wxSize(side, side));
  m_noThumb = new wxStaticText(this, wxID_ANY, U8("pas de vignette (mosaïque absente)"));
  pic->Add(m_thumb, 0);
  pic->Add(m_noThumb, 0);
  card->Add(pic, 0, wxRIGHT, 10);
  m_text = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(400), side));
  card->Add(m_text, 1, wxEXPAND);
  col->Add(card, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

  m_export = new wxButton(this, wxID_ANY, U8("Exporter les contacts validés…"));
  col->Add(m_export, 0, wxLEFT | wxRIGHT | wxBOTTOM, 8);
  m_export->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ExportAccepted(); });

  auto* br = new wxBoxSizer(wxHORIZONTAL);
  m_accept = new wxButton(this, wxID_ANY, U8("Valider"));
  m_reject = new wxButton(this, wxID_ANY, U8("Rejeter"));
  m_reset = new wxButton(this, wxID_ANY, U8("Remettre à proposé"));
  m_drop = new wxButton(this, wxID_ANY, U8("Retirer"));
  m_drop->SetToolTip(U8("Enlève de la base un contact déjà supprimé dans HydroBridge"));
  m_center = new wxButton(this, wxID_ANY, U8("Centrer"));
  auto* close = new wxButton(this, wxID_CLOSE, U8("Fermer"));
  for (wxButton* b : {m_accept, m_reject, m_reset, m_drop, m_center}) br->Add(b, 0, wxRIGHT, 4);
  br->AddStretchSpacer();
  br->Add(close, 0);
  col->Add(br, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
  SetSizerAndFit(col);
  SetMinSize(GetSize());

  const auto hide = [this]() {
    Hide();
    m_pi->ContactsShowChanged();  // plus de contact mis en évidence
  };
  close->Bind(wxEVT_BUTTON, [hide](wxCommandEvent&) { hide(); });
  Bind(wxEVT_CLOSE_WINDOW, [hide](wxCloseEvent&) { hide(); });
  const auto choose = [this](pd::ContactState s) {
    const std::string id = Selected();
    if (!id.empty()) m_pi->SetContactState(id, s, this);
  };
  m_accept->Bind(wxEVT_BUTTON, [choose](wxCommandEvent&) { choose(pd::ContactState::Accepted); });
  m_reject->Bind(wxEVT_BUTTON, [choose](wxCommandEvent&) { choose(pd::ContactState::Rejected); });
  m_reset->Bind(wxEVT_BUTTON, [choose](wxCommandEvent&) { choose(pd::ContactState::Proposed); });
  m_drop->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    const std::string id = Selected();
    if (!id.empty()) m_pi->DropContact(id, this);
  });
  m_center->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_pi->CenterOnContact(Selected()); });
  m_list->Bind(wxEVT_LIST_ITEM_ACTIVATED, [this](wxListEvent&) { m_pi->CenterOnContact(Selected()); });
  const auto sel = [this](wxListEvent&) {
    if (m_filling) return;
    m_pi->SelectContact(Selected());
    RefreshCard();
  };
  m_list->Bind(wxEVT_LIST_ITEM_SELECTED, sel);
  m_list->Bind(wxEVT_LIST_ITEM_DESELECTED, sel);
  RefreshAll();
}

std::string ContactDialog::Selected() const {
  const long row = m_list->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
  return row >= 0 && row < (long)m_uuids.size() ? m_uuids[(size_t)row] : std::string();
}

void ContactDialog::RefreshAll() {
  const DisplaySettings& s = m_pi->Settings();
  const std::string unit = s.depthUnit.ToStdString(wxConvUTF8);
  const std::string keep = m_pi->SelectedContact();
  m_filling = true;
  m_list->DeleteAllItems();
  m_uuids.clear();
  for (const pd::DbContact& c : m_pi->Contacts()) {
    const pd::ContactState st = m_pi->ContactChoicesRef().state(c.uuid);
    const long row = m_list->InsertItem(m_list->GetItemCount(), W8(c.name.c_str()));
    m_list->SetItem(row, 1, W8(pd::ContactKindName(c.kind).c_str()));
    m_list->SetItem(row, 2, W8(pd::ContactStateName(st).c_str()));
    m_list->SetItem(row, 3, W8(pd::ContactHeightText(c, s.depthK, unit).c_str()));
    m_list->SetItem(row, 4, Moment(c.t));
    m_list->SetItem(row, 5, W8(c.session.substr(0, 8).c_str()));
    if (st == pd::ContactState::Rejected) m_list->SetItemTextColour(row, wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
    m_uuids.push_back(c.uuid);
    if (c.uuid == keep) {
      m_list->SetItemState(row, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
      m_list->EnsureVisible(row);
    }
  }
  m_filling = false;
  bool accepted = false;
  for (const pd::DbContact& c : m_pi->Contacts())
    accepted = accepted || m_pi->ContactChoicesRef().state(c.uuid) == pd::ContactState::Accepted;
  m_export->Enable(accepted);
  wxString t;
  if (!m_pi->ContactsError().empty()) t = W8(m_pi->ContactsError().c_str());
  else if (s.dbFolder.empty()) t = U8("Choisir un dossier de base (onglet Données) pour ranger et valider les contacts.");
  else if (m_uuids.empty())
    t = U8("Aucun contact : les repérer dans l'échogramme de HydroBridge (clic droit sur une bande latérale).");
  else
    t = U8("Contacts repérés dans l'échogramme de HydroBridge ; nom, type et note s'y modifient.");
  m_status->SetLabel(t);
  m_status->Wrap(std::max(FromDIP(400), GetClientSize().x - 16));
  RefreshCard();
}

// Même code que HydroBridge (libs/c2) ; `_SIMULATION` imposé au nom si un contact est simulé
void ContactDialog::ExportAccepted() {
  namespace c2 = bathycore::c2;
  std::vector<c2::ContactToExport> v;
  bool sim = false;
  for (const pd::DbContact& d : m_pi->Contacts()) {
    if (m_pi->ContactChoicesRef().state(d.uuid) != pd::ContactState::Accepted) continue;
    c2::Contact c;
    c.id = d.uuid;
    c.t = d.t;
    c.lat = d.lat;
    c.lon = d.lon;
    c.kind = d.kind;
    c.label = d.name;
    c.note = d.note;
    c.lengthM = d.lengthM;
    c.widthM = d.widthM;
    c.heightM = d.heightM;
    c.simulated = d.simulated;
    c.outline = d.outline;
    sim = sim || d.simulated;
    v.push_back({c, d.session});
  }
  if (v.empty()) {
    wxMessageBox(U8("Aucun contact validé."), "BathyView", wxOK | wxICON_INFORMATION, this);
    return;
  }
  wxFileDialog fd(this, U8("Exporter les contacts validés…"), "", sim ? "contacts_SIMULATION" : "contacts",
                  U8("GPX (*.gpx)|*.gpx|GeoJSON (*.geojson)|*.geojson"), wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
  if (fd.ShowModal() != wxID_OK) return;
  const std::string asked = fd.GetPath().ToUTF8().data();
  const auto has = [&asked](const std::string& e) {
    return asked.size() > e.size() && wxString::FromUTF8(asked.substr(asked.size() - e.size()).c_str()).Lower() == e;
  };
  const bool json = has(".geojson") || (!has(".gpx") && fd.GetFilterIndex() == 1);  // extension écrite, sinon le type choisi
  std::string path = asked;
  if (!has(".geojson") && !has(".gpx")) path += json ? ".geojson" : ".gpx";
  if (sim) path = bathycore::util::SimulationName(path);
  const wxString shown = W8(path.c_str());
  if (path != asked && bathycore::util::FileSize(path) >= 0 &&  // autre nom que celui confirmé dans la fenêtre
      wxMessageBox(wxString::Format(U8("Le fichier existe déjà : %s\nLe remplacer ?"), shown), "BathyView",
                   wxYES_NO | wxICON_QUESTION, this) != wxYES)
    return;
  std::string err;
  if (!bathycore::util::WriteFileReplace(path, json ? c2::ContactsGeoJson(v, "BathyView") : c2::ContactsGpx(v, "BathyView"),
                                         err)) {
    wxMessageBox(wxString::Format(U8("Écriture impossible : %s"), W8(err.c_str())), "BathyView", wxOK | wxICON_ERROR, this);
    return;
  }
  wxMessageBox(wxString::Format(U8("%d contact(s) validé(s) écrit(s) dans %s"), (int)v.size(), shown), "BathyView",
               wxOK | wxICON_INFORMATION, this);
}

void ContactDialog::RefreshCard() {
  const std::string id = Selected();
  const pd::DbContact* c = nullptr;
  for (const pd::DbContact& x : m_pi->Contacts())
    if (x.uuid == id) c = &x;
  const pd::ContactChoices& ch = m_pi->ContactChoicesRef();
  const pd::ContactState st = c ? ch.state(id) : pd::ContactState::Proposed;
  const bool edit = c && m_pi->ContactsEditable();
  m_accept->Enable(edit && (st != pd::ContactState::Accepted || ch.changedSince(*c)));
  m_reject->Enable(edit && (st != pd::ContactState::Rejected || ch.changedSince(*c)));
  m_reset->Enable(edit && st != pd::ContactState::Proposed && !c->gone);
  m_drop->Show(c && c->gone);
  m_drop->Enable(edit && c->gone);
  m_center->Enable(c != nullptr);
  wxBitmap bmp;
  wxString t;
  if (c) {
    const DisplaySettings& s = m_pi->Settings();
    bmp = ThumbBitmap(c->thumb, FromDIP(kThumbPx));
    t << W8(c->name.c_str()) << L" \u00b7 " << W8(pd::ContactKindName(c->kind).c_str()) << L" \u00b7 "
      << W8(pd::ContactStateName(st).c_str()) << "\n";
    if (c->simulated) t << "SIMULATION\n";
    if (st != pd::ContactState::Proposed && ch.changedSince(*c)) t << U8("modifié depuis votre choix") << "\n";
    if (c->gone) t << U8("supprimé dans HydroBridge") << "\n";
    t << toSDMM_PlugIn(1, c->lat) << "  " << toSDMM_PlugIn(2, c->lon) << "\n" << Moment(c->t) << "\n";
    const std::string h = pd::ContactHeightText(*c, s.depthK, s.depthUnit.ToStdString(wxConvUTF8));
    if (!h.empty()) t << U8("Hauteur") << " " << W8(h.c_str()) << "\n";
    if (std::isfinite(c->lengthM)) t << wxString::Format(U8("Longueur %.1f %s"), c->lengthM * s.depthK, s.depthUnit) << "\n";
    if (std::isfinite(c->widthM)) t << wxString::Format(U8("Largeur %.1f %s"), c->widthM * s.depthK, s.depthUnit) << "\n";
    if (c->outline.size() >= 3)  // contour (T19e, suite) : dessiné sur la carte à partir de 1:5 000
      t << wxString::Format(U8("Contour de %d sommets (carte à partir de 1:5 000)"), (int)c->outline.size()) << "\n";
    if (!c->note.empty()) t << "\n" << W8(c->note.c_str());
  }
  m_thumb->Show(bmp.IsOk());
  if (bmp.IsOk()) m_thumb->SetBitmap(bmp);
  m_noThumb->Show(c && !bmp.IsOk());
  t.Replace("&", "&&");  // pas de raccourci clavier dans un nom ou une note
  m_text->SetLabel(t);
  m_text->Wrap(std::max(FromDIP(300), GetClientSize().x - FromDIP(kThumbPx) - 30));
  Layout();
}
