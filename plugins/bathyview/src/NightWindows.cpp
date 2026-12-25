// OpenBathy - BathyView : fenêtres au crépuscule et la nuit (A-VALIDER Q76 f et g)
// Copyright (C) 2026 Marcaurelio Franzetti
// SPDX-License-Identifier: GPL-2.0-or-later
#include "NightWindows.h"

#include <wx/wx.h>
#include <wx/grid.h>
#include <wx/hyperlink.h>
#include <wx/listctrl.h>
#include <wx/weakref.h>

#include <list>
#include <vector>

#include "core/ColorRamp.h"
#include "core/NightColors.h"
#include "ocpn_plugin.h"

namespace {
uint32_t FromWx(const wxColour& c) { return pd::RGBA(c.Red(), c.Green(), c.Blue()); }
wxColour ToWx(uint32_t c) { return wxColour(pd::R_(c), pd::G_(c), pd::B_(c)); }

struct Colours {  // couleurs de jour données par la fenêtre
  wxColour tone, back;
};
struct Known {
  wxWeakRef<wxWindow> window;  // nul une fois la fenêtre détruite
  Colours c;
};
std::list<Known>& AllKnown() {
  static std::list<Known> l;
  return l;
}
Colours& ColoursOf(wxWindow* w) {
  AllKnown().remove_if([](const Known& k) { return !k.window; });
  for (Known& k : AllKnown())
    if (k.window.get() == w) return k.c;
  AllKnown().push_back({w, {}});
  return AllKnown().back().c;
}
Colours FindColours(const wxWindow* w) {
  for (const Known& k : AllKnown())
    if (k.window.get() == w) return k.c;
  return {};
}

// Fond réellement vu : celui du premier parent dont la couleur a été choisie
wxColour BackOf(const wxWindow* w) {
  for (const wxWindow* p = w; p; p = p->IsTopLevel() ? nullptr : p->GetParent())
    if (p->UseBackgroundColour()) return p->GetBackgroundColour();
  return w->GetBackgroundColour();
}

struct GridColours {
  wxWeakRef<wxGrid> grid;
  wxColour back, text, labelBack, labelText, line;
};
struct LinkColours {
  wxWeakRef<wxHyperlinkCtrl> link;
  wxColour normal, visited, hover;
};
struct Followed {
  wxWeakRef<wxDialog> dialog;  // nul une fois la fenêtre détruite
  std::function<void()> changed;
  bool dimmed = false;                                  // DimeWindow appliquée
  pd::DisplayScheme last = pd::DisplayScheme::Day;      // mode des couleurs en place
  std::vector<GridColours> grids;  // couleurs d'origine, remises le jour
  std::vector<LinkColours> links;
};
std::list<Followed>& All() {
  static std::list<Followed> l;
  return l;
}

// OpenCPN laisse les fenêtres telles quelles (mêmes conditions que son DimeControl)
bool HostKeepsWindows() {
#ifdef __WXOSX__
  return true;
#else
  return wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW).Red() < 128;
#endif
}

void Remember(wxWindow* w, Followed& f) {
  if (auto* g = dynamic_cast<wxGrid*>(w))
    f.grids.push_back({g, g->GetDefaultCellBackgroundColour(), g->GetDefaultCellTextColour(),
                       g->GetLabelBackgroundColour(), g->GetLabelTextColour(), g->GetGridLineColour()});
  if (auto* h = dynamic_cast<wxHyperlinkCtrl*>(w))
    f.links.push_back({h, h->GetNormalColour(), h->GetVisitedColour(), h->GetHoverColour()});
  for (wxWindow* c : w->GetChildren()) Remember(c, f);
}

void Tint(wxWindow* w, bool dimmed) {  // textes de la fenêtre et de ce qu'elle contient
  const Colours own = FindColours(w);
  if (own.back.IsOk()) w->SetBackgroundColour(CellBack(own.back));
  if (own.tone.IsOk()) w->SetForegroundColour(ToneOn(own.tone, w));
  else if (dimmed) w->SetForegroundColour(ToneOn(wxColour(180, 180, 180), w));
  if (dimmed && !own.back.IsOk()) {
    if (auto* g = dynamic_cast<wxGrid*>(w)) {
      g->SetDefaultCellTextColour(ToWx(pd::ReadableOn(pd::RGBA(180, 180, 180), FromWx(g->GetDefaultCellBackgroundColour()))));
      g->SetLabelTextColour(ToWx(pd::ReadableOn(pd::RGBA(180, 180, 180), FromWx(g->GetLabelBackgroundColour()))));
    }
    if (auto* h = dynamic_cast<wxHyperlinkCtrl*>(w)) {
      const wxColour c = ToneOn(wxColour(120, 170, 230), w);
      h->SetNormalColour(c);
      h->SetVisitedColour(c);
      h->SetHoverColour(c);
    }
  }
  for (wxWindow* c : w->GetChildren())
    if (!c->IsTopLevel()) Tint(c, dimmed);
}

void Restore(wxWindow* w) {  // couleurs du système
  w->SetBackgroundColour(wxNullColour);
  w->SetForegroundColour(wxNullColour);
  for (wxWindow* c : w->GetChildren())
    if (!c->IsTopLevel()) Restore(c);
}

void Apply(Followed& f) {
  const bool dim = pd::DarkScheme() && !HostKeepsWindows();
  if (!dim && !f.dimmed) {  // seules les couleurs propres de la fenêtre changent
    Tint(f.dialog, false);
  } else if (dim) {
    if (!f.dimmed) {
      f.grids.clear();
      f.links.clear();
      Remember(f.dialog, f);
    }
    f.dimmed = true;
    DimeWindow(f.dialog);
    Tint(f.dialog, true);
  } else {
    f.dimmed = false;
    Restore(f.dialog);
    for (const GridColours& g : f.grids)
      if (g.grid) {
        g.grid->SetDefaultCellBackgroundColour(g.back);
        g.grid->SetDefaultCellTextColour(g.text);
        g.grid->SetLabelBackgroundColour(g.labelBack);
        g.grid->SetLabelTextColour(g.labelText);
        g.grid->SetGridLineColour(g.line);
      }
    for (const LinkColours& h : f.links)
      if (h.link) {
        h.link->SetNormalColour(h.normal);
        h.link->SetVisitedColour(h.visited);
        h.link->SetHoverColour(h.hover);
      }
    Tint(f.dialog, false);
  }
  f.last = pd::CurrentScheme();
  if (f.changed) f.changed();
  f.dialog->Refresh();
}
}  // namespace

void FollowScheme(wxDialog* d, std::function<void()> changed) {
  All().remove_if([](const Followed& f) { return !f.dialog; });
  All().emplace_back();
  All().back().dialog = d;
  All().back().changed = std::move(changed);
  d->Bind(wxEVT_SHOW, [d](wxShowEvent& e) {
    e.Skip();
    if (!e.IsShown() || e.GetEventObject() != d) return;
    for (Followed& f : All())
      if (f.dialog.get() == d && (pd::DarkScheme() || f.last != pd::CurrentScheme())) {
        Apply(f);
        break;
      }
  });
}

void RefreshWindowsScheme() {
  for (Followed& f : All())
    if (f.dialog && f.dialog->IsShown()) Apply(f);  // les autres : à leur prochaine ouverture
}

void SetTone(wxWindow* w, const wxColour& day) {
  ColoursOf(w).tone = day;
  w->SetForegroundColour(ToneOn(day, w));
}

void SetBack(wxWindow* w, const wxColour& day) {
  ColoursOf(w).back = day;
  w->SetBackgroundColour(CellBack(day));
}

wxColour ToneOn(const wxColour& day, const wxWindow* w) {
  if (!pd::DarkScheme()) return day;
  return ToWx(pd::ReadableOn(FromWx(day), FromWx(BackOf(w))));
}

wxColour CellBack(const wxColour& day) { return ToWx(pd::DimLayer(FromWx(day))); }
wxColour CellText(const wxColour& day, const wxColour& back) {
  return pd::DarkScheme() ? ToWx(pd::ReadableOn(pd::RGBA(180, 180, 180), FromWx(back))) : day;
}

wxColour ChartBack() {
  switch (pd::CurrentScheme()) {
    case pd::DisplayScheme::Dusk: return wxColour(45, 45, 45);
    case pd::DisplayScheme::Night: return wxColour(20, 20, 20);
    default: return *wxWHITE;
  }
}
wxColour ChartInk(const wxColour& day) {
  return pd::DarkScheme() ? ToWx(pd::ReadableOn(pd::LightText(), FromWx(ChartBack()))) : day;
}
wxColour ChartGrid(const wxColour& day) { return ToWx(pd::DarkScheme() ? pd::DimLayer(FromWx(day)) : FromWx(day)); }
wxColour ChartLine(const wxColour& day) {
  return pd::DarkScheme() ? ToWx(pd::ReadableOn(pd::DimLine(FromWx(day)), FromWx(ChartBack()))) : day;
}
