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

// Fenêtre « Contacts » (non modale, T19e, A-VALIDER Q69 k) : liste des contacts du sonar latéral de la base, fiche du
// contact choisi (vignette, position, note, état) ; valider, rejeter, remettre à proposé, centrer la carte ; retirer
// un contact supprimé dans HydroBridge. Nom, type et note se changent dans HydroBridge.
#pragma once
#include <wx/listctrl.h>
#include <wx/statbmp.h>
#include <wx/wx.h>

#include <string>
#include <vector>

class BathyView_pi;

class ContactDialog : public wxDialog {
 public:
  ContactDialog(wxWindow* parent, BathyView_pi* pi);
  void RefreshAll();  // contacts ou choix changés ; sélection gardée

 private:
  void RefreshCard();
  std::string Selected() const;
  void ExportAccepted();  // contacts validés en GPX ou GeoJSON (T19h, A-VALIDER Q71 l)

  BathyView_pi* m_pi;
  wxListCtrl* m_list = nullptr;
  wxStaticBitmap* m_thumb = nullptr;
  wxStaticText *m_noThumb = nullptr, *m_text = nullptr, *m_status = nullptr;
  wxButton *m_accept = nullptr, *m_reject = nullptr, *m_reset = nullptr, *m_center = nullptr, *m_drop = nullptr, *m_export = nullptr;
  std::vector<std::string> m_uuids;  // lignes de la liste
  bool m_filling = false;
};
