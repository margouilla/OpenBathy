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
// Auteur, licence, instrument, méthode, accord de partage et remarque d'un ou de plusieurs levés ; rien n'est envoyé.
// Plusieurs levés : seuls les champs touchés sont changés.
#pragma once
#include <wx/wx.h>

#include <cstdint>
#include <vector>

#include "core/BathyDb.h"

class BathyView_pi;

class SurveyCardDialog : public wxDialog {
 public:
  SurveyCardDialog(wxWindow* parent, BathyView_pi* pi, const std::vector<pd::DbSource>& sources);

 private:
  void RefreshLicence();  // champ du texte libre montré avec « Autre… » seulement
  void OnSave();

  BathyView_pi* m_pi;
  std::vector<pd::DbSource> m_src;
  pd::SurveyCard m_first;  // valeurs communes montrées à l'ouverture
  bool m_sameAuthor = true, m_sameLicence = true, m_sameInstrument = true, m_sameMethod = true, m_sameSharing = true,
       m_sameRemark = true;
  // champs touchés par l'utilisateur
  bool m_author = false, m_licence = false, m_instrument = false, m_method = false, m_remark = false;
  wxTextCtrl *m_cAuthor = nullptr, *m_cLicText = nullptr, *m_cInstrument = nullptr, *m_cRemark = nullptr;
  wxStaticText* m_lLicText = nullptr;
  wxChoice *m_cLicence = nullptr, *m_cMethod = nullptr;
  wxRadioButton *m_keep = nullptr, *m_none = nullptr, *m_no = nullptr, *m_yes = nullptr;
};
