// OpenBathy - BathyView : essai de l'essai bathyview_symbols (T15)
// Copyright (C) 2026 Marcaurelio Franzetti
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Petite bibliothèque qui reproduit les défauts de PersonalDepth beta.15 sous macOS : wxWidgets en mode débogage
// (wxTheAssertHandler, wxOnAssert), dynamic_cast vers une classe de l'hôte (typeinfo de HostApi121), plus un
// symbole de l'hôte absent de l'API. tools/check_host_symbols.py doit y trouver exactement ces défauts.
#undef wxDEBUG_LEVEL
#define wxDEBUG_LEVEL 1  // comme la CI macOS avant T15 (wxWidgets compilé avec assertions)
#include <wx/wx.h>

#include "ocpn_plugin.h"

// fonction que l'hôte ne déclare dans aucune API (déclarée ici seulement)
DECL_EXP void PdFonctionHorsApi(int n);

extern "C" DECL_EXP int bv_symbols_defaut(int n) {
  wxASSERT_MSG(n >= 0, "n < 0");
  std::unique_ptr<HostApi> api = GetHostApi();
  HostApi121* a = dynamic_cast<HostApi121*>(api.get());
  PdFonctionHorsApi(n);
  return a ? 1 : 0;
}
