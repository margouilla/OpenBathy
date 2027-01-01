// OpenBathy - BathyView : fenêtre « Fiche du levé » (T25, A-VALIDER Q86)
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
#include "SurveyCardDialog.h"

#include <wx/statline.h>

#include <algorithm>

#include "BathyView_pi.h"
#include "NightWindows.h"
#include "core/Lang.h"
#include "core/LiveGrid.h"
#include "core/SideScan.h"
#include "core/SurveyExport.h"

#define U8(s) wxString::FromUTF8(pd::tr(s))
#define W8(s) wxString::FromUTF8(s)  // données : pas de traduction

namespace {

std::string Text(const wxTextCtrl* t) { return t->GetValue().ToUTF8().data(); }

// Instrument lu dans le fichier ou reçu de HydroBridge : proposé seulement
std::string Hint(const pd::DbSource& d, bool& hydrobridge) {
  const std::string p = "\n" + d.params + "\n", key = "\nsensors=";
  const size_t k = p.find(key);
  hydrobridge = k != std::string::npos;
  if (hydrobridge) {
    std::vector<std::string> v;
    std::string s = p.substr(k + key.size(), p.find('\n', k + key.size()) - k - key.size());
    for (size_t e; (e = s.find('|')) != std::string::npos; s.erase(0, e + 1)) v.push_back(s.substr(0, e));
    v.push_back(s);
    return pd::InstrumentOfSensors(v);
  }
  const std::string b = pd::InstrumentOfFile(d.path);
  if (!b.empty()) return b;
  const wxString low = W8(d.path.c_str()).Lower();  // « .dat » : journal Humminbird ou simple texte
  return low.EndsWith(".dat") && pd::IsSonarLogFile(d.path) ? "Humminbird" : "";
}

}  // namespace

SurveyCardDialog::SurveyCardDialog(wxWindow* parent, BathyView_pi* pi, const std::vector<pd::DbSource>& sources)
    : wxDialog(parent, wxID_ANY,
               sources.size() > 1 ? wxString::Format(U8("BathyView — fiche de %d levés"), (int)sources.size())
                                  : U8("BathyView — fiche du levé")),
      m_pi(pi), m_src(sources) {
  FollowScheme(this);
  const bool several = m_src.size() > 1;
  const pd::DbSource& d = m_src.front();
  m_first = d.card;
  for (const pd::DbSource& s : m_src) {
    const pd::SurveyCard &a = d.card, &b = s.card;
    m_sameAuthor = m_sameAuthor && a.author == b.author;
    m_sameLicence = m_sameLicence && a.licence == b.licence && a.licenceText == b.licenceText;
    m_sameInstrument = m_sameInstrument && a.instrument == b.instrument;
    m_sameMethod = m_sameMethod && a.method == b.method;
    m_sameSharing = m_sameSharing && a.sharing == b.sharing;
    m_sameRemark = m_sameRemark && a.remark == b.remark;
  }
  const wxString differs = U8("(valeurs différentes)");

  auto* col = new wxBoxSizer(wxVERTICAL);
  auto* g = new wxFlexGridSizer(2, 8, 12);
  g->AddGrowableCol(1, 1);
  const auto label = [&](const wxString& t, bool top = false) {
    auto* l = new wxStaticText(this, wxID_ANY, t);
    g->Add(l, 0, top ? wxALIGN_TOP : wxALIGN_CENTER_VERTICAL);
    return l;
  };
  const auto line = [&](const std::string& v, bool same) {
    auto* t = new wxTextCtrl(this, wxID_ANY, same ? W8(v.c_str()) : wxString(), wxDefaultPosition, wxSize(FromDIP(340), -1));
    t->SetMaxLength(300);
    if (!same) t->SetHint(differs);
    return t;
  };

  label(several ? U8("Levés") : U8("Levé"), true);
  if (several) {
    wxString names;
    for (const pd::DbSource& s : m_src)
      names += (names.empty() ? "" : "\n") + W8(s.name.c_str()) + (s.date.empty() ? "" : "  " + W8(s.date.c_str()));
    auto* list = new wxTextCtrl(this, wxID_ANY, names, wxDefaultPosition, wxSize(FromDIP(340), FromDIP(74)),
                                wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
    g->Add(list, 0, wxEXPAND);
  } else {
    auto* id = new wxBoxSizer(wxVERTICAL);
    wxString name = W8(d.name.c_str());
    name.Replace("&", "&&");  // pas un raccourci clavier
    auto* n = new wxStaticText(this, wxID_ANY, name, wxDefaultPosition, wxSize(FromDIP(340), -1),
                               wxST_ELLIPSIZE_MIDDLE | wxST_NO_AUTORESIZE);
    n->SetToolTip(W8(d.name.c_str()));
    n->SetFont(n->GetFont().Bold());
    id->Add(n, 0, wxEXPAND);
    id->Add(new wxStaticText(this, wxID_ANY,
                             wxString::Format(U8("%s, résolution %.2f m"), W8(d.date.c_str()), d.res) + ", " +
                                 W8(pd::DatumName(pd::SurveyOwnDatum(d)).c_str())));
    g->Add(id, 0, wxEXPAND);
  }
  if (std::any_of(m_src.begin(), m_src.end(), [](const pd::DbSource& s) { return pd::IsSimulatedSource(s); })) {
    g->AddSpacer(0);
    auto* sim = new wxStaticText(this, wxID_ANY, " " + U8("SIMULATION") + " ");
    sim->SetBackgroundColour(wxColour(200, 30, 30));
    sim->SetForegroundColour(*wxWHITE);
    g->Add(sim);
  }

  label(U8("Auteur ou organisme"));
  m_cAuthor = line(m_first.author, m_sameAuthor);
  g->Add(m_cAuthor, 0, wxEXPAND);

  label(U8("Licence"));
  m_cLicence = new wxChoice(this, wxID_ANY);
  for (int k = 0; k < pd::kSurveyLicences; ++k) m_cLicence->Append(U8(pd::SurveyLicenceAt(k).label));
  if (!m_sameLicence) m_cLicence->Append(differs);
  m_cLicence->SetSelection(m_sameLicence ? pd::SurveyLicenceIndex(m_first.licence) : pd::kSurveyLicences);
  g->Add(m_cLicence, 0, wxEXPAND);
  m_lLicText = label(U8("Texte de la licence"));
  m_cLicText = line(m_first.licenceText, m_sameLicence);
  m_cLicText->SetToolTip(U8("Écrit dans les fichiers exportés"));
  g->Add(m_cLicText, 0, wxEXPAND);

  label(U8("Instrument"));
  m_cInstrument = line(m_first.instrument, m_sameInstrument);
  g->Add(m_cInstrument, 0, wxEXPAND);
  bool hb = false;
  const std::string hint = several ? std::string() : Hint(d, hb);
  if (!hint.empty() && hint != m_first.instrument) {
    g->AddSpacer(0);
    auto* r = new wxBoxSizer(wxHORIZONTAL);
    wxString t = wxString::Format(hb ? U8("Reçu de HydroBridge : « %s »") : U8("D'après le format du fichier : « %s »"), W8(hint.c_str()));
    t.Replace("&", "&&");
    r->Add(new wxStaticText(this, wxID_ANY, t), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    auto* take = new wxButton(this, wxID_ANY, U8("Reprendre"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    take->Bind(wxEVT_BUTTON, [this, hint](wxCommandEvent&) { m_cInstrument->SetValue(W8(hint.c_str())); });
    r->Add(take, 0, wxALIGN_CENTER_VERTICAL);
    g->Add(r);
  }

  label(U8("Méthode"));
  m_cMethod = new wxChoice(this, wxID_ANY);
  for (int k = 0; k < pd::kSurveyMethods; ++k) m_cMethod->Append(U8(pd::SurveyMethodLabel((pd::SurveyMethod)k)));
  if (!m_sameMethod) m_cMethod->Append(differs);
  m_cMethod->SetSelection(m_sameMethod ? (int)m_first.method : pd::kSurveyMethods);
  g->Add(m_cMethod, 0, wxEXPAND);

  // indication sous l'étiquette : SetHint n'existe pas partout pour un texte de plusieurs lignes
  label(U8("Remarque") + (m_sameRemark ? wxString() : "\n" + differs), true);
  m_cRemark = new wxTextCtrl(this, wxID_ANY, m_sameRemark ? W8(m_first.remark.c_str()) : wxString(), wxDefaultPosition,
                             wxSize(FromDIP(340), FromDIP(60)), wxTE_MULTILINE);
  g->Add(m_cRemark, 0, wxEXPAND);
  col->Add(g, 0, wxEXPAND | wxALL, 12);
  col->Add(new wxStaticLine(this), 0, wxEXPAND | wxLEFT | wxRIGHT, 12);

  auto* s = new wxBoxSizer(wxVERTICAL);
  s->Add(new wxStaticText(this, wxID_ANY, several ? U8("L'auteur accepte que ces levés soient partagés :")
                                                  : U8("L'auteur accepte que ce levé soit partagé :")));
  bool first = true;
  const auto radio = [&](const wxString& t) {
    auto* r = new wxRadioButton(this, wxID_ANY, t, wxDefaultPosition, wxDefaultSize, first ? wxRB_GROUP : 0);
    first = false;
    s->Add(r, 0, wxTOP, 4);
    return r;
  };
  // toujours un bouton choisi : sinon le premier serait coché par un simple passage au clavier
  if (!m_sameSharing) m_keep = radio(U8("Valeurs différentes : ne rien changer"));
  m_none = radio(U8("Non précisé (vaut refus)"));
  m_no = radio(U8("Non"));
  m_yes = radio(U8("Oui"));
  (m_keep ? m_keep
   : m_first.sharing == pd::SurveySharing::Yes ? m_yes
   : m_first.sharing == pd::SurveySharing::No  ? m_no
                                               : m_none)->SetValue(true);
  if (!several && !m_first.sharingDate.empty())
    s->Add(new wxStaticText(this, wxID_ANY,
                            wxString::Format(U8("Noté le %s. L'accord peut être retiré à tout moment."), W8(m_first.sharingDate.c_str()))),
           0, wxTOP, 4);
  auto* note = new wxStaticText(this, wxID_ANY,
                                U8("Rien n'est envoyé : BathyView note seulement ce choix.") + " " +
                                    (several ? U8("Seuls les champs modifiés sont changés.") : U8("Tous les champs sont facultatifs.")));
  note->Wrap(FromDIP(480));
  s->Add(note, 0, wxTOP, 8);
  col->Add(s, 0, wxEXPAND | wxALL, 12);

  auto* br = new wxBoxSizer(wxHORIZONTAL);
  auto* ok = new wxButton(this, wxID_ANY, U8("Enregistrer"));
  ok->SetDefault();
  br->AddStretchSpacer();
  br->Add(ok, 0, wxRIGHT, 6);
  br->Add(new wxButton(this, wxID_CANCEL, U8("Annuler")));
  col->Add(br, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);
  SetSizer(col);
  RefreshLicence();
  CentreOnParent();

  m_cAuthor->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { m_author = true; });
  m_cInstrument->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { m_instrument = true; });
  m_cRemark->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { m_remark = true; });
  m_cLicText->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { m_licence = true; });
  m_cLicence->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
    m_licence = true;
    RefreshLicence();
  });
  m_cMethod->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { m_method = true; });
  ok->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnSave(); });
}

void SurveyCardDialog::RefreshLicence() {
  const bool other = m_cLicence->GetSelection() == pd::kSurveyLicences - 1;
  m_lLicText->Show(other);
  m_cLicText->Show(other);
  GetSizer()->SetSizeHints(this);
  Fit();
}

void SurveyCardDialog::OnSave() {
  pd::SurveyCardChange c;
  c.author = m_author;
  c.to.author = Text(m_cAuthor);
  const int l = m_cLicence->GetSelection(), m = m_cMethod->GetSelection();
  c.licence = m_licence && l >= 0 && l < pd::kSurveyLicences;
  c.to.licence = pd::SurveyLicenceAt(l).code;
  c.to.licenceText = Text(m_cLicText);
  c.instrument = m_instrument;
  c.to.instrument = Text(m_cInstrument);
  c.method = m_method && m >= 0 && m < pd::kSurveyMethods;
  if (c.method) c.to.method = (pd::SurveyMethod)m;
  c.remark = m_remark;
  c.to.remark = Text(m_cRemark);
  c.sharing = !m_keep || !m_keep->GetValue();
  c.to.sharing = m_yes->GetValue()  ? pd::SurveySharing::Yes
                 : m_no->GetValue() ? pd::SurveySharing::No
                                    : pd::SurveySharing::NotStated;
  if (m_src.size() > 1) {
    // champ aux valeurs différentes, touché puis laissé vide : effacé partout seulement si c'est voulu
    wxString gone;
    const auto cleared = [&](bool touched, bool same, const std::string& v, const wxString& name) {
      if (touched && !same && v.empty()) gone += "\n- " + name;
    };
    cleared(m_author, m_sameAuthor, c.to.author, U8("Auteur ou organisme"));
    cleared(m_instrument, m_sameInstrument, c.to.instrument, U8("Instrument"));
    cleared(m_remark, m_sameRemark, c.to.remark, U8("Remarque"));
    if (!gone.empty() && wxMessageBox(wxString::Format(U8("Effacer ces champs pour les %d levés ?"), (int)m_src.size()) + gone,
                                      "BathyView", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this) != wxYES)
      return;
    const bool asks = c.sharing && c.to.sharing == pd::SurveySharing::Yes &&
                      !(m_sameSharing && m_first.sharing == pd::SurveySharing::Yes);
    if (asks) {
      wxString names;
      for (size_t k = 0; k < m_src.size() && k < 20; ++k) names += "\n- " + W8(m_src[k].name.c_str());
      if (m_src.size() > 20) names += "\n" + wxString::Format(U8("… et %d autre(s)"), (int)m_src.size() - 20);
      if (wxMessageBox(wxString::Format(U8("Noter que l'auteur accepte le partage de ces %d levés ?"), (int)m_src.size()) + "\n" +
                           names + "\n\n" + U8("Rien n'est envoyé. L'accord peut être retiré à tout moment."),
                       "BathyView", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this) != wxYES)
        return;
    }
  }
  std::vector<int64_t> ids;
  for (const pd::DbSource& d : m_src) ids.push_back(d.id);
  if (!m_pi->DbSetCards(ids, c)) {  // la saisie reste à l'écran
    wxMessageBox(U8("Une opération de la base est en cours : la fiche n'est pas encore enregistrée. Réessayer quand elle sera finie."),
                 "BathyView", wxOK | wxICON_INFORMATION, this);
    return;
  }
  EndModal(wxID_OK);
}
