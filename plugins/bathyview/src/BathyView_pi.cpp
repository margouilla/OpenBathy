// BathyView_pi - personal bathymetry plugin for OpenCPN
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

#include "core/NewZealand.h"
#include "core/Lang.h"
#include "core/LiveCursor.h"
#include "core/NightColors.h"
#include "core/WaterLevel.h"
#include "GaugeManager.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/c2/SeabedColors.h"
#include "bathycore/c2/SessionFetch.h"
#include "bathycore/util/Uuid.h"
#include "BathyView_pi.h"

#include <wx/dir.h>
#include <wx/file.h>
#include <wx/fileconf.h>
#include <wx/filename.h>
#include <wx/numformatter.h>
#include <wx/time.h>
#include <wx/tokenzr.h>

#include <sstream>
#include <wx/utils.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <set>
#include <cstdio>
#include <ctime>

#include "BathyDialog.h"
#include "NightWindows.h"
#include "ImportDialog.h"
#include "DataDialog.h"
#include "ContactDialog.h"
#include "SoundingEditDialog.h"
#include "core/SoundingEdits.h"
#include "TideChart.h"
#include "BathyRenderer.h"
#include "core/WebMerc.h"
#include "core/Soundings.h"
#include "core/SurveyShape.h"
#include "core/Triangulate.h"
#include "core/GeoGrid.h"
#include "core/Imagery.h"
#include "bathycore/geo/RasterTiles.h"
#include "core/SideScan.h"
#include "core/TideUnits.h"
#include "core/StationTide.h"
#include "core/FileImport.h"

#define U8(s) wxString::FromUTF8(pd::tr(s))
#define W8(s) wxString::FromUTF8(s)  // données : pas de traduction

// libellé de tâche traduit avec un nombre (« Retrait de %d source(s) »…)
static std::string JobLabel(const char* fmt, size_t n) {
  return wxString::Format(U8(fmt), (int)n).ToStdString(wxConvUTF8);
}

// Capteurs des sondes de HydroBridge, gardés avec la source : instrument proposé dans la fiche du levé (T25)
static std::string SensorsParam(const std::vector<std::string>& sensors) {
  std::string s;
  for (std::string n : sensors) {
    for (char& c : n)
      if ((unsigned char)c < 0x20 || c == '|') c = ' ';
    if (!n.empty()) s += (s.empty() ? "" : "|") + n;
  }
  return s.empty() ? s : "sensors=" + s + "\n";
}

using namespace pd;

// Seul accès aux hauteurs des stations d'OpenCPN (voir core/StationTide.h)
static auto OpenCpnStation(HostApi121* a, int station, time_t firstTime) {
  return MakeStationTide([a, station](long long t, float& h) { return a->GetTideHeight(station, (time_t)t, &h); },
                         (long long)firstTime);
}

extern "C" DECL_EXP opencpn_plugin* create_pi(void* ppimgr) {
  return new BathyView_pi(ppimgr);
}
extern "C" DECL_EXP void destroy_pi(opencpn_plugin* p) { delete p; }

class BathyView_pi::Ticker : public wxTimer {
 public:
  explicit Ticker(BathyView_pi* pi) : m_pi(pi) {}
  void Notify() override { m_pi->OnTick(); }
 private:
  BathyView_pi* m_pi;
};

// Redessin différé pour l'étiquette du curseur (au plus ~25 par seconde)
class BathyView_pi::CursorRefresh : public wxTimer {
 public:
  void Notify() override { RequestRefresh(GetOCPNCanvasWindow()); }
};

static wxBitmap MakeIcon() {  // petite rampe bleue, sans fichier image
  wxImage img(32, 32);
  for (int y = 0; y < 32; ++y)
    for (int x = 0; x < 32; ++x) {
      double d = (x + y) / 62.0;
      bool dot = ((x / 6 + y / 6) % 2 == 0) && x % 6 == 3 && y % 6 == 3;
      img.SetRGB(x, y, dot ? 10 : (int)(190 - 180 * d), dot ? 20 : (int)(235 - 185 * d),
                 dot ? 50 : (int)(255 - 125 * d));
    }
  return wxBitmap(img);
}

BathyView_pi::BathyView_pi(void* ppimgr)
    : opencpn_plugin_118(ppimgr), m_icon(MakeIcon()) {}

BathyView_pi::~BathyView_pi() = default;

wxString BathyView_pi::GetShortDescription() {
  return U8("Bathymétrie personnelle dynamique (nuages XYZ, grilles, TIN)");
}

wxString BathyView_pi::GetLongDescription() {
  return U8("Affiche de volumineux levés bathymétriques personnels (XYZ, ESRI ASCII, "
            "LandXML TIN, GeoTIFF, BAG avec GDAL) sous forme de surface colorée ombrée "
            "et de sondes chiffrées exactes. Palette, seuils de profondeur, zone "
            "dangereuse et ombrage se modifient instantanément, sans régénérer les "
            "données — à la manière du module PBG de TimeZero.");
}

int BathyView_pi::Init() {
  m_renderer = std::make_unique<BathyRenderer>();
  m_imgRenderer = std::make_unique<BathyRenderer>();
  // OpenCPN n'annonce le mode qu'à son démarrage et aux changements : lu ici si le plugin est activé ensuite
  SetColorScheme(GetAppColorScheme());
  LoadConfig();
  UpdateLanguage();  // langue de l'interface d'OpenCPN
  UpdateUnits();  // unités d'affichage d'OpenCPN (m / ft)
  if (m_set.vrefFranceDir.empty()) m_set.vrefFranceDir = DefaultReferenceDir().ToUTF8().data();
  if (m_set.paletteDir.empty()) m_set.paletteDir = DefaultPaletteDir().ToUTF8().data();
  WriteBuiltinPalettes(false);  // dossier de palettes unique : intégrées comprises
  DbOpen();

  wxString svg = GetPluginDataDir("BathyView_pi") + wxFileName::GetPathSeparator() +
                 "data" + wxFileName::GetPathSeparator() + "bathyview.svg";
  if (wxFileExists(svg))
    m_toolId = InsertPlugInToolSVG("BathyView", svg, svg, svg, wxITEM_CHECK,
                                   U8("Bathymétrie personnelle"), "", nullptr, -1, 0, this);
  else
    m_toolId = InsertPlugInTool("BathyView", &m_icon, &m_icon, wxITEM_CHECK,
                                U8("Bathymétrie personnelle"), "", nullptr, -1, 0, this);

  SetToolbarItemState(m_toolId, m_set.toolbarMode == 1 && m_set.shown);
  // menu contextuel de la carte : accès au panneau, utile quand l'icône
  // bascule l'affichage
  m_ctxMenuId = AddCanvasContextMenuItem(new wxMenuItem(nullptr, wxID_ANY, U8("BathyView…")), this);
  UpdateCursorMenu(false);  // curseur de l'échogramme de HydroBridge (T16), visible quand le direct est connecté
  UpdateContactsMenu(false);

  m_timer = std::make_unique<Ticker>(this);
  m_timer->Start(250);
  m_cursorRefresh = std::make_unique<CursorRefresh>();
  // direct de HydroBridge : identifiant anonyme de l'installation tiré une fois (jamais le nom de la machine)
  if (m_set.liveClientId.empty()) {
    m_set.liveClientId = bathycore::util::Uuid::Random().str();
    SaveConfig();
  }
  ApplyLiveSettings();

  return WANTS_OVERLAY_CALLBACK | WANTS_OPENGL_OVERLAY_CALLBACK | WANTS_CURSOR_LATLON |
         WANTS_TOOLBAR_CALLBACK | INSTALLS_TOOLBAR_TOOL | WANTS_CONFIG | WANTS_PREFERENCES |
         WANTS_MOUSE_EVENTS | WANTS_KEYBOARD_EVENTS | INSTALLS_CONTEXTMENU_ITEMS;
}

bool BathyView_pi::DeInit() {
  SaveConfig();
  if (m_live) m_live->stop();  // fil du client arrêté avant le déchargement du plugin (≤ 2 s)
  m_live.reset();
  if (m_ctxMenuId >= 0) RemoveCanvasContextMenuItem(m_ctxMenuId);
  if (m_ctxCursorId >= 0) RemoveCanvasContextMenuItem(m_ctxCursorId);
  if (m_ctxHbContactId >= 0) RemoveCanvasContextMenuItem(m_ctxHbContactId);
  if (m_ctxContactsId >= 0) RemoveCanvasContextMenuItem(m_ctxContactsId);
  if (m_timer) m_timer->Stop();
  m_timer.reset();
  if (m_cursorRefresh) m_cursorRefresh->Stop();
  m_cursorRefresh.reset();
  StopFes();
  if (m_gauges) m_gauges->Stop();
  m_gauges.reset();
  m_dbCancel = true;
  if (m_dbThread.joinable()) m_dbThread.join();
  StopRejected();
  ResetView(m_vd, m_renderer.get());
  ResetView(m_vi, m_imgRenderer.get());
  // Fenêtres supprimées tout de suite : Destroy() les laisse à wxWidgets, qui
  // les supprime plus tard, quand OpenCPN a déjà déchargé le plugin (mise à
  // jour, désinstallation) -> appel de code disparu et plantage.
  m_events.reset();
  if (m_chart) { m_chart->Hide(); delete m_chart; m_chart = nullptr; }
  if (m_contactDlg) { m_contactDlg->Hide(); delete m_contactDlg; m_contactDlg = nullptr; }
  if (m_dlg) { m_dlg->Hide(); delete m_dlg; m_dlg = nullptr; }
  for (auto& l : m_layers) l->cancel();
  m_layers.clear();  // attend la fin des threads de chargement
  m_renderer.reset();
  m_imgRenderer.reset();
  return true;
}

// Mode jour, crépuscule ou nuit d'OpenCPN : affichage seulement (A-VALIDER Q76)
void BathyView_pi::SetColorScheme(PI_ColorScheme cs) {
  // OpenCPN transmet aussi ses modes « contraste élevé », absents de l'API : 4 (jour) et 5 (nuit) dans 5.14
  constexpr int kNightHighContrast = 5;
  const int v = static_cast<int>(cs);
  const pd::DisplayScheme s = v == PI_GLOBAL_COLOR_SCHEME_DUSK ? pd::DisplayScheme::Dusk
                              : v == PI_GLOBAL_COLOR_SCHEME_NIGHT || v == kNightHighContrast
                                  ? pd::DisplayScheme::Night
                                  : pd::DisplayScheme::Day;  // et « RGB »
  if (s == pd::CurrentScheme()) return;
  pd::SetCurrentScheme(s);
  RefreshWindowsScheme();
  RequestRefresh(GetOCPNCanvasWindow());
}

// ------------------------------------------------------------- interface
// Icône de la barre d'outils : ouvre / ferme le panneau, ou (réglage) affiche
// / masque tout le plugin ; le panneau reste accessible par le menu du clic
// droit sur la carte, la roue du bandeau et Options › Plugins › Préférences
void BathyView_pi::OnToolbarToolCallback(int) {
  if (m_set.toolbarMode == 1) {
    SetShown(!m_set.shown);
    return;
  }
  if (!m_dlg) m_dlg = new BathyDialog(GetOCPNCanvasWindow(), this);
  bool show = !m_dlg->IsShown();
  m_dlg->Show(show);
  if (show) m_dlg->Raise();
  SetToolbarItemState(m_toolId, show);
}

void BathyView_pi::ShowPanel(int tab) {
  if (!m_dlg) m_dlg = new BathyDialog(GetOCPNCanvasWindow(), this);
  if (tab >= 0) m_dlg->SelectTab(tab);
  m_dlg->Show();
  m_dlg->Raise();
  if (m_set.toolbarMode == 0) SetToolbarItemState(m_toolId, true);
}

void BathyView_pi::ShowPreferencesDialog(wxWindow*) { ShowPanel(); }

void BathyView_pi::OnContextMenuItemCallback(int id) {
  if (id == m_ctxMenuId) ShowPanel();
  if (id == m_ctxContactsId) ShowContacts(ContactNear(m_curLat, m_curLon));
  if (id == m_ctxHbContactId) AskContactAt(m_curLat, m_curLon);
  if (id == m_ctxCursorId) AskCursorAt(m_curLat, m_curLon);  // position du clic droit (dernière du curseur)
}

void BathyView_pi::SetShown(bool on) {
  m_set.shown = on;
  if (m_set.toolbarMode == 1) SetToolbarItemState(m_toolId, on);
  if (!on) {
    m_renderer->HideBanner();
    m_imgRenderer->HideBanner();
  }
  UpdateDbView();
  SaveConfig();
  RequestRefresh(GetOCPNCanvasWindow());
}

void BathyView_pi::ToolbarModeChanged() {
  // icône enfoncée : panneau ouvert (mode 0) ou plugin affiché (mode 1)
  if (m_set.toolbarMode == 1) SetToolbarItemState(m_toolId, m_set.shown);
  else {
    if (!m_set.shown) SetShown(true);  // plus de bascule : ne pas laisser le plugin masqué
    SetToolbarItemState(m_toolId, m_dlg && m_dlg->IsShown());
  }
  SaveConfig();
}

void BathyView_pi::OnDialogClose() {
  if (m_set.toolbarMode == 0) SetToolbarItemState(m_toolId, false);
  SaveConfig();
}

void BathyView_pi::AddLayer(const LayerParams& p) {
  auto l = std::make_shared<BathyLayer>(p);
  l->startLoad();
  m_layers.push_back(l);
  m_lastState.push_back(-1);
  SaveConfig();
}

void BathyView_pi::RemoveLayer(size_t i) {
  if (i >= m_layers.size()) return;
  m_layers[i]->cancel();
  m_layers.erase(m_layers.begin() + i);
  m_lastState.erase(m_lastState.begin() + i);
  m_renderer->Invalidate();
  ColorsChanged();
}

void BathyView_pi::ZoomToLayer(size_t i) {
  if (i >= m_layers.size() || m_layers[i]->state() != BathyLayer::Ready) return;
  const PointCloud& c = m_layers[i]->cloud;
  double lat = 0.5 * (c.latMin + c.latMax), lon = 0.5 * (c.lonMin + c.lonMax);
  double wm = (c.lonMax - c.lonMin) * 111320.0 * std::cos(lat * M_PI / 180.0);
  double hm = (c.latMax - c.latMin) * 110540.0;
  wxWindow* cv = GetOCPNCanvasWindow();
  wxSize sz = cv ? cv->GetClientSize() : wxSize(1000, 800);
  double ppm = 0.9 * std::min(sz.x / std::max(wm, 1.0), sz.y / std::max(hm, 1.0));
  JumpToPosition(lat, lon, ppm);
}

void BathyView_pi::ColorsChanged() {
  ++m_set.version;  // la LUT et les tuiles visibles seront recolorées au prochain rendu
  SaveConfig();
  if (!m_set.bathyShow) UpdateDbView();
  RequestRefresh(GetOCPNCanvasWindow());
}

void BathyView_pi::InterpDisplayChanged() {
  ++m_dbEpoch;  // vue de la base reconstruite (zones interpolées omises ou non)
  ColorsChanged();
}

void BathyView_pi::ExaggerationChanged() {
  wxBusyCursor busy;
  for (auto& l : DrawLayers())
    if (l->state() == BathyLayer::Ready) {
      l->params.exaggeration = m_set.exaggeration;
      l->params.shadeSmooth = m_set.shadeSmooth;
      l->grid.shadeSmooth = m_set.shadeSmooth;
      l->grid.computeHillshade(m_set.exaggeration);
    }
  m_renderer->Invalidate();  // l'ombrage est stocké dans les textures lissées
  ColorsChanged();
}

void BathyView_pi::ViewChanged() {
  SaveConfig();
  if (!m_set.bathyShow) UpdateDbView();  // isobathes / sondes sans les couleurs : vue à charger ou libérer
  RequestRefresh(GetOCPNCanvasWindow());
}

// Unités choisies dans Options › Affichage › Unités d'OpenCPN. Les brasses ne
// sont pas gérées : une profondeur en brasses est affichée en pieds.
bool BathyView_pi::UpdateUnits() {
  const double kd = toUsrDepth_Plugin(1.0), kh = toUsrHeight_Plugin(1.0);
  const bool depthFeet = std::fabs(kd - 1.0) > 1e-3, heightFeet = std::fabs(kh - 1.0) > 1e-3;
  const float dK = depthFeet ? 1.f / 0.3048f : 1.f, hK = heightFeet ? 1.f / 0.3048f : 1.f;
  if (dK == m_set.depthK && hK == m_set.heightK) return false;
  m_set.depthK = dK;
  m_set.depthUnit = depthFeet ? "ft" : "m";
  m_set.heightK = hK;
  m_set.heightUnit = heightFeet ? "ft" : "m";
  return true;
}

void BathyView_pi::EncContours(float& shallow, float& safety, float& deep) {
  double sh = 2, sa = 3, de = 6;  // valeurs par défaut d'OpenCPN
  if (wxFileConfig* c = GetOCPNConfigObject()) {
    const wxString old = c->GetPath();
    c->SetPath("/Settings/GlobalState");
    c->Read("S52_MAR_SHALLOW_CONTOUR", &sh, sh);
    c->Read("S52_MAR_SAFETY_CONTOUR", &sa, sa);
    c->Read("S52_MAR_DEEP_CONTOUR", &de, de);
    c->SetPath(old);
  }
  shallow = (float)sh;
  safety = (float)sa;
  deep = (float)de;
}

// Langue choisie dans Options › Utilisateur › Options générales › Langue
// d'OpenCPN : français si la locale commence par « fr », anglais sinon.
// Langue de l'interface d'OpenCPN : français, anglais, russe, ou toute langue
// dont un fichier de traduction BathyView_<code>.po est présent (sinon
// anglais). Fichiers lus : celui livré avec le plugin (data/lang), puis la copie
// de l'utilisateur (dossier lang du dossier utilisateur du plugin), prioritaire.
bool BathyView_pi::UpdateLanguage() {
  const wxString loc = GetLocaleCanonicalName().Lower();
  const wxString code = loc.Left(2);
  if (code == m_langCode && m_lang >= 0) return false;
  m_langCode = code;
  int lang = (loc.empty() || code == "fr") ? pd::kFrench : code == "en" ? pd::kEnglish : pd::kOther;
  pd::ClearTranslations();
  if (lang == pd::kOther) {
    const wxString sep = wxFileName::GetPathSeparator();
    const wxString name = "BathyView_" + code + ".po";
    const wxString files[] = {
        GetPluginDataDir("BathyView_pi") + sep + "data" + sep + "lang" + sep + name,
        wxFileName(DefaultPaletteDir()).GetPath() + sep + "lang" + sep + name};
    std::vector<std::string> paths;
    for (const wxString& f : files)
      if (wxFileExists(f)) paths.push_back(f.ToUTF8().data());
    std::string notes;
    if (!paths.empty() && pd::LoadTranslations(paths, &notes) > 0) {
      if (!notes.empty()) wxLogMessage("BathyView_pi: %s", wxString::FromUTF8(notes.c_str()));
    } else {
      pd::ClearTranslations();
    }
    // russe : table compilée en repli ; autre langue sans fichier : anglais
    lang = code == "ru" ? pd::kRussian : pd::HasTranslations() ? pd::kOther : pd::kEnglish;
  }
  m_lang = lang;
  pd::SetLanguage(lang);
  return true;
}

// Journal des temps (PerfLog=1 dans opencpn.ini, section [PlugIns/BathyView]) :
// une ligne toutes les 3 s d'activité dans le journal d'OpenCPN
void BathyView_pi::PerfLogTick() {
  if (!m_set.perfLog || !m_renderer) return;
  const wxLongLong now = wxGetLocalTimeMillis();
  if (m_perfLast == 0) m_perfLast = now;
  const double span = (now - m_perfLast).ToDouble();
  if (span < 3000) return;
  BathyRenderer::Perf& p = m_renderer->m_perf;
  if (p.frames || m_perfViewsStarted) {
    const double n = std::max(1, p.frames);
    wxLogMessage(
        "BathyView_pi perf: %d images en %.1f s (%.1f/s) ; plugin moy %.1f ms, max %.1f ms ; "
        "fond %.1f ms/image dont envoi de %d tuiles %.0f ms ; isobathes %.1f ms/image ; "
        "sondes et valeurs recalculées %d fois, %.0f ms ; vues : %d lancées, %d arrêtées, %d prêtes "
        "(calcul moy %.0f ms, max %.0f ms) ; niveau visé %d",
        p.frames, span / 1000.0, p.frames * 1000.0 / span, p.totalMs / n, p.maxMs, p.tileMs / n, p.uploads,
        p.uploadMs, p.contourMs / n, p.labelRuns, p.labelMs, m_perfViewsStarted, m_perfViewsCancelled,
        m_perfViewsReady, m_perfViewsReady ? m_perfViewMs / m_perfViewsReady : 0.0, m_perfViewMaxMs,
        m_vd.target);
  }
  p = BathyRenderer::Perf();
  m_perfViewsStarted = m_perfViewsCancelled = m_perfViewsReady = 0;
  m_perfViewMs = m_perfViewMaxMs = 0;
  m_perfLast = now;
}

// délai écoulé (ms) depuis t, sur 64 bits (jamais wxLongLong::ToLong : 32 bits sous Windows, voir pd::ElapsedMs)
static int64_t SinceMs(const wxLongLong& now, const wxLongLong& t) {
  return pd::ElapsedMs(now.GetValue(), t.GetValue());
}

void BathyView_pi::OnTick() {
  PerfLogTick();
  UpdateLive();
  ContactsTick();  // avant les tuiles : courte écriture
  LiveStoreTick();
  LiveImageryTick();
  LiveBottomTick();
  LiveDiagTick();
  // sondes et valeurs décalées pendant le déplacement : nouvelle sélection à l'arrêt
  if (m_renderer && m_renderer->LabelsShifted() && (wxGetLocalTimeMillis() - m_vpMoveTime).ToDouble() > 300) {
    m_renderer->RefreshLabels();
    RequestRefresh(GetOCPNCanvasWindow());
  }
  if (UpdateLanguage()) {  // langue changée : fenêtres reconstruites dans la nouvelle langue
    UpdateCursorMenu(true);
    UpdateContactsMenu(true);
    const bool ctShown = m_contactDlg && m_contactDlg->IsShown();
    if (m_contactDlg) { m_contactDlg->Destroy(); m_contactDlg = nullptr; }
    const bool dlgShown = m_dlg && m_dlg->IsShown(), chartShown = m_chart && m_chart->IsShown();
    wxPoint pos = m_dlg ? m_dlg->GetPosition() : wxDefaultPosition;
    if (m_chart) { m_chart->Destroy(); m_chart = nullptr; }
    if (m_dlg) { m_dlg->Destroy(); m_dlg = nullptr; }
    ++m_set.version;
    m_renderer->Invalidate();
    m_autoKey.clear();  // palette automatique recalculée dès que les données sont prêtes
    UpdateAutoPalette(true);
    UpdateTide(false);
    UpdateCursorText();
    if (dlgShown) {
      m_dlg = new BathyDialog(GetOCPNCanvasWindow(), this);
      m_dlg->Move(pos);
      m_dlg->Show();
    }
    if (chartShown) ShowTideChart();
    if (ctShown) ShowContacts(m_contactSel);
    RequestRefresh(GetOCPNCanvasWindow());
  }
  if (UpdateUnits()) {  // unités changées dans les options d'OpenCPN
    ++m_set.version;
    m_renderer->Invalidate();
    m_autoKey.clear();  // palette automatique recalculée dès que les données sont prêtes
    UpdateAutoPalette(true);
    UpdateTide(false);
    UpdateCursorText();
    if (m_dlg) m_dlg->RefreshUnits();
    if (m_contactDlg) m_contactDlg->RefreshAll();
    RequestRefresh(GetOCPNCanvasWindow());
  }
  bool changed = false, loading = false;
  for (size_t i = 0; i < m_layers.size(); ++i) {
    int st = (int)m_layers[i]->state();
    if (st == BathyLayer::Loading) loading = true;
    if (st != m_lastState[i]) {
      m_lastState[i] = st;
      changed = true;
      if (st == BathyLayer::Ready) {
        ColorsChanged();  // plage de profondeur élargie
        if (m_set.tideMode) UpdateTide(true);
      }
    }
  }
  if (m_dlg && m_dlg->IsShown() && (changed || loading)) m_dlg->RefreshLayers();
  // base : fin d'une opération, puis mise à jour de la vue
  if (m_dbThread.joinable() && !m_dbBusy) {
    FinishDbJob();
  } else if (m_dbBusy && m_dlg && !m_dbJobQuiet) {
    m_dlg->SetDbStatus(DbStatus());
  }
  HbjTick();
  UpdateDbView();
  UpdateAutoPalette(false);
  UpdateImgAuto(false);
  FesTick();
}

void BathyView_pi::FinishDbJob() {
  if (!m_dbThread.joinable()) return;
  m_dbThread.join();
  if (m_liveJob || m_liveImgJob || m_liveBottomJob) m_liveWaitMs = wxGetLocalTimeMillis();  // passage du direct fini
  {
    if (m_contactJob) {  // contacts rangés (T19e) : images inchangées, vue gardée
      const std::shared_ptr<ContactJob> r = m_contactJob;
      m_contactJob.reset();
      m_contactErr.clear();
      if (!r->ok) {  // base illisible ou protégée : nouvel essai dans 30 s, messages gardés
        std::lock_guard<std::mutex> lk(m_dbMx);
        m_contactErr = m_dbErr.empty() ? r->err : m_dbErr;
        m_contactTryMs = wxGetLocalTimeMillis() + 30000;
      }
      if (r->ok) {
        m_contactBase.swap(r->all);
        m_contactHold.erase(m_contactHold.begin(), m_contactHold.begin() + (std::ptrdiff_t)std::min(r->n, m_contactHold.size()));
      } else {
        wxLogMessage("BathyView : contacts : %s", wxString::FromUTF8(m_contactErr.c_str()));
      }
      RebuildContacts();
    } else if (m_dbJobKind == DbKind::Imagery) {
      m_imgSources = m_imgSourcesNew;
      ++m_imgEpoch;
    } else {
      m_dbSources = m_dbSourcesNew;
      m_dbCells = m_dbCellsNew;
      m_dbCellDeg = m_dbCellDegNew;
      ++m_dbEpoch;
    }
    {
      std::lock_guard<std::mutex> lk(m_dbMx);
      // mise en grille du direct : message seulement en cas d'erreur (état dans l'onglet Direct)
      if (!m_dbJobQuiet || !m_dbErr.empty())
        m_dbLast = m_dbErr.empty() ? m_dbTitle + U8(" : terminé").ToStdString(wxConvUTF8)
                                   : m_dbTitle + " : " + m_dbErr;
    }
    if (m_liveImgJob && m_liveImgJob->done) {  // imagerie du direct rangée (T14e)
      const std::shared_ptr<LiveImgJobResult> r = m_liveImgJob;
      m_liveImgJob.reset();
      for (auto& S : m_liveImg) {
        if (S.session != r->session || S.product != r->product) continue;
        if (r->ok && r->convert) {
          S.meta.path.clear();  // source normale : plus « du direct »
          S.meta.group = kHbjGroup;
        } else if (r->ok) {
          if (r->meta.id) S.meta = r->meta;
          S.stored += r->tiles.size();
          S.replaceId = 0;
          S.error.clear();
        } else {
          for (auto& kv : r->tiles) S.pending.emplace(kv.first, std::move(kv.second));  // reçues depuis : gardées
          S.error = r->err;
          wxLogMessage("BathyView : direct, imagerie : %s", wxString::FromUTF8(r->err.c_str()));
        }
      }
    }
    if (m_liveBottomJob && m_liveBottomJob->done) {  // couche d'attributs de fond du direct rangée (T14f)
      const std::shared_ptr<LiveBottomJob> r = m_liveBottomJob;
      m_liveBottomJob.reset();
      for (auto& B : m_liveBottom) {
        if (B.layer.session != r->session || B.layer.stream != r->stream || (int)B.layer.attr != r->attr) continue;
        if (r->ok && r->convert) {
          B.converted = true;
        } else if (r->ok) {
          B.sourceId = r->id;
          B.stored = r->samples;
          B.error.clear();
        } else {
          B.error = r->err;
          wxLogMessage("BathyView : direct, attributs de fond : %s", wxString::FromUTF8(r->err.c_str()));
        }
      }
    }
    if (m_liveJob && m_liveJob->done) {  // résultat de la mise en grille du direct
      const LiveJobResult r = *m_liveJob;
      m_liveJob.reset();
      if (LiveSessionState* L = LiveSessionOf(r.session)) {
        if (r.ok) {
          if (r.meta.id) L->meta = r.meta;
          L->gridded = r.gridded;  // sondes de la session dans la grille
          L->error.clear();
          L->lastPassMs = wxGetLocalTimeMillis();
          if (r.skipped) {
            wxLogMessage("BathyView : direct, %lld cases hors de la surface de référence", r.skipped);
            if (!L->meta.id)  // rien de rangé : levé hors de la couverture du zéro des cartes
              L->error = pd::tr("Aucune sonde importée : levé hors de la couverture de la référence verticale");
          }
        } else {
          L->dirty = true;  // cases rendues à l'accumulateur : réécrites au passage suivant
          L->error = r.err;
          L->lastPassMs = wxGetLocalTimeMillis();
          wxLogMessage("BathyView : direct, mise en grille : %s", wxString::FromUTF8(r.err.c_str()));
        }
      }
      if (m_dlg) m_dlg->RefreshLive();
    }
    m_dbJobQuiet = false;
    if (m_exportJob) {  // bilan montré hors de la minuterie ; arrêt demandé : la ligne d'état suffit
      const std::shared_ptr<ExportJob> r = m_exportJob;
      m_exportJob.reset();
      {
        std::lock_guard<std::mutex> lk(m_dbMx);
        r->err = m_dbErr;
      }
      if (r->ok || !m_dbCancel || r->written()) m_events->CallAfter([this, r]() { ShowExportResult(*r); });
    }
    bool estAny = false;
    {  // décalage sonde / antenne estimé : affiché dans les réglages
      std::lock_guard<std::mutex> lk(m_dbMx);
      bool& any = estAny;
      if (m_estTracks.set) {
        m_set.importAntEstOk = m_estTracks.ok;
        m_set.importAntEstFwd = (float)m_estTracks.fwd;
        m_set.importAntEstStbd = (float)m_estTracks.stbd;
        m_estTracks = LeverEstimate();
        any = true;
      }
      if (m_estSonar.set) {
        m_set.imgSonarOffsetEstOk = m_estSonar.ok;
        m_set.imgSonarOffsetEstFwd = m_estSonar.fwd;
        m_set.imgSonarOffsetEstStbd = m_estSonar.stbd;
        m_estSonar = LeverEstimate();
        any = true;
      }
    }
    if (estAny) SaveConfig();
    if (m_dlg) m_dlg->RefreshDb();
    if (m_editDlg) m_editDlg->RefreshAll();
    if (m_dlg) m_dlg->RefreshImageryDisplay();
    if (m_set.tideMode || LiveWantsTide()) UpdateTide(false);
  }
}

// Opération demandée pendant une mise en grille du direct : on attend sa fin (passage court) plutôt que de refuser
void BathyView_pi::WaitLiveJob() {
  if (m_dbJobQuiet && m_dbThread.joinable()) FinishDbJob();
}

void BathyView_pi::FesTick() {
  // marée maillée : fin de préparation de zone
  if (m_fesThread.joinable() && !m_fesBusy) {
    m_fesThread.join();
    const bool cancelled = m_fesCancel;
    if (m_fesOk && !cancelled) {
      m_fes = m_fesNext;
      m_fesKey = m_fesNextKey;
      m_fesErr.clear();
    } else if (!cancelled) {
      m_fesErr = m_fesThreadErr;
    } else {
      m_fesNextKey.clear();  // annulée : relancée avec la nouvelle zone
    }
    m_fesNext.reset();
    UpdateTide(false);
  } else if (m_fesBusy && m_dlg && m_dlg->IsShown() && !m_fes) {
    m_dlg->SetTideInfo(wxString::Format(
        U8("Préparation de la marée FES2022 (niveau de référence)… %d %%"), (int)(100 * m_fesProgress)));
  }
  // marée « maintenant » : mise à jour à chaque nouvelle minute
  if (m_set.tideMode == 1) {
    const long long minute = (long long)std::time(nullptr) / 60;
    if (minute != m_lastTideMinute) { m_lastTideMinute = minute; UpdateTide(false); }
  }
}

// Dossier des palettes de l'utilisateur (créé au premier enregistrement)
wxString BathyView_pi::DefaultPaletteDir() {
  const wxString sep = wxFileName::GetPathSeparator();
  wxString local;
  if (wxGetEnv("LOCALAPPDATA", &local))
    return local + sep + "opencpn" + sep + "plugins" + sep + "BathyView_pi" + sep + "palettes";
  const wxString* priv = GetpPrivateApplicationDataLocation();
  if (priv && !priv->empty())
    return *priv + sep + "plugins" + sep + "BathyView_pi" + sep + "palettes";
  return GetPluginDataDir("BathyView_pi") + sep + "palettes";
}

// Dossier de palettes unique : les palettes intégrées y sont écrites en .cpt (on
// peut les modifier ou les supprimer) ; seule la palette ENC (S-52), calculée
// d'après les isobathes d'OpenCPN, reste à part.
bool BathyView_pi::WriteBuiltinPalettes(bool restore, wxString* err) {
  const wxString dir = W8(m_set.paletteDir.c_str());
  if (dir.empty()) return false;
  const wxString sep = wxFileName::GetPathSeparator();
  const wxString marker = dir + sep + ".bathyview-builtin";
  if (!restore && wxFileExists(marker)) return true;  // déjà fait : suppressions respectées
  if (!wxDirExists(dir) && !wxFileName::Mkdir(dir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
    if (err) *err = U8("Impossible de créer le dossier ") + dir;
    return false;
  }
  bool ok = true;
  for (const auto& n : ColorRamp::PresetNames()) {
    if (n == ColorRamp::kEncName) continue;
    wxString name = U8(n.c_str());
    for (wxUniChar bad : wxString("\\/:*?\"<>|")) name.Replace(wxString(bad), "_");
    const wxString path = dir + sep + name + ".cpt";
    if (!restore && wxFileExists(path)) continue;
    ok = ColorRamp::Preset(n).saveCPT(path.ToUTF8().data()) && ok;
  }
  wxFile m;
  if (m.Create(marker, true)) m.Write(wxString("BathyView_pi: built-in palettes written\n"));
  if (!ok && err) *err = U8("Échec de l'écriture");
  return ok;
}

std::vector<BathyView_pi::PaletteEntry> BathyView_pi::PaletteList() const {
  std::vector<PaletteEntry> v;
  v.push_back({U8(ColorRamp::kEncName), ColorRamp::kEncName});
  const wxString dir = W8(m_set.paletteDir.c_str());
  if (!dir.empty() && wxDirExists(dir)) {
    wxArrayString files;
    wxDir::GetAllFiles(dir, &files, "*.cpt", wxDIR_FILES);
    files.Sort();
    for (const auto& f : files) {
      wxString label = wxFileName(f).GetName();  // fichier en français dans toutes les langues : seul l'affichage est traduit
      for (const auto& n : ColorRamp::PresetNames())
        if (label == wxString::FromUTF8(n.c_str())) label = U8(n.c_str());
      v.push_back({label, std::string("file:") + f.ToUTF8().data()});
    }
  }
  return v;
}

// -------------------------------------------------------------- marée
// Dossier des références verticales livrées avec le plugin
wxString BathyView_pi::DefaultReferenceDir() {
  const wxString sep = wxFileName::GetPathSeparator();
  wxString a = GetPluginDataDir("BathyView_pi") + sep + "references";
  if (wxDirExists(a)) return a;
  wxString local;  // Windows : dossier des plugins de l'utilisateur
  if (wxGetEnv("LOCALAPPDATA", &local))
    return local + sep + "opencpn" + sep + "plugins" + sep + "BathyView_pi" + sep + "references";
  // Linux, Flatpak, macOS : dossier de données privé d'OpenCPN
  const wxString* priv = GetpPrivateApplicationDataLocation();
  if (priv && !priv->empty())
    return *priv + sep + "plugins" + sep + "BathyView_pi" + sep + "references";
  return a;
}

wxString BathyView_pi::ExternalDir() {
  if (m_set.vrefFranceDir.empty()) m_set.vrefFranceDir = DefaultReferenceDir().ToUTF8().data();
  const wxString d = W8(m_set.vrefFranceDir.c_str());
  if (!wxDirExists(d)) wxFileName::Mkdir(d, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  return d;
}

bool BathyView_pi::Download(const wxString& url, const wxString& dest, const wxString& title,
                                const wxString& message, wxWindow* parent, wxString& err, bool* aborted) {
  if (aborted) *aborted = false;
  const wxFileName fn(dest);
  if (!wxDirExists(fn.GetPath())) wxFileName::Mkdir(fn.GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  const wxString part = dest + ".part";
  if (wxFileExists(part)) wxRemoveFile(part);
  const long style = OCPN_DLDS_ELAPSED_TIME | OCPN_DLDS_ESTIMATED_TIME | OCPN_DLDS_REMAINING_TIME |
                     OCPN_DLDS_SPEED | OCPN_DLDS_SIZE | OCPN_DLDS_CAN_ABORT | OCPN_DLDS_AUTO_CLOSE;
  const _OCPN_DLStatus st = OCPN_downloadFile(url, part, title, message, wxNullBitmap, parent, style, 0);  // pas de limite : l'utilisateur peut interrompre
  if (st != OCPN_DL_NO_ERROR || !wxFileExists(part)) {
    if (wxFileExists(part)) wxRemoveFile(part);
    if (st == OCPN_DL_ABORTED) {
      if (aborted) *aborted = true;
      err = U8("Téléchargement interrompu.");
    } else {
      err = U8("Téléchargement impossible (connexion Internet ?) : ") + url;
    }
    return false;
  }
  if (wxFileExists(dest)) wxRemoveFile(dest);
  if (!wxRenameFile(part, dest)) {
    err = U8("Impossible d'écrire ") + dest;
    return false;
  }
  return true;
}

bool BathyView_pi::ViewCenter(double& lat, double& lon) const {
  if (!m_vpValid) return false;
  lat = m_vpCenter[0];
  lon = m_vpCenter[1];
  return true;
}

GaugeManager& BathyView_pi::Gauges() {
  if (!m_gauges) {
    m_gauges = std::make_unique<GaugeManager>(this);
    // nouvelles mesures (tâche de fond) : marée et courbe mises à jour
    m_gauges->SetOnUpdate([this] {
      if (m_set.tideMode && m_set.tideSource == 2) UpdateTide(false);
    });
  }
  return *m_gauges;
}

void BathyView_pi::TideChanged() {
  UpdateTide(true);
  SaveConfig();
  if (m_dlg) m_dlg->RefreshDatum();  // avec la marée : zéro des cartes + hauteur d'eau
}

// Prépare en tâche de fond la marée maillée de la zone des couches : lecture
// des constantes FES et calcul de Z0 (niveau moyen au-dessus du ZH).
void BathyView_pi::StartFes(const std::string& key, const std::string& atlas,
                                const double bbox[4], const TideZ0Params& z0) {
  if (m_fesThread.joinable()) return;  // une préparation à la fois
  m_fesCancel = false;
  m_fesOk = false;
  m_fesProgress = 0.f;
  m_fesNextKey = key;
  m_fesThreadErr.clear();
  auto next = std::make_shared<FesTide>();
  m_fesNext = next;
  m_fesBusy = true;
  const double b0 = bbox[0], b1 = bbox[1], b2 = bbox[2], b3 = bbox[3];
  m_fesThread = std::thread([this, next, atlas, b0, b1, b2, b3, z0]() {
    TideAtlas at;
    std::string err;
    bool ok = false;
    try {  // mémoire épuisée : marée indisponible, OpenCPN continue
      ok = at.open(atlas, err) && next->prepare(at, b0, b1, b2, b3, z0, err, &m_fesCancel, &m_fesProgress);
    } catch (const std::bad_alloc&) {
      err = MemGridMessage();
    } catch (const std::exception& e) {
      err = e.what();
    }
    m_fesThreadErr = ok ? std::string() : err;
    m_fesOk = ok;
    m_fesBusy = false;  // publié après les résultats
  });
}

void BathyView_pi::StopFes() {
  m_fesCancel = true;
  if (m_fesThread.joinable()) m_fesThread.join();
  m_fesNext.reset();
}

// Hauteur d'eau ajoutée à toutes les profondeurs affichées (couleurs, sondes,
// isobathes) ; les données restent au zéro hydrographique.
//  - stations OpenCPN : hauteur uniforme, station la plus proche du centre des couches ;
//  - FES2022 maillé : hauteur en chaque nœud de l'atlas (1/30°) + Z0 local.
// Zone de la marée : emprise des sources visibles qui touchent la carte
// affichée (pas toutes les sources de la base : levés en France et au
// Canada donnaient un centre au milieu de l'Atlantique) ; sans source à
// l'écran, la carte elle-même (arrondie au 1/20° pour limiter les calculs).
// `sig` : signature de la zone, pour la recalculer quand elle change.
bool BathyView_pi::TideZone(double box[4], std::string* sig) const {
  double la0 = 1e9, la1 = -1e9, lo0 = 1e9, lo1 = -1e9;
  const double* v = m_vpBox;
  auto inView = [&](double x0, double x1, double y0, double y1) {
    return !m_vpValid || (x1 >= v[0] && x0 <= v[1] && y1 >= v[2] && y0 <= v[3]);
  };
  std::string s;
  auto add = [&](double x0, double x1, double y0, double y1) {
    la0 = std::min(la0, y0); la1 = std::max(la1, y1);
    lo0 = std::min(lo0, x0); lo1 = std::max(lo1, x1);
  };
  for (auto& l : m_layers)
    if (l->visible && l->state() == BathyLayer::Ready &&
        inView(l->cloud.lonMin, l->cloud.lonMax, l->cloud.latMin, l->cloud.latMax)) {
      add(l->cloud.lonMin, l->cloud.lonMax, l->cloud.latMin, l->cloud.latMax);
      s += "L" + std::to_string((uintptr_t)l.get()) + ",";
    }
  for (const auto& d : m_dbSources)
    if (d.visible && inView(d.lonMin, d.lonMax, d.latMin, d.latMax)) {
      add(d.lonMin, d.lonMax, d.latMin, d.latMax);
      s += std::to_string(d.id) + ",";
    }
  // sondes du direct en attente de marée : la zone (station, FES2022, marégraphe) les couvre
  if (LiveWantsTide())
    for (const auto& L : m_liveSessions)
      if (L.tide != 0 && L.received > 0 && (!L.ended || !L.pending.empty()) && L.box[0] <= L.box[1]) {
        add(L.box[0], L.box[1], L.box[2], L.box[3]);
        char b[96];
        std::snprintf(b, sizeof b, "D%.2f %.2f %.2f %.2f,", std::floor(L.box[0] * 50) / 50,
                      std::ceil(L.box[1] * 50) / 50, std::floor(L.box[2] * 50) / 50, std::ceil(L.box[3] * 50) / 50);
        s += b;
      }
  // journal de HydroBridge en attente de marée (T07b)
  if (!m_hbjTasks.empty() && m_hbjTasks.front()->stage == 2 && m_hbjTasks.front()->rd) {
    const double* b = m_hbjTasks.front()->rd->info.box;
    if (b[0] <= b[1]) {
      add(b[0], b[1], b[2], b[3]);
      char t[96];
      std::snprintf(t, sizeof t, "J%.2f %.2f %.2f %.2f,", std::floor(b[0] * 50) / 50, std::ceil(b[1] * 50) / 50,
                    std::floor(b[2] * 50) / 50, std::ceil(b[3] * 50) / 50);
      s += t;
    }
  }
  // aucune donnée : la carte aussi, si l'utilisateur affiche la marée ; FES2022, plus long à préparer : seulement
  // autour du centre de la carte, par pas de 0,1° (pas de recalcul à chaque petit déplacement)
  const bool empty = m_dbSources.empty() && m_layers.empty();
  if (la0 > la1 && m_vpValid && (!empty || m_set.tideMode)) {
    if (empty && m_set.tideSource == 1) {
      const double cx = std::round(5 * (v[0] + v[1])) / 10, cy = std::round(5 * (v[2] + v[3])) / 10;
      lo0 = cx - 0.3; lo1 = cx + 0.3; la0 = cy - 0.3; la1 = cy + 0.3;
    } else {
      lo0 = std::floor(v[0] * 20) / 20; lo1 = std::ceil(v[1] * 20) / 20;
      la0 = std::floor(v[2] * 20) / 20; la1 = std::ceil(v[3] * 20) / 20;
    }
    char b[96];
    std::snprintf(b, sizeof b, "V%.2f %.2f %.2f %.2f", lo0, lo1, la0, la1);
    s = b;
  }
  if (sig) *sig = s;
  if (la0 > la1) return false;
  box[0] = lo0; box[1] = lo1; box[2] = la0; box[3] = la1;
  return true;
}

void BathyView_pi::UpdateTide(bool findStation) {
  DisplaySettings& s = m_set;
  const float oldH = s.tideH;
  const bool oldOk = s.tideOk;
  const auto oldTide = s.tide;
  s.tideOk = false;
  s.tideH = 0.f;
  s.tideLegend.clear();
  s.tideWhen.clear();
  auto setUniform = [&](float h) {
    if (oldTide && !oldTide->gridded() && oldTide->h0 == h) { s.tide = oldTide; return; }
    auto f = std::make_shared<TideField>();
    f->h0 = h;
    f->finish();
    f->version = ++m_tideVersion;
    s.tide = f;
  };
  auto compute = [&]() -> wxString {
    // sans marée affichée, la zone et la source de marée sont quand même préparées pour le direct (T07a)
    if (s.tideSource == kTideNone || (s.tideMode == 0 && !LiveWantsTide()))
      return U8("Profondeurs : ") + W8(DatumName(DisplayDatumOf(s.dispDatum)).c_str()) + U8(" (sans marée)");
    double zb[4];
    if (!TideZone(zb, nullptr)) { m_tideBoxOk = false; return U8("En attente d'une couche chargée"); }
    const double lo0 = zb[0], lo1 = zb[1], la0 = zb[2], la1 = zb[3];
    m_tideBox[0] = lo0; m_tideBox[1] = lo1; m_tideBox[2] = la0; m_tideBox[3] = la1;
    m_tideBoxOk = true;
    const double clat = 0.5 * (la0 + la1), clon = 0.5 * (lo0 + lo1);
    const time_t t = TideChartTime();
    const wxString when = wxDateTime((time_t)t).Format("%d/%m %H:%M");
    // bandeau : date courte JJ/MM/AA HH:MM (français) ou JJ Mmm AA HH:MM (anglais)
    {
      static const char* kMon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                   "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
      const wxDateTime dt((time_t)t);
      s.tideWhen = pd::IsEnglish()
                       ? wxString::Format("%02d %s %02d %s", dt.GetDay(), kMon[(int)dt.GetMonth()],
                                          dt.GetYear() % 100, dt.Format("%H:%M"))
                   : pd::IsRussian() ? dt.Format("%d.%m.%y %H:%M")  // usage russe : JJ.MM.AA
                                     : dt.Format("%d/%m/%y %H:%M");
    }
    auto legend = [&](float h) {
      return wxString::Format("%s %+.2f %s", U8("Marée"), h * s.heightK, s.heightUnit);
    };

    if (s.tideSource == 1) {  // ------------------------------- FES2022 maillé
      if (s.tideAtlas.empty() || !wxFileExists(W8(s.tideAtlas.c_str())))
        return U8("Choisir le fichier de marée FES2022 (.pdtide)");
      // emprise arrondie au 1/50° : pas de recalcul pour un simple décalage
      const double bb[4] = {std::floor(lo0 * 50) / 50, std::ceil(lo1 * 50) / 50,
                            std::floor(la0 * 50) / 50, std::ceil(la1 * 50) / 50};
      TideZ0Params z0;
      wxStringTokenizer tk(W8(s.tideZ0Files.c_str()), ";");
      while (tk.HasMoreTokens()) {
        const wxString f = tk.GetNextToken().Trim().Trim(false);
        if (!f.empty()) z0.userFiles.push_back(f.ToUTF8().data());
      }
      const wxString dir = W8(s.vrefFranceDir.c_str());
      if (s.tideUseBathyElli && wxDirExists(dir)) {
        wxArrayString nm, zh;
        wxDir::GetAllFiles(dir, &nm, "*NM*.glhi");
        wxDir::GetAllFiles(dir, &zh, "*ZH*.glhi");
        if (!nm.empty() && !zh.empty()) {
          for (auto& f : nm) z0.nmFiles.push_back(f.ToUTF8().data());
          for (auto& f : zh) z0.zhFiles.push_back(f.ToUTF8().data());
        }
      }
      std::string key = s.tideAtlas + "|" + s.tideZ0Files + "|" +
                        std::to_string(z0.nmFiles.size()) + "|" + s.vrefFranceDir;
      char kb[96];
      std::snprintf(kb, sizeof kb, "|%.2f %.2f %.2f %.2f", bb[0], bb[1], bb[2], bb[3]);
      key += kb;
      if (key != m_fesKey) {
        if (m_fesBusy && m_fesNextKey != key) m_fesCancel = true;  // relancée à la fin
        else if (!m_fesThread.joinable() && key != m_fesNextKey) StartFes(key, s.tideAtlas, bb, z0);
        else if (!m_fesThread.joinable() && !m_fesErr.empty() && key == m_fesNextKey)
          return U8("Marée FES2022 : ") + U8(m_fesErr.c_str());
      }
      if (!m_fes) {
        if (m_fesBusy)
          return wxString::Format(U8("Préparation de la marée FES2022 (niveau de référence)… %d %%"),
                                  (int)(100 * m_fesProgress));
        return m_fesErr.empty() ? U8("Marée FES2022 en attente") : U8("Marée FES2022 : ") + U8(m_fesErr.c_str());
      }
      // champ du moment (rapide), recalculé seulement si l'instant ou la zone change
      if (!(m_fieldT == (double)t && m_fieldFes == m_fes.get() && oldTide && oldTide->gridded())) {
        auto f = std::make_shared<TideField>();
        m_fes->field((double)t, *f);
        f->version = ++m_tideVersion;
        s.tide = f;
        m_fieldT = (double)t;
        m_fieldFes = m_fes.get();
      } else {
        s.tide = oldTide;
      }
      const TideField& F = *s.tide;
      const float hc = F.at(clon, clat);
      const double nm = m_fes->heightNM(clon, clat, (double)t), z = m_fes->z0At(clon, clat);
      s.tideH = hc;
      s.tideOk = true;
      const float hk = s.heightK;
      const wxString hu = s.heightUnit;
      s.tideLegend = legend(hc);
      wxString info = wxString::Format(
          U8("FES2022 le %s : hauteur d'eau %+.2f %s au centre (FES %+.2f %s sur le NM, "
             "Z0 %.2f %s), de %+.2f à %+.2f %s sur la zone\n%s"),
          when, hc * hk, hu, nm * hk, hu, z * hk, hu, F.hMin * hk, F.hMax * hk, hu,
          U8(m_fes->info().c_str()));
      if (m_fesBusy) info += U8(" — nouvelle zone en préparation");
      return info;
    }

    if (s.tideSource == 2) {  // ------------------------- marégraphe en ligne (mesures)
      const GaugeProvider* chosen = FindGaugeProvider(s.tideGaugeProvider);
      if (!chosen) chosen = GaugeProviders().front();
      GaugeManager& gm = Gauges();
      const GaugeProvider* prov = nullptr;
      if (!s.tideGaugeAuto) {  // marégraphe choisi
        const auto* list = gm.Stations(*chosen, true);
        if (list)
          for (const auto& st : *list)
            if (st.id == s.tideGaugeId) { m_gauge = st; prov = chosen; }
        if (list && !prov) return U8("Marégraphe choisi introuvable dans la liste : en choisir un autre");
      }
      if (!prov) {
        // le plus proche, tous réseaux : liste du réseau choisi téléchargée au
        // besoin, les autres lues si elles sont déjà là ; loin de tout
        // marégraphe connu, les listes des autres réseaux sont demandées
        double best = 1e30;
        bool any = false;
        const bool future = (long long)t > (long long)std::time(nullptr) + 120;
        auto nearest = [&](const GaugeProvider* p, bool background) {
          const auto* list = gm.Stations(*p, background);
          if (!list || list->empty()) return;
          double km = 0;
          const int i = gauge::Nearest(*list, clon, clat, &km);
          // liste connue du plugin : toujours là, elle ne compte que dans sa région
          const bool builtin = p->stationsUrl().empty();
          if (builtin && km > 500) return;
          any = true;
          if (i >= 0 && km < best) { best = km; m_gauge = (*list)[(size_t)i]; prov = p; }
        };
        for (const auto* p : GaugeProviders())  // régions connues du plugin d'abord : rien à télécharger
          if (p->stationsUrl().empty() && !p->predicted() && !future) nearest(p, false);
        // marée prédite d'un port : à défaut de marégraphe à moins de 30 km, ou dans l'avenir
        if (best > 30)
          for (const auto* p : GaugeProviders())
            if (p->predicted()) nearest(p, false);
        for (int pass = 0; pass < 2 && best > 100; ++pass)
          for (const auto* p : GaugeProviders())
            if (!p->stationsUrl().empty()) nearest(p, p == chosen || pass == 1);
        if (!any)
          return gm.Busy() ? U8("Liste des marégraphes en cours de téléchargement…")
                           : U8("Liste des marégraphes indisponible (connexion Internet ?)");
      }
      if (!prov)
        return gm.Busy() ? U8("Liste des marégraphes en cours de téléchargement…")
                         : U8("Liste des marégraphes indisponible (connexion Internet ?)");
      m_gaugeDistKm = gauge::DistanceKm(clon, clat, m_gauge.lon, m_gauge.lat);
      const wxString name = W8(m_gauge.label().c_str());
      const long long now = (long long)std::time(nullptr);
      if ((long long)t > now + 120 && !prov->predicted())
        return wxString::Format(U8("%s : pas de mesure dans le futur (%s). Pour une prédiction, choisir FES2022 "
                                   "ou les stations OpenCPN."),
                                name, when);
      // mesures de la journée autour de l'instant (et de la courbe de marée) ;
      // la tranche du jour est reprise toutes les 5 min en mode « maintenant »
      const long long w0 = (long long)t - 13 * 3600, w1 = (long long)t + 13 * 3600;
      gm.Ensure(*prov, m_gauge, w0, w1, s.tideMode == 1 ? 300 : 1800);
      const std::string key = m_gauge.provider + "/" + m_gauge.id + "|" + std::to_string(w0 / 3600) + "|" +
                              std::to_string(gm.Version());
      if (key != m_gaugeSeriesKey) {
        m_gaugeSeries.load(*prov, gm.StationDir(*prov, m_gauge).ToStdString(wxConvUTF8), w0 - 86400, w1 + 86400);
        m_gaugeSeriesKey = key;
      }
      double h = 0;
      long long tObs = 0;
      // interpolation entre mesures à moins de 30 min ; dernière mesure gardée
      // 30 min (retard de diffusion des mesures en temps réel)
      if (!m_gaugeSeries.at((long long)t, 1800, 1800, h, &tObs) || !std::isfinite(h)) {
        if (gm.Busy()) return wxString::Format(U8("%s : téléchargement des mesures…"), name);
        return wxString::Format(U8("%s : pas de mesure le %s"), name, when);
      }
      s.tideH = (float)h;
      s.tideOk = true;
      setUniform((float)h);
      s.tideLegend = legend((float)h);
      if (prov->predicted()) {
        wxString pi = wxString::Format(U8("Port %s (%.1f km, %s) : hauteur d'eau prédite %+.2f %s le %s"), name,
                                       m_gaugeDistKm, W8(prov->title().c_str()), h * s.heightK, s.heightUnit, when);
        const std::string std0 = nz::StandardPortOf(m_gauge.id);
        if (!std0.empty()) pi += wxString::Format(U8(" — port secondaire, d'après %s"), W8(std0.c_str()));
        if (!m_gauge.state.empty()) pi += W8(" — ") + W8(m_gauge.state.c_str());
        if (m_gaugeDistKm > 30) pi += U8(" — port éloigné, à vérifier");
        return pi;
      }
      wxString info = wxString::Format(
          U8("Marégraphe %s (%.1f km, %s) : hauteur d'eau observée %+.2f %s le %s (mesure de %s UTC)"), name,
          m_gaugeDistKm, W8(prov->title().c_str()), h * s.heightK, s.heightUnit, when,
          W8(FormatTime(tObs).substr(11).c_str()));
      if (tObs > now - 7 * 86400) info += U8(" — mesures récentes brutes, non validées");
      if (!prov->note().empty()) info += W8(" — ") + W8(prov->note().c_str());
      if (m_gaugeDistKm > 30) info += U8(" — marégraphe éloigné, à vérifier");
      return info;
    }

    // ------------------------------------------------------- station OpenCPN
    std::unique_ptr<HostApi> api;
    try { api = GetHostApi(); } catch (...) {}
    HostApi121* a = static_cast<HostApi121*>(api.get());  // pas de dynamic_cast (T15)
    if (!a) return U8("Marée indisponible : OpenCPN 5.14 ou plus récent requis");
    if (findStation || m_tideStation < 0 ||
        std::fabs(clat - m_tideRefLat) > 0.01 || std::fabs(clon - m_tideRefLon) > 0.01) {
      PlugIn_TideStation st;
      if (!a->GetNearestTideStation(clat, clon, &st)) {
        m_tideStation = -1;
        return U8("Aucune station de marée : activer les données de marée d'OpenCPN "
                  "(Options › Cartes › Marées et courants)");
      }
      m_tideStation = st.index;
      m_tideStationName = wxString(st.name, wxConvUTF8);
      if (m_tideStationName.empty()) m_tideStationName = wxString(st.name, wxConvISO8859_1);
      m_tideStationName.Trim().Trim(false);
      const double dy = (st.lat - clat) * 111.32, dx = (st.lon - clon) * 111.32 * std::cos(clat * M_PI / 180);
      m_tideStationDistKm = std::hypot(dx, dy);
      m_tideStationLat = st.lat; m_tideStationLon = st.lon;
      m_tideRefLat = clat; m_tideRefLon = clon;
      m_tideStationK = TideStationToMetres(m_tideStationName, st.lat, st.lon);
    }
    float h = (float)OpenCpnStation(a, m_tideStation, t).at(t);
    if (!std::isfinite(h)) return U8("Hauteur de marée indisponible pour ") + m_tideStationName;
    h = (float)(h * m_tideStationK);  // unité de la station -> mètres
    s.tideH = h;
    s.tideOk = true;
    setUniform(h);
    s.tideLegend = legend(h);
    wxString info = wxString::Format(U8("Station %s (%.1f km) : hauteur d'eau %+.2f %s le %s"),
                                     m_tideStationName, m_tideStationDistKm, h * s.heightK,
                                     s.heightUnit, when);
    if (m_tideStationDistKm > kTideStationFarKm) info += U8(" — station éloignée, à vérifier");
    return info;
  };
  s.tideInfo = compute();
  if (s.tideMode == 0) {  // préparée pour le direct seulement : rien d'appliqué à l'affichage
    s.tideInfo = U8("Profondeurs : ") + W8(DatumName(DisplayDatumOf(s.dispDatum)).c_str()) + U8(" (sans marée)");
    s.tideOk = false;
    s.tideH = 0.f;
    s.tideLegend.clear();
    s.tideWhen.clear();
  }
  if (m_chart && m_chart->IsShown()) m_chart->TideUpdated();  // marqueur, points
  if (!s.tideOk) s.tide.reset();
  if (m_dlg) m_dlg->SetTideInfo(s.tideInfo);
  if (s.tideH != oldH || s.tideOk != oldOk || s.tide != oldTide)
    RequestRefresh(GetOCPNCanvasWindow());
}

// ------------------------------------------------------------------ rendu
bool BathyView_pi::ShouldDraw(int priority) {
  if (priority == OVERLAY_CHARTS) {  // sous les navires, routes et AIS
    m_hostHasChartsPriority = true;
    return true;
  }
  // Hôtes plus anciens : pas de passe OVERLAY_CHARTS, on dessine en LEGACY
  return (priority == OVERLAY_LEGACY || priority == -1) && !m_hostHasChartsPriority;
}

// Passe d'interface : l'étiquette du curseur, redessinée à chaque image.
// La passe OVERLAY_CHARTS est mise en cache par OpenCPN avec les cartes.
wxString BathyView_pi::CursorTextFor(int priority) const {
  if (!m_set.legend) return wxString();
  if (m_hostHasChartsPriority) return priority == OVERLAY_OVER_UI ? m_cursorText : wxString();
  return m_cursorText;  // hôte ancien : tout est dessiné dans la passe LEGACY
}

// Emprise de l'écran : rectangle lon/lat et, carte tournée, ses 4 coins
void BathyView_pi::StoreViewport(PlugIn_ViewPort* vp) {
  if (vp->clat != m_vpCenter[0] || vp->clon != m_vpCenter[1]) {  // carte déplacée
    m_vpCenter[0] = vp->clat;
    m_vpCenter[1] = vp->clon;
    m_vpMoveTime = wxGetLocalTimeMillis();
  }
  m_vpBox[0] = vp->lon_min; m_vpBox[1] = vp->lon_max; m_vpBox[2] = vp->lat_min; m_vpBox[3] = vp->lat_max;
  m_vpValid = true;
  m_vpPpm = vp->view_scale_ppm;
  const wxPoint c[4] = {wxPoint(0, 0), wxPoint(vp->pix_width, 0),
                        wxPoint(vp->pix_width, vp->pix_height), wxPoint(0, vp->pix_height)};
  m_vpQuadOk = vp->pix_width > 0 && vp->pix_height > 0;
  for (int k = 0; k < 4 && m_vpQuadOk; ++k) {
    double lat, lon;
    GetCanvasLLPix(vp, c[k], &lat, &lon);
    if (k) {  // longitudes à moins de 180° du premier coin
      while (lon - m_vpQuad.x[0] > 180.0) lon -= 360.0;
      while (lon - m_vpQuad.x[0] < -180.0) lon += 360.0;
    }
    if (!std::isfinite(lat) || !std::isfinite(lon) || std::fabs(lat) > 85.0) m_vpQuadOk = false;
    m_vpQuad.x[k] = lon;
    m_vpQuad.y[k] = ScreenMapper::mercY(lat);
  }
  // emprise hors de [-180, 180] (antiméridien) : rectangle seul
  for (int k = 0; k < 4 && m_vpQuadOk; ++k)
    if (m_vpQuad.x[k] < -180.0 || m_vpQuad.x[k] > 180.0) m_vpQuadOk = false;
  if (m_vpQuadOk && m_vpQuad.area() <= 0) m_vpQuadOk = false;
}

// Bathymétrie et imagerie : l'imagerie dessous (par défaut) ou au-dessus des
// couleurs de profondeur ; isobathes, sondes, bandeau et curseur toujours
// au-dessus de tout
bool BathyView_pi::RenderOverlayMultiCanvas(wxDC& dc, PlugIn_ViewPort* vp, int canvasIndex,
                                                int priority) {
  if (!vp) return false;
  StoreViewport(vp);
  StoreCanvasViewport(canvasIndex, vp);
  if (priority == OVERLAY_CHARTS) m_hostHasChartsPriority = true;
  const auto layers = DrawLayers();
  const auto img = ImgLayers();
  // direct (et bandeau « zoomer » des sondes rejetées, T20) : redessiné à chaque image (passe d'interface ; hôte
  // ancien : passe LEGACY)
  const bool live = (LiveVisible() || RejectedNoteShown()) && (m_hostHasChartsPriority ? priority == OVERLAY_OVER_UI
                                                              : (priority == OVERLAY_LEGACY || priority == -1));
  if (layers.empty() && img.empty()) {
    // contacts (T19e) : montrés même sans couche, dans la passe des cartes
    const bool ct = ShouldDraw(priority) && ContactsVisible();
    if (ct) RenderContacts(&dc, vp);
    if (live) RenderLive(&dc, vp);
    return live || ct;
  }
  if (priority == OVERLAY_OVER_UI && m_hostHasChartsPriority) {
    if (live) RenderLive(&dc, vp);
    m_renderer->RenderCursorDC(dc, vp, CursorTextFor(priority), m_set.fontSize);
    return true;
  }
  if (!ShouldDraw(priority)) return false;
  const wxString cur = CursorTextFor(priority);
  m_set.bannerBathy = !layers.empty() && m_set.bathyShow;  // sections du bandeau
  m_set.bannerImg = !img.empty();
  m_set.bannerChart = !layers.empty();
  // couleurs de profondeur masquées : isobathes et sondes seules
  const bool tiles = m_set.bathyShow;
  m_renderer->SetTilesHidden(!tiles);
  // sondes rejetées et zone tracée (T20) : sur la carte, au-dessus des couleurs et de l'imagerie, sous les
  // isobathes, les sondes chiffrées et le bandeau (jamais sur les fenêtres d'OpenCPN)
  if (img.empty()) {
    if (tiles) m_renderer->RenderDC(dc, vp, layers, m_set, cur, BathyRenderer::kTiles);
    RenderEdit(&dc, vp);
    m_renderer->RenderDC(dc, vp, layers, m_set, cur, BathyRenderer::kOverlays);
  } else if (layers.empty()) {
    m_imgRenderer->RenderDC(dc, vp, img, ImgSettings(), wxString(), BathyRenderer::kTiles);
    RenderEdit(&dc, vp);
    m_renderer->RenderBannerDC(dc, vp, m_set);
    m_renderer->RenderCursorDC(dc, vp, cur, m_set.fontSize);
  } else if (m_set.imgOnTop && tiles) {
    m_renderer->RenderDC(dc, vp, layers, m_set, cur, BathyRenderer::kTiles);
    m_imgRenderer->RenderDC(dc, vp, img, ImgSettings(), wxString(), BathyRenderer::kTiles);
    RenderEdit(&dc, vp);
    m_renderer->RenderDC(dc, vp, layers, m_set, cur, BathyRenderer::kOverlays);
  } else {  // isobathes, sondes, bandeau et curseur au-dessus de l'imagerie
    m_imgRenderer->RenderDC(dc, vp, img, ImgSettings(), wxString(), BathyRenderer::kTiles);
    if (tiles) m_renderer->RenderDC(dc, vp, layers, m_set, cur, BathyRenderer::kTiles);
    RenderEdit(&dc, vp);
    m_renderer->RenderDC(dc, vp, layers, m_set, cur, BathyRenderer::kOverlays);
  }
  m_lastPpd = (layers.empty() ? m_imgRenderer : m_renderer)->LastPixelsPerDegLon();
  m_lastRenderGL = false;
  RenderSeabedLegend(&dc, vp);  // T19i : classes de fond affichées
  RenderContacts(&dc, vp);  // T19e : au-dessus des couches, sous les fenêtres d'OpenCPN
  if (live) RenderLive(&dc, vp);
  return true;
}

bool BathyView_pi::RenderGLOverlayMultiCanvas(wxGLContext*, PlugIn_ViewPort* vp, int canvasIndex,
                                                  int priority) {
  if (!vp) return false;
  StoreViewport(vp);
  StoreCanvasViewport(canvasIndex, vp);
  if (priority == OVERLAY_CHARTS) m_hostHasChartsPriority = true;
  const auto layers = DrawLayers();
  const auto img = ImgLayers();
  // direct (et bandeau « zoomer » des sondes rejetées, T20) : redessiné à chaque image (passe d'interface ; hôte
  // ancien : passe LEGACY)
  const bool live = (LiveVisible() || RejectedNoteShown()) && (m_hostHasChartsPriority ? priority == OVERLAY_OVER_UI
                                                              : (priority == OVERLAY_LEGACY || priority == -1));
  if (layers.empty() && img.empty()) {
    // contacts (T19e) : montrés même sans couche, dans la passe des cartes
    const bool ct = ShouldDraw(priority) && ContactsVisible();
    if (ct) RenderContacts(nullptr, vp);
    if (live) RenderLive(nullptr, vp);
    return live || ct;
  }
  if (priority == OVERLAY_OVER_UI && m_hostHasChartsPriority) {
    if (live) RenderLive(nullptr, vp);
    m_renderer->RenderCursorGL(vp, CursorTextFor(priority), m_set.fontSize);
    return true;
  }
  if (!ShouldDraw(priority)) return false;
  const wxString cur = CursorTextFor(priority);
  m_set.bannerBathy = !layers.empty() && m_set.bathyShow;  // sections du bandeau
  m_set.bannerImg = !img.empty();
  m_set.bannerChart = !layers.empty();
  // couleurs de profondeur masquées : isobathes et sondes seules
  const bool tiles = m_set.bathyShow;
  m_renderer->SetTilesHidden(!tiles);
  // sondes rejetées et zone tracée (T20) : sur la carte, au-dessus des couleurs et de l'imagerie, sous les
  // isobathes, les sondes chiffrées et le bandeau (jamais sur les fenêtres d'OpenCPN)
  if (img.empty()) {
    if (tiles) m_renderer->RenderGL(vp, layers, m_set, cur, BathyRenderer::kTiles);
    RenderEdit(nullptr, vp);
    m_renderer->RenderGL(vp, layers, m_set, cur, BathyRenderer::kOverlays);
  } else if (layers.empty()) {
    m_imgRenderer->RenderGL(vp, img, ImgSettings(), wxString(), BathyRenderer::kTiles);
    RenderEdit(nullptr, vp);
    m_renderer->RenderBannerGL(vp, m_set);
    m_renderer->RenderCursorGL(vp, cur, m_set.fontSize);
  } else if (m_set.imgOnTop && tiles) {
    m_renderer->RenderGL(vp, layers, m_set, cur, BathyRenderer::kTiles);
    m_imgRenderer->RenderGL(vp, img, ImgSettings(), wxString(), BathyRenderer::kTiles);
    RenderEdit(nullptr, vp);
    m_renderer->RenderGL(vp, layers, m_set, cur, BathyRenderer::kOverlays);
  } else {  // isobathes, sondes, bandeau et curseur au-dessus de l'imagerie
    m_imgRenderer->RenderGL(vp, img, ImgSettings(), wxString(), BathyRenderer::kTiles);
    if (tiles) m_renderer->RenderGL(vp, layers, m_set, cur, BathyRenderer::kTiles);
    RenderEdit(nullptr, vp);
    m_renderer->RenderGL(vp, layers, m_set, cur, BathyRenderer::kOverlays);
  }
  m_lastPpd = (layers.empty() ? m_imgRenderer : m_renderer)->LastPixelsPerDegLon();
  m_lastRenderGL = true;
  RenderSeabedLegend(nullptr, vp);  // T19i : classes de fond affichées
  RenderContacts(nullptr, vp);  // T19e : au-dessus des couches, sous les fenêtres d'OpenCPN
  if (live) RenderLive(nullptr, vp);
  // nouvelle vue en préparation : images suivantes demandées tout de suite
  const bool pending = (m_renderer->Pending() && !m_renderer->PendingDone()) ||
                       (m_imgRenderer->Pending() && !m_imgRenderer->PendingDone());
  if (pending && m_cursorRefresh && !m_cursorRefresh->IsRunning()) m_cursorRefresh->StartOnce(20);
  return true;
}

void BathyView_pi::SetCursorLatLon(double lat, double lon) {
  m_curLat = lat; m_curLon = lon;
  if (!m_set.legend || (DrawLayers().empty() && ImgLayers().empty())) {
    if (!m_cursorText.empty()) {
      m_cursorText.clear();
      m_renderer->SetCursor(false, lat, lon);
      if (m_dlg) m_dlg->SetCursorText(wxString());
      RequestRefresh(GetOCPNCanvasWindow());
    }
    return;
  }
  const bool wasShown = !m_cursorText.empty();
  wxString before = m_cursorText;
  // Glisser de la carte : OpenCPN redessine déjà, l'étiquette est masquée
  if (wxGetMouseState().LeftIsDown()) {
    m_cursorText.clear();
    m_renderer->SetCursor(false, lat, lon);
    return;
  }
  UpdateCursorText();
  const bool shown = !m_cursorText.empty();
  m_renderer->SetCursor(shown, lat, lon);
  if (m_dlg && m_cursorText != before) m_dlg->SetCursorText(m_cursorText);
  // L'étiquette suit la souris : redessin immédiat, au plus toutes les 40 ms ;
  // un redessin différé rattrape la dernière position.
  if (!(shown || wasShown)) return;
  const wxLongLong now = wxGetLocalTimeMillis();
  if (now - m_lastCursorRefresh >= 40) {
    m_lastCursorRefresh = now;
    RequestRefresh(GetOCPNCanvasWindow());
  } else if (m_cursorRefresh && !m_cursorRefresh->IsRunning()) {
    m_cursorRefresh->StartOnce(40);
  }
}

void BathyView_pi::UpdateCursorText() {
  m_cursorText.clear();
  const double radiusDeg = 12.0 / std::max(m_lastPpd, 1e-3);  // ~12 px autour du curseur
  const auto layers = DrawLayers();
  for (auto it = layers.rbegin(); it != layers.rend(); ++it) {
    if (!(*it)->visible) continue;
    float gz, sz; double dist;
    int64_t sid = 0;
    bool gi = false;
    if (!(*it)->probe(m_curLon, m_curLat, radiusDeg, gz, sz, dist, &sid, &gi)) continue;
    const float v = !std::isnan(sz) ? sz : gz;
    const float dk = m_set.depthK;
    const wxString du = m_set.depthUnit;
    wxString base = U8(!std::isnan(sz) ? "Sonde " : "Grille ") + wxString::Format("%.2f %s ", v * dk, du) +
                    DatumShort();
    if (m_set.tideOk && m_set.tide) {  // profondeur au ZH puis profondeur du moment
      const float th = m_set.tide->at(m_curLon, m_curLat);
      base = U8(!std::isnan(sz) ? "Sonde " : "Grille ") +
             wxString::Format(U8("%.2f %s ZH → %.2f %s (marée %+.2f %s)"), v * dk, du, (v + th) * dk, du,
                              th * m_set.heightK, m_set.heightUnit);
    }
    if (!std::isnan(sz)) base += wxString::Format(U8("  (a %.1f m)"), dist);
    else if (gi) base += U8("  (interpolé)");  // valeur interpolée entre les sondes
    if (sid)  // vue de la base : source retenue pour ce pixel
      for (const auto& d : m_dbSources)
        if (d.id == sid) {
          wxString n = wxString::FromUTF8(d.name.c_str());
          if (n.size() > 28) n = n.Left(26) + "..";
          base += "  [" + n + " " + wxString(d.date.substr(0, 4)) + "]";
        }
    m_cursorText = base;
    break;
  }
  const wxString rj = RejectedCursorText();  // sonde rejetée sous le curseur (T20)
  if (!rj.empty()) m_cursorText = m_cursorText.empty() ? rj : m_cursorText + "  |  " + rj;
  const wxString im = ImgCursorText();  // imagerie sous le curseur (valeur d'origine)
  if (!im.empty()) m_cursorText = m_cursorText.empty() ? im : m_cursorText + "  |  " + im;
}

// ---------------------------------------------------------- configuration
void BathyView_pi::SaveConfig() {
  wxFileConfig* c = GetOCPNConfigObject();
  if (!c) return;
  c->DeleteGroup("/PlugIns/BathyView");
  c->SetPath("/PlugIns/BathyView");
  c->Write("Ramp", W8(m_set.ramp.serialize().c_str()));
  c->Write("Opacity", m_set.opacity);
  c->Write("Hillshade", m_set.hillshade);
  c->Write("ShadeStrength", (double)m_set.shadeStrength);
  c->Write("Exaggeration", (double)m_set.exaggeration);
  c->Write("ShadeSmooth", m_set.shadeSmooth);
  c->Write("Soundings", m_set.soundings);
  c->Write("Decimals", m_set.decimals);
  c->Write("Spacing", m_set.spacingPx);
  c->Write("FontSize", m_set.fontSize);
  c->Write("Smooth", m_set.smooth);
  c->Write("Legend", m_set.legend);
  if (m_set.perfLog) c->Write("PerfLog", m_set.perfLog);
  c->Write("Banner", m_set.banner);
  c->Write("BannerPos", m_set.bannerPos);
  c->Write("BannerFx", (double)m_set.bannerFx);
  c->Write("BannerFy", (double)m_set.bannerFy);
  c->Write("BannerLock", m_set.bannerLock);
  c->Write("SeabedLegendFx", (double)m_set.legendFx);
  c->Write("SeabedLegendFy", (double)m_set.legendFy);
  c->Write("Shown", m_set.shown);
  c->Write("ToolbarMode", m_set.toolbarMode);
  c->Write("PanelTab", m_set.panelTab);
  c->Write("LiveOn", m_set.liveOn);
  c->Write("LiveHost", W8(m_set.liveHost.c_str()));
  c->Write("LivePort", m_set.livePort);
  c->Write("LiveShow", m_set.liveShow);
  c->Write("LiveClientId", W8(m_set.liveClientId.c_str()));
  c->Write("LiveDoubtful", m_set.liveDoubtful);
  c->Write("LiveStep", m_set.liveStep);
  c->Write("LiveSession", W8(m_set.liveSession.c_str()));
  c->Write("BannerVertical", m_set.bannerVertical);
  c->Write("BathyShow", m_set.bathyShow);
  c->Write("ImgShow", m_set.imgShow);
  c->Write("ImgOpacity", m_set.imgOpacity);
  c->Write("ImgOnTop", m_set.imgOnTop);
  c->Write("ImgPalette", m_set.imgPalette);
  c->Write("ImgInvert", m_set.imgInvert);
  c->Write("ImgMin", m_set.imgMin);
  c->Write("ImgMax", m_set.imgMax);
  c->Write("ImgGamma", (double)m_set.imgGamma);
  c->Write("ImgSmooth", m_set.imgSmooth);
  c->Write("ImgBgMode", m_set.imgBgMode);
  c->Write("ImgBgValue", m_set.imgBgValue);
  c->Write("ImgAuto", m_set.imgAuto);
  c->Write("ImgAutoSource", m_set.imgAutoSource);
  c->Write("ImgSonarPixel", m_set.imgSonarPixel);
  c->Write("ImgSonarEqualize", m_set.imgSonarEqualize);
  c->Write("ImgSonarOffsetAuto", m_set.imgSonarOffsetAuto);
  c->Write("ImgSonarOffsetFwd", m_set.imgSonarOffsetFwd);
  c->Write("ImgSonarOffsetStbd", m_set.imgSonarOffsetStbd);
  c->Write("ImgSonarOffsetEstOk", m_set.imgSonarOffsetEstOk);
  c->Write("ImgSonarOffsetEstFwd", m_set.imgSonarOffsetEstFwd);
  c->Write("ImgSonarOffsetEstStbd", m_set.imgSonarOffsetEstStbd);
  c->Write("Contours", m_set.contours);
  c->Write("ContourMode", m_set.contourMode);
  c->Write("ContourStep", (double)m_set.contourStep);
  c->Write("ContourMajor", (double)m_set.contourMajor);
  c->Write("ContourLabels", m_set.contourLabels);
  c->Write("ContourSmooth", m_set.contourSmooth);
  c->Write("ContourColor", (long)m_set.contourColor);
  c->Write("CrsCode", W8(m_set.crsCode.c_str()));
  c->Write("CrsZone", m_set.crsZone);
  c->Write("CrsSouth", m_set.crsSouth);
  c->Write("CrsCustom", W8(m_set.crsCustom.c_str()));
  c->Write("ReadPrj", m_set.readPrj);
  c->Write("VrefChoice2", m_set.vrefMode);  // (« VrefChoice » : ancienne numérotation)
  c->Write("DisplayDatum", m_set.dispDatum);
  c->Write("MssGrid", W8(m_set.mssGrid.c_str()));
  c->Write("NationalDir", W8(m_set.nationalDir.c_str()));
  c->Write("LandMask", W8(m_set.landMask.c_str()));
  c->Write("LandMaskOn", m_set.landMaskOn);
  c->Write("ShoreFiles", W8(m_set.shoreFiles.c_str()));
  c->Write("ShoreZero", m_set.shoreZero);
  c->Write("ImportOrder", m_set.importOrder);
  c->Write("ImportSign", m_set.importSign);
  c->Write("ImportOffset", (double)m_set.importOffset);
  c->Write("ImportAntAuto", m_set.importAntAuto);
  c->Write("ImportAntFwd", (double)m_set.importAntFwd);
  c->Write("ImportAntStbd", (double)m_set.importAntStbd);
  c->Write("ImportAntEstOk", m_set.importAntEstOk);
  c->Write("ImportSwathAngle", (double)m_set.importSwathAngle);
  c->Write("ImportSwathMount", (double)m_set.importSwathMount);
  c->Write("ImportSwathSwap", m_set.importSwathSwap);
  c->Write("ImportAntEstFwd", (double)m_set.importAntEstFwd);
  c->Write("ImportAntEstStbd", (double)m_set.importAntEstStbd);
  c->Write("ImportZFeet", m_set.importZFeet);
  c->Write("ImportRes", (double)m_set.importRes);
  c->Write("ImportInstrument", m_set.importInstrument);
  c->Write("ImportNature", m_set.importNature);
  c->Write("ImportInterp", m_set.importInterp);
  c->Write("ImportInterpD", (double)m_set.importInterpD);
  c->Write("ImportInterpMode", m_set.importInterpMethod);
  c->Write("InterpShow", m_set.interpShow);
  c->Write("RejectedShow", m_set.rejectedShow);
  c->Write("ContactsShow", m_set.contactsShow);
  c->Write("ContactsRejected", m_set.contactsRejected);
  c->Write("InterpDistinct", m_set.interpDistinct);
  c->Write("ImportFormat", W8(m_set.importFormat.c_str()));
  c->Write("ImportWaterOn", m_set.importWaterOn);
  c->Write("ImportWater", W8(m_set.importWater.c_str()));
  c->Write("ImportWaterSign", m_set.importWaterSign);
  c->Write("ImportWaterFormat", W8(m_set.importWaterFormat.c_str()));
  c->Write("ImportWaterFeet", m_set.importWaterFeet);
  c->Write("ImportCache", m_set.importCache);
  c->Write("ImportNodataOn", m_set.importNodataOn);
  c->Write("ImportNodata", W8(m_set.importNodata.c_str()));
  c->Write("ImportBoundsOn", m_set.importBoundsOn);
  c->Write("ImportSpikeOn", m_set.importSpikeOn);
  c->Write("ImportSpikeRel", (double)m_set.importSpikeRel);
  c->Write("ImportSpikeAbs", (double)m_set.importSpikeAbs);
  c->Write("ImportSpikeCross", m_set.importSpikeCross);
  c->Write("ImportSpikeWindow", m_set.importSpikeWindow);
  c->Write("BoundMin", (double)m_set.boundMin);
  c->Write("BoundMax", (double)m_set.boundMax);
  c->Write("VrefFranceDir", W8(m_set.vrefFranceDir.c_str()));
  c->Write("PaletteDir", W8(m_set.paletteDir.c_str()));
  c->Write("VrefZh", W8(m_set.vrefZh.c_str()));
  c->Write("VrefGeoid", W8(m_set.vrefGeoid.c_str()));
  c->Write("VrefDirect", W8(m_set.vrefDirect.c_str()));
  c->Write("VrefInvert", m_set.vrefInvert);
  c->Write("TideMode", m_set.tideMode);
  c->Write("TideTime", wxString::Format("%lld", m_set.tideTime));
  c->Write("TideShift", m_set.tideShiftMin);
  c->Write("TideSource", m_set.tideSource);
  c->Write("TideGaugeProvider", W8(m_set.tideGaugeProvider.c_str()));
  c->Write("TideGaugeId", W8(m_set.tideGaugeId.c_str()));
  c->Write("TideGaugeAuto", m_set.tideGaugeAuto);
  c->Write("TideAtlas", W8(m_set.tideAtlas.c_str()));
  c->Write("TideZ0", W8(m_set.tideZ0Files.c_str()));
  c->Write("TideBathyElli", m_set.tideUseBathyElli);
  c->Write("DbFolder", W8(m_set.dbFolder.c_str()));
  c->Write("AutoPalette", m_set.autoPalette);
  c->Write("AutoSource", m_set.autoSource);
  c->Write("AutoCount", m_set.autoCount);
  c->Write("AutoNice", m_set.autoNice);
  c->Write("AutoBase", W8(m_set.autoBase.c_str()));
  c->Write("AutoMinOn", m_set.autoMinOn);
  c->Write("AutoMaxOn", m_set.autoMaxOn);
  c->Write("AutoMin", (double)m_set.autoMin);
  c->Write("AutoMax", (double)m_set.autoMax);
  c->Write("DbPriority", m_set.dbPriority);
  {
    std::string h;
    for (const auto& n : m_set.dbHidden) h += (h.empty() ? "" : ";") + n;
    c->Write("DbHidden", W8(h.c_str()));
  }
  c->Write("LayerCount", 0);  // couches « fichiers » supprimées : tout passe par la base
  c->SetPath("/");
}

void BathyView_pi::LoadConfig() {
  wxFileConfig* c = GetOCPNConfigObject();
  if (!c) return;
  c->SetPath("/PlugIns/BathyView");
  wxString ramp;
  if (c->Read("Ramp", &ramp)) m_set.ramp.deserialize(ramp.ToUTF8().data());
  double d;
  c->Read("Opacity", &m_set.opacity, m_set.opacity);
  c->Read("Hillshade", &m_set.hillshade, m_set.hillshade);
  if (c->Read("ShadeStrength", &d)) m_set.shadeStrength = (float)d;
  if (c->Read("Exaggeration", &d)) m_set.exaggeration = (float)d;
  c->Read("ShadeSmooth", &m_set.shadeSmooth, m_set.shadeSmooth);
  c->Read("Soundings", &m_set.soundings, m_set.soundings);
  c->Read("Decimals", &m_set.decimals, m_set.decimals);
  c->Read("Spacing", &m_set.spacingPx, m_set.spacingPx);
  c->Read("FontSize", &m_set.fontSize, m_set.fontSize);
  c->Read("Smooth", &m_set.smooth, m_set.smooth);
  c->Read("Legend", &m_set.legend, m_set.legend);
  c->Read("PerfLog", &m_set.perfLog, m_set.perfLog);
  c->Read("Banner", &m_set.banner, m_set.banner);
  c->Read("BannerPos", &m_set.bannerPos, m_set.bannerPos);
  {
    double fx = m_set.bannerFx, fy = m_set.bannerFy;
    c->Read("BannerFx", &fx, fx);
    c->Read("BannerFy", &fy, fy);
    m_set.bannerFx = (float)std::min(1.0, std::max(0.0, fx));
    m_set.bannerFy = (float)std::min(1.0, std::max(0.0, fy));
  }
  c->Read("BannerLock", &m_set.bannerLock, m_set.bannerLock);
  {
    double fx = -1, fy = -1;
    c->Read("SeabedLegendFx", &fx, fx);
    c->Read("SeabedLegendFy", &fy, fy);
    if (fx >= 0 && fx <= 1 && fy >= 0 && fy <= 1) m_set.legendFx = (float)fx, m_set.legendFy = (float)fy;
  }
  c->Read("Shown", &m_set.shown, m_set.shown);
  c->Read("ToolbarMode", &m_set.toolbarMode, m_set.toolbarMode);
  if (m_set.toolbarMode != 1) { m_set.toolbarMode = 0; m_set.shown = true; }
  c->Read("PanelTab", &m_set.panelTab, m_set.panelTab);
  c->Read("LiveOn", &m_set.liveOn, m_set.liveOn);
  {
    wxString h;
    if (c->Read("LiveHost", &h) && !h.empty()) m_set.liveHost = h.ToUTF8().data();
    if (c->Read("LiveClientId", &h)) m_set.liveClientId = h.ToUTF8().data();
    if (c->Read("LiveSession", &h)) m_set.liveSession = h.ToUTF8().data();
  }
  c->Read("LiveDoubtful", &m_set.liveDoubtful, m_set.liveDoubtful);
  c->Read("LiveStep", &m_set.liveStep, m_set.liveStep);
  if (m_set.liveStep != 2 && m_set.liveStep != 10) m_set.liveStep = 5;
  c->Read("LivePort", &m_set.livePort, m_set.livePort);
  if (m_set.livePort <= 0 || m_set.livePort > 65535) m_set.livePort = 10120;
  c->Read("LiveShow", &m_set.liveShow, m_set.liveShow);
  c->Read("BannerVertical", &m_set.bannerVertical, m_set.bannerVertical);
  c->Read("BathyShow", &m_set.bathyShow, m_set.bathyShow);
  c->Read("ImgShow", &m_set.imgShow, m_set.imgShow);
  c->Read("ImgOpacity", &m_set.imgOpacity, m_set.imgOpacity);
  m_set.imgOpacity = std::max(0, std::min(100, m_set.imgOpacity));
  c->Read("ImgOnTop", &m_set.imgOnTop, m_set.imgOnTop);
  c->Read("ImgPalette", &m_set.imgPalette, m_set.imgPalette);
  m_set.imgPalette = std::max(0, std::min(2, m_set.imgPalette));
  c->Read("ImgInvert", &m_set.imgInvert, m_set.imgInvert);
  c->Read("ImgMin", &m_set.imgMin, m_set.imgMin);
  c->Read("ImgMax", &m_set.imgMax, m_set.imgMax);
  m_set.imgMin = std::max(0, std::min(99, m_set.imgMin));
  m_set.imgMax = std::max(m_set.imgMin + 1, std::min(100, m_set.imgMax));
  if (c->Read("ImgGamma", &d) && d >= 0.1 && d <= 5) m_set.imgGamma = (float)d;
  c->Read("ImgSmooth", &m_set.imgSmooth, m_set.imgSmooth);
  c->Read("ImgBgMode", &m_set.imgBgMode, m_set.imgBgMode);
  c->Read("ImgBgValue", &m_set.imgBgValue, m_set.imgBgValue);
  c->Read("ImgAuto", &m_set.imgAuto, m_set.imgAuto);
  c->Read("ImgAutoSource", &m_set.imgAutoSource, m_set.imgAutoSource);
  if (c->Read("ImgSonarPixel", &d) && d >= 0 && d <= 5) m_set.imgSonarPixel = d;
  c->Read("ImgSonarEqualize", &m_set.imgSonarEqualize, m_set.imgSonarEqualize);
  c->Read("ImgSonarOffsetAuto", &m_set.imgSonarOffsetAuto, m_set.imgSonarOffsetAuto);
  if (c->Read("ImgSonarOffsetFwd", &d) && std::fabs(d) <= 50) m_set.imgSonarOffsetFwd = d;
  if (c->Read("ImgSonarOffsetStbd", &d) && std::fabs(d) <= 50) m_set.imgSonarOffsetStbd = d;
  c->Read("ImgSonarOffsetEstOk", &m_set.imgSonarOffsetEstOk, m_set.imgSonarOffsetEstOk);
  if (c->Read("ImgSonarOffsetEstFwd", &d) && std::fabs(d) <= 50) m_set.imgSonarOffsetEstFwd = d;
  if (c->Read("ImgSonarOffsetEstStbd", &d) && std::fabs(d) <= 50) m_set.imgSonarOffsetEstStbd = d;
  c->Read("Contours", &m_set.contours, m_set.contours);
  c->Read("ContourMode", &m_set.contourMode, m_set.contourMode);
  if (c->Read("ContourStep", &d) && d > 0) m_set.contourStep = (float)d;
  if (c->Read("ContourMajor", &d) && d >= 0) m_set.contourMajor = (float)d;
  c->Read("ContourLabels", &m_set.contourLabels, m_set.contourLabels);
  c->Read("ContourSmooth", &m_set.contourSmooth, m_set.contourSmooth);
  long col;
  if (c->Read("ContourColor", &col)) m_set.contourColor = (uint32_t)col;
  wxString ws;
  if (c->Read("CrsCode", &ws)) m_set.crsCode = ws.ToUTF8().data();
  c->Read("CrsZone", &m_set.crsZone, m_set.crsZone);
  c->Read("CrsSouth", &m_set.crsSouth, m_set.crsSouth);
  if (c->Read("CrsCustom", &ws)) m_set.crsCustom = ws.ToUTF8().data();
  c->Read("ReadPrj", &m_set.readPrj, m_set.readPrj);
  {  // référence verticale de l'import : nouvelle numérotation (niveau moyen, LAT…)
    int old = 0;
    if (!c->Read("VrefChoice2", &m_set.vrefMode) && c->Read("VrefChoice", &old)) m_set.vrefMode = OldVrefMode(old);
    m_set.vrefMode = std::max(0, std::min(kVrefModes - 1, m_set.vrefMode));
    c->Read("DisplayDatum", &m_set.dispDatum, m_set.dispDatum);
    m_set.dispDatum = std::max(0, std::min(3, m_set.dispDatum));
    if (c->Read("MssGrid", &ws)) m_set.mssGrid = ws.ToUTF8().data();
    if (c->Read("NationalDir", &ws)) m_set.nationalDir = ws.ToUTF8().data();
    if (c->Read("LandMask", &ws)) m_set.landMask = ws.ToUTF8().data();
    c->Read("LandMaskOn", &m_set.landMaskOn, m_set.landMaskOn);
    if (c->Read("ShoreFiles", &ws)) m_set.shoreFiles = ws.ToUTF8().data();
    c->Read("ShoreZero", &m_set.shoreZero, m_set.shoreZero);
  }
  c->Read("ImportOrder", &m_set.importOrder, m_set.importOrder);
  c->Read("ImportSign", &m_set.importSign, m_set.importSign);
  {
    double v;
    if (c->Read("ImportOffset", &v)) m_set.importOffset = (float)v;
    c->Read("ImportAntAuto", &m_set.importAntAuto, m_set.importAntAuto);
    if (c->Read("ImportAntFwd", &v) && std::fabs(v) <= 50) m_set.importAntFwd = (float)v;
    if (c->Read("ImportAntStbd", &v) && std::fabs(v) <= 50) m_set.importAntStbd = (float)v;
    c->Read("ImportAntEstOk", &m_set.importAntEstOk, m_set.importAntEstOk);
    if (c->Read("ImportSwathAngle", &v) && v >= 5 && v <= 70) m_set.importSwathAngle = (float)v;
    if (c->Read("ImportSwathMount", &v) && std::fabs(v) <= 45) m_set.importSwathMount = (float)v;
    c->Read("ImportSwathSwap", &m_set.importSwathSwap, m_set.importSwathSwap);
    if (c->Read("ImportAntEstFwd", &v) && std::fabs(v) <= 50) m_set.importAntEstFwd = (float)v;
    if (c->Read("ImportAntEstStbd", &v) && std::fabs(v) <= 50) m_set.importAntEstStbd = (float)v;
  }
  c->Read("ImportCache", &m_set.importCache, m_set.importCache);
  c->Read("ImportZFeet", &m_set.importZFeet, m_set.importZFeet);
  {
    double v;
    if (c->Read("ImportRes", &v)) m_set.importRes = (float)std::max(0.0, v);
    c->Read("ImportInstrument", &m_set.importInstrument, m_set.importInstrument);
    c->Read("ImportNature", &m_set.importNature, m_set.importNature);
    c->Read("ImportInterp", &m_set.importInterp, m_set.importInterp);
    if (c->Read("ImportInterpD", &v)) m_set.importInterpD = (float)std::max(0.0, v);
    c->Read("ImportInterpMode", &m_set.importInterpMethod, m_set.importInterpMethod);
    m_set.importInterpMethod = std::max(0, std::min(3, m_set.importInterpMethod));
    c->Read("InterpShow", &m_set.interpShow, m_set.interpShow);
    c->Read("RejectedShow", &m_set.rejectedShow, m_set.rejectedShow);
    c->Read("ContactsShow", &m_set.contactsShow, m_set.contactsShow);
    c->Read("ContactsRejected", &m_set.contactsRejected, m_set.contactsRejected);
    c->Read("InterpDistinct", &m_set.interpDistinct, m_set.interpDistinct);
  }
  c->Read("ImportNodataOn", &m_set.importNodataOn, m_set.importNodataOn);
  if (c->Read("ImportNodata", &ws)) m_set.importNodata = ws.ToUTF8().data();
  if (c->Read("ImportFormat", &ws)) m_set.importFormat = ws.ToUTF8().data();
  c->Read("ImportWaterOn", &m_set.importWaterOn, m_set.importWaterOn);
  if (c->Read("ImportWater", &ws)) m_set.importWater = ws.ToUTF8().data();
  c->Read("ImportWaterSign", &m_set.importWaterSign, m_set.importWaterSign);
  if (c->Read("ImportWaterFormat", &ws)) m_set.importWaterFormat = ws.ToUTF8().data();
  c->Read("ImportWaterFeet", &m_set.importWaterFeet, m_set.importWaterFeet);
  c->Read("ImportBoundsOn", &m_set.importBoundsOn, m_set.importBoundsOn);
  c->Read("ImportSpikeOn", &m_set.importSpikeOn, m_set.importSpikeOn);
  c->Read("ImportSpikeCross", &m_set.importSpikeCross, m_set.importSpikeCross);
  c->Read("ImportSpikeWindow", &m_set.importSpikeWindow, m_set.importSpikeWindow);
  {
    double v;
    if (c->Read("ImportSpikeRel", &v)) m_set.importSpikeRel = (float)std::max(0.0, std::min(1.0, v));
    if (c->Read("ImportSpikeAbs", &v)) m_set.importSpikeAbs = (float)std::max(0.0, std::min(100.0, v));
  }
  {
    double v;
    if (c->Read("BoundMin", &v)) m_set.boundMin = (float)v;
    if (c->Read("BoundMax", &v)) m_set.boundMax = (float)v;
  }
  if (c->Read("VrefFranceDir", &ws)) m_set.vrefFranceDir = ws.ToUTF8().data();
  if (c->Read("PaletteDir", &ws)) m_set.paletteDir = ws.ToUTF8().data();
  if (c->Read("VrefZh", &ws)) m_set.vrefZh = ws.ToUTF8().data();
  if (c->Read("VrefGeoid", &ws)) m_set.vrefGeoid = ws.ToUTF8().data();
  if (c->Read("VrefDirect", &ws)) m_set.vrefDirect = ws.ToUTF8().data();
  c->Read("VrefInvert", &m_set.vrefInvert, m_set.vrefInvert);
  c->Read("TideMode", &m_set.tideMode, m_set.tideMode);
  if (c->Read("TideTime", &ws)) ws.ToLongLong(&m_set.tideTime);
  c->Read("TideShift", &m_set.tideShiftMin, m_set.tideShiftMin);
  c->Read("TideSource", &m_set.tideSource, m_set.tideSource);
  if (c->Read("TideGaugeProvider", &ws) && !ws.empty()) m_set.tideGaugeProvider = ws.ToUTF8().data();
  if (c->Read("TideGaugeId", &ws)) m_set.tideGaugeId = ws.ToUTF8().data();
  c->Read("TideGaugeAuto", &m_set.tideGaugeAuto, m_set.tideGaugeAuto);
  if (c->Read("TideAtlas", &ws)) m_set.tideAtlas = ws.ToUTF8().data();
  if (c->Read("TideZ0", &ws)) m_set.tideZ0Files = ws.ToUTF8().data();
  c->Read("TideBathyElli", &m_set.tideUseBathyElli, m_set.tideUseBathyElli);
  if (c->Read("DbFolder", &ws)) m_set.dbFolder = ws.ToUTF8().data();
  c->Read("AutoPalette", &m_set.autoPalette, m_set.autoPalette);
  c->Read("AutoSource", &m_set.autoSource, m_set.autoSource);
  c->Read("AutoCount", &m_set.autoCount, m_set.autoCount);
  c->Read("AutoNice", &m_set.autoNice, m_set.autoNice);
  if (c->Read("AutoBase", &ws)) m_set.autoBase = ws.ToUTF8().data();
  c->Read("AutoMinOn", &m_set.autoMinOn, m_set.autoMinOn);
  c->Read("AutoMaxOn", &m_set.autoMaxOn, m_set.autoMaxOn);
  {
    double v;
    if (c->Read("AutoMin", &v)) m_set.autoMin = (float)v;
    if (c->Read("AutoMax", &v)) m_set.autoMax = (float)v;
  }
  c->Read("DbPriority", &m_set.dbPriority, m_set.dbPriority);
  if (c->Read("DbHidden", &ws)) {
    m_set.dbHidden.clear();
    wxStringTokenizer tk(ws, ";");
    while (tk.HasMoreTokens()) {
      const wxString t = tk.GetNextToken().Trim().Trim(false);
      if (!t.empty()) m_set.dbHidden.insert(t.ToUTF8().data());
    }
  }
  c->SetPath("/");
}

// ================================================================ base
// Couches de profondeur : couleurs (interrupteur Bathymétrie), mais aussi
// isobathes et sondes, affichées même quand les couleurs sont masquées
std::vector<LayerPtr> BathyView_pi::DrawLayers() const {
  std::vector<LayerPtr> v;
  if (!BathyNeeded()) return v;
  if (m_vd.view && m_vd.view->state() == BathyLayer::Ready) v.push_back(m_vd.view);  // dessous
  v.insert(v.end(), m_layers.begin(), m_layers.end());
  return v;
}

wxString BathyView_pi::DbStatus() {
  std::lock_guard<std::mutex> lk(m_dbMx);
  if (m_dbBusy)
    return U8((m_dbTitle + " — " + m_dbStep).c_str()) +
           wxString::Format(" %d %%", (int)(100 * m_dbProgress));
  return U8(m_dbLast.c_str());
}

void BathyView_pi::DbOpen() {
  WaitLiveJob();
  m_dbSources.clear();
  m_dbCells.clear();
  if (!m_dbBusy) {  // contacts reçus et pas encore rangés : gardés pour la nouvelle base
    m_contactBase.clear();
    m_contactChoices = pd::ContactChoices();
    m_contactChoicesOk = true;
    m_contactErr.clear();
    RebuildContacts();
  }
  m_imgSources.clear();
  ++m_imgEpoch;
  if (m_set.dbFolder.empty() || m_dbBusy) return;
  {  // base d'imagerie (.pdi) du même dossier
    BathyDb idb;
    std::string ie;
    if (idb.open(m_set.dbFolder, ie, 0, DbKind::Imagery)) {
      idb.pruneEmptyCells();  // fichiers vides restés d'un retrait (fichier alors ouvert ailleurs)
      m_imgSources = idb.sources();
      LoadContacts(&idb);
    } else {
      LoadContacts(nullptr);
    }
  }
  BathyDb db;
  std::string err;
  const bool opened = db.open(m_set.dbFolder, err);
  m_dbCells.clear();
  if (opened && !db.needsMigration()) {
    // surfaces de référence : copies dans les .pdb (et reprises depuis un
    // .pdb copié d'un autre dossier) ; rapide quand rien n'a changé
    std::string se;
    db.syncDatum(se);
    db.pruneEmptyCells();  // fichiers vides restés d'un retrait (fichier alors ouvert ailleurs)
  }
  if (opened) {
    std::string ce;
    if (!db.syncCards(ce)) err = ce;
    else if (!db.cardsError().empty()) err = db.cardsError();
    m_dbSources = db.sources();
    m_dbCells = db.cellInfo();
    m_dbCellDeg = db.cellDeg();
  }
  {
    std::lock_guard<std::mutex> lk(m_dbMx);
    m_dbLast = err.empty() ? std::string() : err;
  }
  ++m_dbEpoch;
  // base antérieure au filtre des valeurs de remplissage : profondeurs
  // min/max des sources recalculées en tâche de fond (une seule fois)
  if (opened && db.needsMigration() && !m_migrationAsked) {
    m_migrationAsked = true;
    m_events->CallAfter([this]() { DbMigrate(true); });
  }
  if (opened && db.needsRepair())
    StartDbJob(U8("Mise à jour des statistiques des sources").ToStdString(wxConvUTF8),
               [](BathyDb& b, std::string& e, const DbProgress&) { return b.repairStats(e); });
}

void BathyView_pi::StartDbJob(
    const std::string& title,
    std::function<bool(BathyDb&, std::string&, const DbProgress&)> job, DbKind kind) {
  if (!m_dbJobQuiet) WaitLiveJob();  // pas pour la mise en grille elle-même (m_dbJobQuiet posé avant l'appel)
  if (m_dbBusy || m_dbThread.joinable() || m_set.dbFolder.empty()) {
    m_dbJobQuiet = false;
    return;
  }
  {
    std::lock_guard<std::mutex> lk(m_dbMx);
    m_dbTitle = title;
    m_dbStep.clear();
    m_dbErr.clear();
  }
  m_dbProgress = 0.f;
  m_dbCancel = false;
  m_dbBusy = true;
  m_dbJobKind = kind;
  const std::string folder = m_set.dbFolder;
  const DatumConfig dcfg = DatumCfg();
  const Datum vk = ViewDatum();
  // une exception (mémoire épuisée…) arrête l'opération avec un message, jamais OpenCPN ; la base n'est pas
  // modifiée (transactions annulées)
  auto run = [job](BathyDb& db, std::string& err, const DbProgress& prog) -> bool {
    try {
      return job(db, err, prog);
    } catch (const std::bad_alloc&) {
      err = MemImportMessage();
    } catch (const std::exception& e) {
      err = e.what();
    }
    db.rollbackAll();
    return false;
  };
  m_dbThread = std::thread([this, folder, run, dcfg, vk, kind]() {
    if (kind == DbKind::Imagery) {  // imagerie : sans référence verticale
      BathyDb db;
      std::string err;
      DbProgress prog = [this](float f, const std::string& step) {
        m_dbProgress = f;
        std::lock_guard<std::mutex> lk(m_dbMx);
        m_dbStep = step;
      };
      bool ok = db.open(folder, err, 0, DbKind::Imagery) && run(db, err, prog);
      if (!ok && err.empty()) err = pd::tr("échec");
      std::string e2;
      db.reloadSources(e2);
      {
        std::lock_guard<std::mutex> lk(m_dbMx);
        m_dbErr = ok ? std::string() : (err == "Annulé" ? std::string(pd::tr("arrêté")) : err);
        m_imgSourcesNew = db.sources();
      }
      m_dbBusy = false;
      return;
    }
    BathyDb db;
    DatumProvider prov(dcfg);  // surfaces de référence calculées au besoin
    db.setDatumProvider(&prov);
    std::string err;
    DbProgress prog = [this](float f, const std::string& step) {
      m_dbProgress = f;
      std::lock_guard<std::mutex> lk(m_dbMx);
      m_dbStep = step;
    };
    bool ok = db.open(folder, err) && run(db, err, prog);
    if (!ok && err.empty()) err = pd::tr("échec");
    std::string e2;
    // référence d'affichage LAT / ellipsoïde : surfaces des nouvelles sources
    if (ok && (vk == Datum::Lat || vk == Datum::Ell) && prov.available(vk) && !db.needsMigration())
      db.ensureDatumForSources(vk, e2, prog, &m_dbCancel);
    e2.clear();
    if (ok && !db.needsMigration()) db.syncDatum(e2);  // copies des surfaces dans les .pdb
    if (ok && !db.syncCards(err)) ok = false;          // fiches des levés (T25)
    e2.clear();
    db.reloadSources(e2);
    {
      std::lock_guard<std::mutex> lk(m_dbMx);
      m_dbErr = ok ? std::string() : (err == "Annulé" ? std::string(pd::tr("arrêté")) : err);
      m_dbSourcesNew = db.sources();
      m_dbCellsNew = db.cellInfo();
      m_dbCellDegNew = db.cellDeg();
    }
    m_dbBusy = false;
  });
  if (m_dlg && !m_dbJobQuiet) m_dlg->SetDbStatus(DbStatus());
}

void BathyView_pi::DbImport(const std::vector<LayerParams>& filesIn, const std::string& group,
                                const std::vector<std::vector<int64_t>>& replaceIn) {
  // fichiers lus d'un bloc (pas de lecture par blocs pour leur format) dont la lecture entière dépasserait la
  // mémoire raisonnable : prévenu tout de suite, avant de lire (estimation sur le début du fichier, T17)
  std::vector<LayerParams> files;
  std::vector<std::vector<int64_t>> replace;
  std::string big;
  std::vector<bool> tooBig(filesIn.size(), false);
  for (size_t i = 0; i < filesIn.size(); ++i) {
    const LoadEstimate e = EstimateLoad(filesIn[i]);
    if (!WholeLoadTooBig(e)) continue;
    tooBig[i] = true;
    big += "\n• " + WholeLoadLine(std::filesystem::u8path(filesIn[i].path).filename().u8string(), e);
  }
  bool keepBig = true;
  if (!big.empty()) {
    const wxString msg = U8("Ces fichiers ne peuvent être lus que d'un bloc, et leur lecture dépasserait la mémoire "
                            "disponible pour BathyView :") + W8(big.c_str()) +
                         U8("\n\nLes lire quand même ? L'import échouera probablement (sans danger pour la base). "
                            "« Non » : ces fichiers sont laissés de côté, les autres sont importés.\n\nConseil : "
                            "découper le fichier, ou l'enregistrer en XYZ texte (lu par blocs, sans limite de "
                            "taille).");
    keepBig = wxMessageBox(msg, "BathyView", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING) == wxYES;
  }
  for (size_t i = 0; i < filesIn.size(); ++i) {
    if (tooBig[i] && !keepBig) continue;
    files.push_back(filesIn[i]);
    replace.push_back(i < replaceIn.size() ? replaceIn[i] : std::vector<int64_t>());
  }
  // journaux de HydroBridge : lecture, marée de l'onglet Marée à l'heure de chaque sonde, puis import (T07b)
  std::vector<LayerParams> other;
  std::vector<std::vector<int64_t>> otherRep;
  for (size_t i = 0; i < files.size(); ++i) {
    const std::vector<int64_t> rep = i < replace.size() ? replace[i] : std::vector<int64_t>();
    if (wxFileName(W8(files[i].path.c_str())).GetExt().Lower() == "hbj") {
      auto t = std::make_shared<HbjTask>();
      t->p = files[i];
      t->group = !files[i].group.empty() ? files[i].group : group;
      t->replace = rep;
      m_hbjTasks.push_back(t);
    } else {
      other.push_back(files[i]);
      otherRep.push_back(rep);
    }
  }
  if (!other.empty()) DbImportFiles(other, group, otherRep);
}

void BathyView_pi::DbImportFiles(const std::vector<LayerParams>& files, const std::string& group,
                                 const std::vector<std::vector<int64_t>>& replace) {
  const DbPriority prio = (DbPriority)m_set.dbPriority;
  const std::atomic<bool>* cancel = &m_dbCancel;
  const LandCfg landCfg = LandConfig();
  {
    std::lock_guard<std::mutex> lk(m_dbMx);
    m_estTracks = LeverEstimate();
  }
  LeverEstimate* est = &m_estTracks;
  std::mutex* estMx = &m_dbMx;
  StartDbJob(JobLabel("Import (%d fichier(s))", files.size()),
             [files, prio, cancel, group, replace, landCfg, est, estMx](BathyDb& db, std::string& err,
                                                                       const DbProgress& prog) {
               std::string errors;
               LandMask land;  // pas de surface interpolée sur la terre
               if (landCfg.any()) {
                 prog(0.f, pd::tr("Trait de côte"));
                 OpenLand(landCfg, land, errors);
                 if (land.isOpen()) db.setLandMask(&land);
                 db.setShoreConstraint(landCfg.shore);
               }
               size_t done = 0;
               auto stopped = [&]() {
                 err = U8("arrêté — ").ToStdString(wxConvUTF8) + std::to_string(done) + "/" +
                       std::to_string(files.size()) + U8(" fichier(s) importé(s) ; le fichier en cours "
                                                         "est annulé").ToStdString(wxConvUTF8);
                 return false;
               };
               for (size_t i = 0; i < files.size(); ++i) {
                 if (*cancel) return stopped();
                 const LayerParams& p = files[i];
                 const std::string name = std::filesystem::u8path(p.path).filename().u8string();
                 const float f0 = (float)i / files.size(), f1 = (float)(i + 1) / files.size();
                 const std::string tag = "[" + std::to_string(i + 1) + "/" + std::to_string(files.size()) + "] ";
                 const bool rep = i < replace.size() && !replace[i].empty();
                 auto sub = [&](float f, const std::string& step) {
                   prog(f0 + (f1 - f0) * (rep ? 0.7f * f : f), tag + name + " : " + step);
                 };
                 // lecture par blocs au-delà de 200 Mo de texte (mémoire bornée), analyse et import (core/FileImport)
                 std::string e;
                 FileImportResult r;
                 const bool iok = ImportFileToDb(
                     db, p, group, prio, ImportReadLimits(), [&](const std::string& st) { prog(f0, tag + name + st); },
                     sub, cancel, r, e);
                 if (r.antSet) {  // décalage sonde / antenne estimé sur ce fichier
                   std::lock_guard<std::mutex> lk(*estMx);
                   est->set = true;
                   est->ok = r.antOk;
                   est->fwd = r.antFwd;
                   est->stbd = r.antStbd;
                 }
                 const int64_t newId = r.newId;
                 if (!iok) {
                   if (*cancel || e == "Annulé") return stopped();
                   errors += name + " : " + e + "\n";
                   continue;
                 }
                 // fiche du levé remplacé reprise (T25) ; sans elle, l'ancienne version n'est pas retirée
                 if (newId && !db.replaceCards(newId, rep ? replace[i] : std::vector<int64_t>(), e)) {
                   errors += name + " : " + e + "\n";
                   continue;
                 }
                 // réimport : l'ancienne version de ce fichier est retirée de la base
                 if (rep && p.keepRank && newId) {  // à la place de la source remplacée (Q32 f)
                   std::vector<int64_t> order;
                   for (const auto& d : db.sources())  // triées par rang
                     if (d.id != newId) {
                       if (d.id == replace[i].front()) order.push_back(newId);
                       order.push_back(d.id);
                     }
                   if (!db.setRanks(order, prio, e)) errors += name + " : " + e + "\n";
                 }
                 if (rep) {
                   prog(f0 + (f1 - f0) * 0.7f, tag + name + U8(" : retrait de l'ancienne version").ToStdString(wxConvUTF8));
                   if (!db.removeSources(replace[i], prio, e)) errors += name + pd::tr(" (ancienne version) : ") + e + "\n";
                 }
                 ++done;
               }
               if (!errors.empty()) {
                 err = std::to_string(done) + "/" + std::to_string(files.size()) + U8(" importé(s)\n").ToStdString(wxConvUTF8) + errors;
                 return false;
               }
               return true;
             });
}

void BathyView_pi::DbEditSoundings(const pd::SoundingEdit& edit) {
  if (!edit.valid()) return;
  const DbPriority prio = (DbPriority)m_set.dbPriority;
  const std::atomic<bool>* cancel = &m_dbCancel;
  const LandCfg landCfg = LandConfig();
  StartDbJob(U8(edit.restore ? "Rétablissement des sondes d'une zone" : "Rejet des sondes d'une zone")
                 .ToStdString(wxConvUTF8),
             [edit, prio, cancel, landCfg](BathyDb& db, std::string& err, const DbProgress& prog) {
               // surcouche d'abord (l'intention de l'utilisateur est gardée), puis la zone de la base
               SoundingEditSet set;
               if (!set.load(db.folder(), err)) return false;
               SoundingEdit e = edit;
               if (!set.add(e)) return false;
               e = set.edits().back();
               if (!set.save(db.folder(), err)) return false;
               std::string errors;
               LandMask land;  // pas de surface interpolée sur la terre (comme à l'import)
               if (landCfg.any()) {
                 OpenLand(landCfg, land, errors);
                 if (land.isOpen()) db.setLandMask(&land);
                 db.setShoreConstraint(landCfg.shore);
               }
               EditResult r;
               const bool ok = db.applyEdit(e, prio, err, prog, cancel, &r);
               db.setLandMask(nullptr);
               if (!ok) {  // rien de gardé dans la base : l'édition est retirée de la surcouche
                 std::string e2;
                 if (set.remove(e.uuid)) set.save(db.folder(), e2);
                 return false;
               }
               return true;
             });
}

void BathyView_pi::DbEditMeta(const std::vector<int64_t>& ids, const std::string& date,
                                  const std::string& group, const std::string& params) {
  if (ids.empty() || (date.empty() && group.empty() && params.empty())) return;
  const DbPriority prio = (DbPriority)m_set.dbPriority;
  StartDbJob(JobLabel("Modification (%d source(s))", ids.size()),
             [ids, date, group, params, prio](BathyDb& db, std::string& err, const DbProgress& prog) {
               if (!params.empty()) {  // seulement les sources sans réglages enregistrés
                 std::vector<int64_t> unknown;
                 for (int64_t id : ids)
                   if (const DbSource* d = db.source(id))
                     if (d->params.empty()) unknown.push_back(id);
                 if (!unknown.empty() && !db.setParams(unknown, params, err)) return false;
               }
               if (!date.empty() && !db.setDates(ids, date, prio, err, prog)) return false;
               return group.empty() || db.setGroup(ids, group, err);
             });
}

bool BathyView_pi::DbSetCards(const std::vector<int64_t>& ids, const SurveyCardChange& ch) {
  if (ids.empty() || !ch.any()) return true;
  WaitLiveJob();
  if (m_dbBusy || m_dbThread.joinable() || m_set.dbFolder.empty()) return false;
  StartDbJob(JobLabel("Fiche (%d levé(s))", ids.size()),
             [ids, ch](BathyDb& db, std::string& err, const DbProgress&) { return db.setCards(ids, ch, err); });
  return m_dbThread.joinable();
}

void BathyView_pi::DbSetCellsVisible(const std::vector<std::string>& names, bool visible) {
  bool changed = false;
  for (const auto& n : names)
    changed |= visible ? m_set.dbHidden.erase(n) > 0 : m_set.dbHidden.insert(n).second;
  if (!changed) return;
  SaveConfig();
  ++m_dbEpoch;  // vue reconstruite sans (ou avec) ces fichiers
  UpdateDbView();
}

void BathyView_pi::DbZoomToCells(const std::vector<std::string>& names) {
  double lo0 = 1e9, lo1 = -1e9, la0 = 1e9, la1 = -1e9;
  for (const auto& c : m_dbCells)
    if (std::find(names.begin(), names.end(), c.name) != names.end()) {
      lo0 = std::min(lo0, c.lonW); lo1 = std::max(lo1, c.lonW + c.deg);
      la0 = std::min(la0, c.latS); la1 = std::max(la1, c.latS + c.deg);
    }
  if (lo0 > lo1) return;
  const double lat = 0.5 * (la0 + la1), lon = 0.5 * (lo0 + lo1);
  const double wm = (lo1 - lo0) * 111320.0 * std::cos(lat * M_PI / 180.0), hm = (la1 - la0) * 110540.0;
  wxWindow* cv = GetOCPNCanvasWindow();
  const wxSize sz = cv ? cv->GetClientSize() : wxSize(1000, 800);
  JumpToPosition(lat, lon, 0.9 * std::min(sz.x / std::max(wm, 1.0), sz.y / std::max(hm, 1.0)));
}

void BathyView_pi::DbResplit(double deg) {
  const std::atomic<bool>* cancel = &m_dbCancel;
  char t[96];
  std::snprintf(t, sizeof t, "%s %g°", U8("Redécoupage des fichiers en cellules de").ToStdString(wxConvUTF8).c_str(), deg);
  m_set.dbHidden.clear();  // les noms de fichiers changent
  SaveConfig();
  StartDbJob(t, [deg, cancel](BathyDb& db, std::string& err, const DbProgress& prog) {
    return db.resplit(deg, err, prog, cancel);
  });
}

void BathyView_pi::DbRemove(const std::vector<int64_t>& ids) {
  if (ids.empty()) return;
  const DbPriority prio = (DbPriority)m_set.dbPriority;
  StartDbJob(JobLabel("Retrait de %d source(s)", ids.size()),
             [ids, prio](BathyDb& db, std::string& err, const DbProgress& prog) {
               return db.removeSources(ids, prio, err, prog);
             });
}

void BathyView_pi::DbClean(const std::vector<int64_t>& ids, float zMin, float zMax) {
  if (ids.empty() || !(zMax > zMin)) return;
  m_set.boundMin = zMin;  // mêmes bornes que l'import
  m_set.boundMax = zMax;
  SaveConfig();
  const DbPriority prio = (DbPriority)m_set.dbPriority;
  const std::atomic<bool>* cancel = &m_dbCancel;
  StartDbJob(JobLabel("Nettoyage de %d source(s)", ids.size()),
             [ids, zMin, zMax, prio, cancel](BathyDb& db, std::string& err, const DbProgress& prog) {
               return db.cleanSources(ids, zMin, zMax, prio, err, prog, cancel);
             });
}

bool BathyView_pi::ViewBox(double box[4]) const {
  for (int k = 0; k < 4; ++k) box[k] = m_vpBox[k];
  return m_vpValid;
}

void BathyView_pi::DbExport(const std::vector<std::pair<SurveyExportOptions, std::string>>& files) {
  WaitLiveJob();
  if (m_dbBusy || m_dbThread.joinable() || m_set.dbFolder.empty()) return;
  auto job = std::make_shared<ExportJob>();
  for (const auto& f : files) {
    ExportJob::Part p;
    p.opt = f.first;
    p.path = f.second;
    const DbSource* src = nullptr;
    for (const auto& d : m_dbSources)
      if (d.id == p.opt.id) src = &d;
    if (!src && !p.opt.merged) continue;
    p.opt.priority = (DbPriority)m_set.dbPriority;
    p.opt.national = NationalNames(DatumCfg().national);
    p.opt.version = std::to_string(PLUGIN_VERSION_MAJOR) + "." + std::to_string(PLUGIN_VERSION_MINOR) + "." +
                    std::to_string(PLUGIN_VERSION_PATCH);
    p.datum = DatumName(p.opt.merged || !p.opt.ownDatum ? p.opt.datum : SurveyOwnDatum(*src));
    if (!p.opt.merged) p.name = src->name;
    job->parts.push_back(p);
  }
  if (job->parts.empty()) return;
  m_exportJob = job;
  const std::atomic<bool>* cancel = &m_dbCancel;
  const std::set<std::string> hidden = m_set.dbHidden;
  const bool merged = job->parts.front().opt.merged;
  StartDbJob((merged ? U8("Export de la surface fusionnée") : job->parts.size() > 1 ? U8("Export des levés") : U8("Export du levé"))
                 .ToStdString(wxConvUTF8),
             [job, cancel, hidden, merged](BathyDb& db, std::string& err, const DbProgress& prog) {
               if (merged) db.setHiddenCells(hidden);  // comme la carte
               const size_t n = job->parts.size();
               for (size_t k = 0; k < n; ++k) {  // un levé refusé n'arrête pas les suivants
                 ExportJob::Part& p = job->parts[k];
                 const auto sub = [&](float f, const std::string& step) {
                   prog(((float)k + f) / (float)n,
                        n == 1 ? step : "[" + std::to_string(k + 1) + "/" + std::to_string(n) + "] " + p.name + " : " + step);
                 };
                 p.ok = ExportSurvey(db, p.opt, p.path, p.res, p.err, sub, cancel);
                 if (!p.ok && *cancel) {  // les fichiers déjà écrits sont gardés
                   err = "Annulé";
                   return false;
                 }
               }
               job->ok = job->written() > 0;
               if (!job->ok) err = job->parts.front().err;
               return job->ok;
             });
}

void BathyView_pi::ShowExportResult(const ExportJob& r) {
  wxWindow* parent = m_dlg && m_dlg->IsShown() ? static_cast<wxWindow*>(m_dlg) : GetOCPNCanvasWindow();
  if (r.parts.size() > 1) {  // un fichier par levé
    const size_t n = r.parts.size(), done = r.written();
    wxString t = wxString::Format(U8("Levés exportés : %d sur %d."), (int)done, (int)n);
    if (done)
      t += "\n" + wxString::Format(U8("Dossier : %s"),
                                   W8(std::filesystem::u8path(r.parts.front().path).parent_path().u8string().c_str()));
    const bool stopped = !r.ok && m_dbCancel;
    if (stopped) t += "\n" + U8("Export arrêté : les fichiers déjà écrits sont gardés.");
    int shown = 0;
    for (const auto& p : r.parts) {
      if (p.ok || p.err.empty() || p.err == "Annulé") continue;
      if (!shown) t += "\n\n" + U8("Non exportés :");
      if (++shown > 10) { t += "\n…"; break; }
      t += "\n- " + W8(p.name.c_str()) + U8(" : ") + W8(p.err.c_str());
    }
    if (!done && !shown && !r.err.empty()) t += "\n" + W8(r.err.c_str());
    wxMessageBox(t, "BathyView", wxOK | (done == n ? wxICON_INFORMATION : wxICON_WARNING), parent);
    return;
  }
  const ExportJob::Part& p = r.parts.front();
  if (!r.ok) {
    wxMessageBox(wxString::Format(U8("Export impossible : %s.\nAucun fichier n'a été écrit."), W8(r.err.c_str())) +
                     (p.opt.ownDatum || p.opt.merged ? wxString()
                                     : U8("\n\nChoisir la référence du levé, ou compléter les surfaces de référence (onglet "
                                          "Données).")),
                 "BathyView", wxOK | wxICON_ERROR, parent);
    return;
  }
  wxString t = wxString::Format(p.opt.merged ? U8("Surface fusionnée exportée : %s") : U8("Levé exporté : %s"), W8(p.path.c_str())) + "\n" +
               wxString::Format(U8("%lld pixels, de %.2f à %.2f m, %s."), p.res.cells, p.res.lo, p.res.hi, W8(p.datum.c_str()));
  if (p.res.interpolated)
    t += "\n" + wxString::Format(p.opt.interpolated ? U8("Dont pixels interpolés : %lld.")
                                                    : U8("Pixels interpolés non inclus : %lld."),
                                 p.res.interpolated);
  if (p.opt.merged) t += "\n" + wxString::Format(U8("Levés employés : %d."), (int)p.res.bySource.size());
  if (p.res.noLink) t += "\n" + wxString::Format(U8("Pixels laissés vides, sans lien avec cette référence : %lld."), p.res.noLink);
  if (p.res.lakes) t += "\n" + wxString::Format(U8("Pixels de lacs, non exportés : %lld."), p.res.lakes);
  wxMessageBox(t, "BathyView", wxOK | wxICON_INFORMATION, parent);
}

void BathyView_pi::DbSetVisible(const std::vector<int64_t>& ids, bool visible) {
  if (ids.empty()) return;
  const DbPriority prio = (DbPriority)m_set.dbPriority;
  StartDbJob(JobLabel(visible ? "Affichage de %d source(s)" : "Masquage de %d source(s)", ids.size()),
             [ids, visible, prio](BathyDb& db, std::string& err, const DbProgress& prog) {
               return db.setVisible(ids, visible, prio, err, prog);
             });
}

// Déplace le bloc sélectionné d'un cran dans l'ordre des rangs
void BathyView_pi::DbMove(const std::vector<int64_t>& ids, int delta) {
  std::vector<int64_t> order;
  for (const auto& d : m_dbSources) order.push_back(d.id);  // déjà triées par rang
  if (order.size() < 2) return;
  std::set<int64_t> sel(ids.begin(), ids.end());
  bool moved = false;
  if (delta < 0) {
    for (size_t k = 1; k < order.size(); ++k)
      if (sel.count(order[k]) && !sel.count(order[k - 1])) { std::swap(order[k], order[k - 1]); moved = true; }
  } else {
    for (size_t k = order.size() - 1; k-- > 0;)
      if (sel.count(order[k]) && !sel.count(order[k + 1])) { std::swap(order[k], order[k + 1]); moved = true; }
  }
  if (!moved) return;
  const DbPriority prio = (DbPriority)m_set.dbPriority;
  StartDbJob(U8("Classement des sources").ToStdString(wxConvUTF8),
             [order, prio](BathyDb& db, std::string& err, const DbProgress& prog) {
               return db.setRanks(order, prio, err, prog);
             });
}

void BathyView_pi::DbSetGroup(const std::vector<int64_t>& ids, const std::string& group) {
  if (ids.empty() || group.empty()) return;
  StartDbJob(U8("Classe ").ToStdString(wxConvUTF8) + group,
             [ids, group](BathyDb& db, std::string& err, const DbProgress&) {
               return db.setGroup(ids, group, err);
             });
}

void BathyView_pi::DbSetPriority(int prio) {
  if (prio == m_set.dbPriority) return;
  m_set.dbPriority = prio;
  SaveConfig();
  StartDbJob(U8("Nouvelle règle de priorité : fusion").ToStdString(wxConvUTF8),
             [prio](BathyDb& db, std::string& err, const DbProgress& prog) {
               return db.remergeAll((DbPriority)prio, err, prog);
             });
}

// ================================================== référence verticale
float BathyView_pi::SourceDisplayOffset(const DbSource& d) {
  const Datum vk = ViewDatum();
  if (d.datum == (int)Datum::Legacy || d.datum == (int)Datum::Free || !DatumHasSurface(vk)) return 0.f;
  if (m_srcOffsetEpoch != m_dbEpoch || m_srcOffsetDatum != (int)vk) {
    m_srcOffset.clear();
    m_srcOffsetEpoch = m_dbEpoch;
    m_srcOffsetDatum = (int)vk;
    DatumStore st;
    std::string e;
    if (!m_set.dbFolder.empty() && st.open(m_set.dbFolder, e))
      for (const auto& s : m_dbSources) {
        const double v = st.at(vk, 0.5 * (s.lonMin + s.lonMax), 0.5 * (s.latMin + s.latMax));
        m_srcOffset[s.id] = std::isnan(v) ? 0.f : (float)v;
      }
  }
  auto it = m_srcOffset.find(d.id);
  return it == m_srcOffset.end() ? 0.f : it->second;
}

DatumConfig BathyView_pi::DatumCfg() const {
  DatumConfig c;
  const wxString dir = W8(m_set.vrefFranceDir.c_str());
  if (!dir.empty() && wxDirExists(dir)) {  // BathyElli v2.1 : NM/ell et ZH/ell
    wxArrayString nm, zh;
    wxDir::GetAllFiles(dir, &nm, "*NM*.glhi");
    wxDir::GetAllFiles(dir, &zh, "*ZH*.glhi");
    for (auto& f : nm) c.nmFiles.push_back(f.ToUTF8().data());
    for (auto& f : zh) c.zhFiles.push_back(f.ToUTF8().data());
  }
  if (!m_set.tideAtlas.empty() && wxFileExists(W8(m_set.tideAtlas.c_str()))) c.fesAtlas = m_set.tideAtlas;
  if (!m_set.mssGrid.empty() && wxFileExists(W8(m_set.mssGrid.c_str()))) c.mssGrid = m_set.mssGrid;
  // zéros des cartes officiels des autres pays (dossier lu une fois)
  if (m_natDir != m_set.nationalDir) {
    m_natDir = m_set.nationalDir;
    m_natList = ScanNationalDatums(m_natDir);
  }
  c.national = m_natList;
  return c;
}

void BathyView_pi::NationalChanged() {
  m_natDir = "\x01";  // relire le dossier
  SaveConfig();
  ++m_dbEpoch;
  // surfaces du zéro des cartes recalculées, sources corrigées
  if (!m_dbSources.empty() && !DbNeedsMigration()) DbUpdateDatum();
  if (m_renderer) m_renderer->Invalidate();
  if (m_dlg) m_dlg->RefreshDb();
  RequestRefresh(GetOCPNCanvasWindow());
}

bool BathyView_pi::DbNeedsMigration() const {
  for (const auto& d : m_dbSources)
    if (d.datum == (int)Datum::Legacy) return true;
  return false;
}

Datum BathyView_pi::ViewDatum() const {
  // avec la marée : hauteur d'eau = profondeur au zéro des cartes + marée
  return m_set.tideMode != 0 ? Datum::Cd : DisplayDatumOf(m_set.dispDatum);
}

wxString BathyView_pi::DatumShort() const {
  switch (ViewDatum()) {
    case Datum::Lat: return "LAT";
    case Datum::Msl: return U8("NM");
    case Datum::Ell: return U8("ell.");
    default: return U8("ZH");
  }
}

wxString BathyView_pi::DatumInfo() const {
  if (DbNeedsMigration())
    return U8("Base d'une version antérieure : profondeurs au zéro des cartes, à migrer vers le "
              "niveau moyen (bouton « Migrer la base… »).");
  const Datum vk = ViewDatum();
  const DatumConfig c = DatumCfg();
  const std::string natNames = NationalNames(c.national);
  wxString t = U8("Profondeurs affichées : ") + W8(DatumName(vk).c_str());
  if (DatumHasSurface(vk) && m_datumOrigin) {
    std::string model;
    if (vk == Datum::Ell && !c.mssGrid.empty()) {
      GeoGridFile g;
      std::string e;
      if (g.open(c.mssGrid, e)) model = g.model();
    }
    t += " (" + W8(DatumOriginText(vk, m_datumOrigin, model, natNames).c_str()) + ")";
  }
  if (m_set.tideMode != 0) t += U8(", plus la marée");
  // zéro des cartes : officiel ou approché, en clair
  if (vk == Datum::Cd && m_datumOrigin) {
    if (m_datumOrigin & kOrigNone)
      t += "\n" + U8("⚠ Zone sans zéro des cartes connu : profondeurs telles qu'importées.");
    else if (m_datumOrigin & kOrigFes)
      t += "\n" + U8("≈ Zéro approché ici (plus basse mer de la marée FES) : écart possible de quelques "
                      "décimètres avec les cartes officielles. Fichiers des pays : docs/external-data.md.");
    else
      t += "\n" + U8("✓ Zéro officiel du pays, comme sur les cartes marines.");
  }
  auto yes = [](bool b) { return b ? U8("oui") : U8("non"); };
  t += "\n" + U8("Références : BathyElli ") + yes(!c.nmFiles.empty() && !c.zhFiles.empty()) +
       U8(", FES2022 ") + yes(!c.fesAtlas.empty()) + U8(", MSS ") + yes(!c.mssGrid.empty()) +
       U8(", pays ") + (natNames.empty() ? U8("aucun") : W8(natNames.c_str()));
  return t;
}

void BathyView_pi::DatumChanged() {
  SaveConfig();
  ++m_dbEpoch;
  if (m_renderer) m_renderer->Invalidate();
  const Datum vk = ViewDatum();
  // LAT / ellipsoïde : surfaces calculées en tâche de fond sur l'emprise des sources
  if ((vk == Datum::Lat || vk == Datum::Ell) && !m_dbSources.empty() && !DbNeedsMigration()) {
    if (!DatumCfg().fesAtlas.empty() || vk == Datum::Ell)
      StartDbJob(U8("Surfaces de référence : ").ToStdString(wxConvUTF8) + DatumName(vk),
                 [vk](BathyDb& db, std::string& err, const DbProgress& prog) {
                   std::string e;
                   db.ensureDatumForSources(vk, e, prog);  // hors couverture : non décalées
                   (void)err;
                   return true;
                 });
  }
  if (m_dlg) m_dlg->RefreshDb();
  RequestRefresh(GetOCPNCanvasWindow());
}

void BathyView_pi::DbMigrate(bool ask) {
  WaitLiveJob();
  if (!DbNeedsMigration() || m_dbBusy) return;
  wxFileName bak(W8(m_set.dbFolder.c_str()), "");
  bak.AppendDir("backup_before_MSL");
  wxString dir = bak.GetPath();
  for (int k = 2; wxDirExists(dir) && k < 100; ++k) dir = bak.GetPath() + wxString::Format("_%d", k);
  long long bytes = 0;
  for (const auto& c : m_dbCells) bytes += c.bytes;
  if (ask) {
    const wxString msg = wxString::Format(
        U8("Cette base a été créée par une version antérieure de PersonalDepth : ses profondeurs sont "
           "au zéro des cartes.\n\nLes profondeurs sont désormais rangées sous le niveau moyen, pour "
           "relier toutes les références (zéro des cartes, LAT, ellipsoïde) et afficher chaque source "
           "dans la référence choisie. L'affichage au zéro des cartes reste identique.\n\nMigrer "
           "maintenant ? Les fichiers de la base (%.0f Mo) sont d'abord copiés dans :\n%s\n\nSans "
           "migration, la base reste affichée telle quelle, mais l'import est bloqué."),
        bytes / 1e6, dir);
    if (wxMessageBox(msg, "BathyView", wxYES_NO | wxICON_QUESTION) != wxYES) return;
  }
  const std::string backup = dir.ToUTF8().data();
  const DbPriority prio = (DbPriority)m_set.dbPriority;
  const std::atomic<bool>* cancel = &m_dbCancel;
  StartDbJob(U8("Migration vers le niveau moyen").ToStdString(wxConvUTF8),
             [backup, prio, cancel](BathyDb& db, std::string& err, const DbProgress& prog) {
               return db.migrate(backup, prio, err, prog, cancel);
             });
}

std::string BathyView_pi::LandMaskFile(std::string* name) const {
  std::string file, nm;
  if (!m_set.landMaskOn || !LandMask::Find(m_set.landMask, file, nm)) file.clear(), nm.clear();
  if (name) *name = nm;
  return file;
}

std::vector<std::string> BathyView_pi::ShoreFileList(const std::string& s) {
  std::vector<std::string> v;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find(';', a);
    if (b == std::string::npos) b = s.size();
    std::string f = s.substr(a, b - a);
    while (!f.empty() && std::isspace((unsigned char)f.back())) f.pop_back();
    size_t k = 0;
    while (k < f.size() && std::isspace((unsigned char)f[k])) ++k;
    if (k < f.size()) v.push_back(f.substr(k));
    a = b + 1;
  }
  return v;
}

BathyView_pi::LandCfg BathyView_pi::LandConfig() const {
  LandCfg c;
  if (!m_set.landMaskOn) return c;
  c.base = LandMaskFile();
  c.custom = ShoreFileList(m_set.shoreFiles);
  c.shore = m_set.shoreZero;
  return c;
}

// fond et traits personnels ; erreurs ajoutées à `errors` (le reste est gardé)
void BathyView_pi::OpenLand(const LandCfg& c, LandMask& m, std::string& errors) {
  std::string le;
  if (!c.base.empty() && !m.open(c.base, le)) errors += le + "\n";
  for (const std::string& f : c.custom) {
    le.clear();
    if (!m.addCustom(f, le)) errors += le + "\n";
  }
}

void BathyView_pi::DbApplyLandMask() {
  WaitLiveJob();
  if (m_dbBusy || DbNeedsMigration() || m_dbSources.empty()) return;
  const LandCfg landCfg = LandConfig();
  if (!landCfg.any()) return;
  std::vector<int64_t> ids;
  for (const auto& d : m_dbSources) ids.push_back(d.id);
  const DbPriority prio = (DbPriority)m_set.dbPriority;
  const std::atomic<bool>* cancel = &m_dbCancel;
  StartDbJob(U8("Trait de côte : interpolation retirée sur la terre").ToStdString(wxConvUTF8),
             [ids, prio, cancel, landCfg](BathyDb& db, std::string& err, const DbProgress& prog) {
               LandMask land;
               prog(0.f, pd::tr("Trait de côte"));
               std::string errors;
               OpenLand(landCfg, land, errors);
               if (!land.isOpen()) { err = errors; return false; }
               db.setLandMask(&land);
               long long removed = 0;
               if (!db.applyLandMask(ids, prio, err, prog, cancel, &removed)) return false;
               prog(1.f, std::to_string(removed) + U8(" pixel(s) retiré(s)").ToStdString(wxConvUTF8));
               return true;
             });
}

void BathyView_pi::DbUpdateDatum() {
  WaitLiveJob();
  if (m_dbBusy || DbNeedsMigration()) return;
  const DbPriority prio = (DbPriority)m_set.dbPriority;
  const std::atomic<bool>* cancel = &m_dbCancel;
  StartDbJob(U8("Mise à jour des références verticales").ToStdString(wxConvUTF8),
             [prio, cancel](BathyDb& db, std::string& err, const DbProgress& prog) {
               int changed = 0;
               if (!db.updateDatum(prio, err, prog, cancel, &changed)) return false;
               prog(1.f, std::to_string(changed) + U8(" source(s) corrigée(s)").ToStdString(wxConvUTF8));
               return true;
             });
}

// Vue de la base : reconstruite en tâche de fond quand la carte sort de la
// zone déjà préparée (marge de 50 %) ou quand le niveau de détail change
// Marée affichée : recalculée quand sa zone change (sources à l'écran, ou carte elle-même)
void BathyView_pi::CheckTideZone() {
  if (!m_set.tideMode || !m_vpValid) return;
  std::string sig;
  double zb[4];
  TideZone(zb, &sig);
  if (sig == m_tideZoneSig) return;
  m_tideZoneSig = sig;
  UpdateTide(true);
}

void BathyView_pi::UpdateView(DbViewSlot& V, DbKind kind, BathyRenderer& R) {
  const bool depth = kind == DbKind::Depth;
  const auto& sources = depth ? m_dbSources : m_imgSources;
  if (m_set.dbFolder.empty() || sources.empty() || (depth ? !BathyNeeded() : !(m_set.shown && m_set.imgShow))) {
    if (V.view || V.next) {
      R.ClearPending();
      if (V.next) {  // libérée une fois son calcul arrêté : le fil de l'interface n'attend pas
        if (V.stop) *V.stop = true;
        V.next->cancel();
        V.dying.push_back(V.next);
        V.next.reset();
      }
      V.view.reset();
      R.Invalidate();
      RequestRefresh(GetOCPNCanvasWindow());
    }
    if (depth && sources.empty()) CheckTideZone();  // sans données : marée du centre de la carte
    V.target = -1;  // couche réaffichée : vue recalculée
    return;
  }
  // vues abandonnées : libérées une fois leur calcul arrêté
  V.dying.erase(std::remove_if(V.dying.begin(), V.dying.end(),
                                     [](const LayerPtr& l) { return l->state() != BathyLayer::Loading; }),
                      V.dying.end());
  bool swapNow = V.next && V.next->state() != BathyLayer::Loading;
  if (swapNow && V.next->state() == BathyLayer::Ready && V.view && m_lastRenderGL) {
    // OpenGL : la nouvelle vue est d'abord préparée (textures, isobathes) par
    // petits lots pendant que l'actuelle reste affichée, puis la remplace
    const wxLongLong now = wxGetLocalTimeMillis();
    if (R.Pending() != V.next) {
      R.SetPending(V.next);
      V.pendingSince = now;
      RequestRefresh(GetOCPNCanvasWindow());
      swapNow = false;
    } else if (!R.PendingDone() && (now - V.pendingSince).ToDouble() < 2000) {
      swapNow = false;
    }
  }
  if (swapNow) {
    const auto st = V.next->state();
    const bool first = !V.view;
    V.view = st == BathyLayer::Ready ? V.next : nullptr;
    if (depth && st == BathyLayer::Ready) {
      const double ms = (wxGetLocalTimeMillis() - m_perfViewStart).ToDouble();
      ++m_perfViewsReady;
      m_perfViewMs += ms;
      m_perfViewMaxMs = std::max(m_perfViewMaxMs, ms);
    }
    if (V.result && st == BathyLayer::Ready) {  // zone réellement préparée
      V.quad = V.result->quad;
      for (int k = 0; k < 4; ++k) V.box[k] = V.result->box[k];
    }
    if (depth && V.originNext) m_datumOrigin = V.originNext->load();
    if (depth && m_dlg) m_dlg->RefreshDatum();
    if (R.Pending() == V.next && st == BathyLayer::Ready) {
      R.AdoptPending();  // textures déjà prêtes : pas d'à-coup
    } else {
      R.ClearPending();
      R.Invalidate();
    }
    V.next.reset();
    if (depth) ++m_set.version;
    if (depth && first && V.view && m_set.tideMode && !m_set.tideOk) UpdateTide(true);
    if (m_dlg && m_dlg->IsShown()) m_dlg->RefreshLayers();
    RequestRefresh(GetOCPNCanvasWindow());
  }
  if (!m_vpValid) return;
  if (depth) CheckTideZone();
  // niveau : un pixel de la base ≈ un pixel d'écran
  const double ppd = std::max(1e-6, m_lastPpd);
  const int target = std::max(kDbMinLevel, std::min(kDbMaxLevel,
                              (int)std::lround(std::log2(ppd * 360.0 / kTileSize))));
  const double* v = m_vpBox;
  // Écran (carte tournée comprise) encore dans la zone préparée ?
  bool inside;
  if (m_vpQuadOk && V.hasQuad) {
    inside = true;
    for (int k = 0; k < 4 && inside; ++k) inside = V.quad.contains(m_vpQuad.x[k], m_vpQuad.y[k]);
  } else {
    inside = !V.hasQuad && v[0] >= V.box[0] && v[1] <= V.box[1] &&
             v[2] >= V.box[2] && v[3] <= V.box[3];
  }
  const Datum vk = depth ? ViewDatum() : Datum::Free;
  const unsigned epoch = depth ? m_dbEpoch : m_imgEpoch;
  if (inside && target == V.target && V.epoch == epoch && V.datum == (int)vk) return;
  if (m_dbBusy) return;  // la base est en cours de modification
  // Vue en cours de calcul devenue inutile (zoom, déplacement) : arrêtée tout
  // de suite plutôt que d'enchaîner des vues périmées (latence au zoom)
  if (V.next) {
    if (V.stop) *V.stop = true;
    V.next->cancel();
    if (R.Pending() == V.next) R.ClearPending();
    if (depth) ++m_perfViewsCancelled;
    V.dying.push_back(V.next);
    V.next.reset();
  }
  // Marge autour de l'écran pour suivre un déplacement sans recharger. Carte
  // tournée : seules les cellules de l'écran tourné (et de sa marge) sont
  // calculées, pas tout le rectangle qui l'englobe ; la marge est réduite
  // (jusqu'à 10 %) pour que la vue reste au niveau visé dans le budget.
  static constexpr size_t kViewCells = 4000000;
  // Écran + marge m : coins écartés du centre de (1 + 2m)
  using Prep = DbViewPrep;
  auto expand = [](const ViewQuad& sq, double m, Prep& r) {
    double cx = 0, cy = 0;
    for (int k = 0; k < 4; ++k) { cx += 0.25 * sq.x[k]; cy += 0.25 * sq.y[k]; }
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    for (int k = 0; k < 4; ++k) {
      r.quad.x[k] = cx + (sq.x[k] - cx) * (1 + 2 * m);
      r.quad.y[k] = cy + (sq.y[k] - cy) * (1 + 2 * m);
      x0 = std::min(x0, r.quad.x[k]); x1 = std::max(x1, r.quad.x[k]);
      y0 = std::min(y0, r.quad.y[k]); y1 = std::max(y1, r.quad.y[k]);
    }
    auto latOf = [](double my) { return std::atan(std::sinh(my * M_PI / 180.0)) * 180.0 / M_PI; };
    r.box[0] = x0; r.box[1] = x1; r.box[2] = latOf(y0); r.box[3] = latOf(y1);
  };
  const bool useQuad = m_vpQuadOk;
  const ViewQuad screen = m_vpQuad;
  Prep prov;  // zone prise en compte pendant le calcul (marge minimale)
  if (useQuad) {
    expand(screen, 0.1, prov);
  } else {
    const double w = v[1] - v[0], h = v[3] - v[2];
    prov.box[0] = v[0] - 0.5 * w; prov.box[1] = v[1] + 0.5 * w;
    prov.box[2] = v[2] - 0.5 * h; prov.box[3] = v[3] + 0.5 * h;
  }
  // zone réellement préparée, connue du calcul (marge selon le niveau des données)
  auto result = std::make_shared<Prep>(prov);
  LayerParams p;
  p.label = U8(depth ? "Base de bathymétrie" : "Base d'imagerie").ToStdString(wxConvUTF8);
  p.useCache = false;
  p.exaggeration = m_set.exaggeration;
  p.shadeSmooth = m_set.shadeSmooth;
  auto stop = std::make_shared<std::atomic<bool>>(false);
  p.stop = stop.get();
  const std::string folder = m_set.dbFolder;
  const std::set<std::string> hidden = m_set.dbHidden;
  const bool skipInterp = depth && !m_set.interpShow;
  auto origin = std::make_shared<std::atomic<int>>(0);
  p.custom = [folder, hidden, kind, target, skipInterp, vk, origin, stop, useQuad, screen, result, expand](
                 PointCloud& pc, double& dl, double& dt, std::vector<int64_t>& src,
                 std::vector<uint8_t>& interp, std::string& err) {
    BathyDb db;
    int used = 0, org = 0;
    if (!db.open(folder, err, 0, kind)) return false;
    db.setHiddenCells(hidden);
    Prep r = *result;
    if (useQuad) {
      // Marge la plus large qui garde la vue au niveau visé, plafonné par le
      // niveau des données (zoom au-delà de leur résolution : marge pleine,
      // moins de rechargements en faisant glisser la carte)
      const int zmax = db.maxMergedLevel(r.box[0], r.box[1], r.box[2], r.box[3]);
      const int eff = std::max(kDbMinLevel, std::min(target, zmax));
      const double d = 360.0 / std::ldexp((double)kTileSize, eff);
      const double cs = screen.area() / (d * d);
      auto marginFor = [](double c) { return 0.5 * (std::sqrt(0.95 * kViewCells / c) - 1.0); };
      double m = marginFor(cs);
      if (m < 0.1) m = marginFor(cs / 4);  // l'écran seul dépasse : un niveau plus bas
      expand(screen, std::max(0.1, std::min(0.5, m)), r);
    }
    const bool ok = db.buildView(r.box[0], r.box[1], r.box[2], r.box[3], target, kViewCells, pc, dl, dt, used,
                                 err, stop.get(), &src, &interp, skipInterp, vk, &org,
                                 useQuad ? &r.quad : nullptr);
    *result = r;  // lu après la fin du calcul seulement
    *origin = org;
    return ok;
  };
  for (int k = 0; k < 4; ++k) V.box[k] = prov.box[k];
  V.quad = prov.quad;
  V.hasQuad = useQuad;
  V.result = result;
  V.stop = stop;
  V.target = target;
  V.epoch = epoch;
  V.datum = (int)vk;
  V.originNext = origin;
  V.next = std::make_shared<BathyLayer>(p);
  V.next->startLoad();
  if (depth) {
    ++m_perfViewsStarted;
    m_perfViewStart = wxGetLocalTimeMillis();
  }
}

void BathyView_pi::UpdateDbView() {
  UpdateView(m_vd, DbKind::Depth, *m_renderer);
  UpdateView(m_vi, DbKind::Imagery, *m_imgRenderer);
  UpdateRejected();
}

void BathyView_pi::ResetView(DbViewSlot& V, BathyRenderer* R) {
  if (V.stop) *V.stop = true;
  if (V.next) V.next->cancel();
  if (R) R->ClearPending();
  V.next.reset();
  V.dying.clear();
  V.view.reset();
}

// ======================================================= palette automatique
void BathyView_pi::AutoPaletteChanged() {
  SaveConfig();
  UpdateAutoPalette(true);
}

void BathyView_pi::SetAutoPalette(bool on) {
  DisplaySettings& s = m_set;
  if (s.autoPalette == on) return;
  // couleurs de référence : celles de la palette affichée (préréglage ou seuils
  // modifiés en manuel depuis le dernier passage en automatique)
  if (on && (s.autoBase.empty() || !s.autoBaseFresh)) s.autoBase = s.ramp.serialize();
  s.autoBaseFresh = true;
  s.autoPalette = on;
  AutoPaletteChanged();
  ColorsChanged();
  if (m_dlg) m_dlg->RefreshPalette();
}

void BathyView_pi::ApplyPreset(const std::string& name) {
  DisplaySettings& s = m_set;
  ColorRamp& r = s.ramp;
  ColorRamp p;
  if (name.rfind("file:", 0) == 0) {  // palette du dossier de l'utilisateur
    std::string err;
    if (!p.loadCPT(name.substr(5), err)) {
      wxMessageBox(U8(err.c_str()), "BathyView", wxOK | wxICON_WARNING);
      return;
    }
  } else {
    p = ColorRamp::Preset(name);
  }
  if (name == ColorRamp::kEncName) {  // isobathes des cartes vectorielles d'OpenCPN
    float sh, sa, de;
    EncContours(sh, sa, de);
    p = ColorRamp::EncPreset(sh, sa, de);
    if (s.autoPalette) {  // paliers fixés par OpenCPN : mode automatique coupé
      s.autoPalette = false;
      AutoPaletteChanged();
    }
  }
  s.autoBase = p.serialize();  // couleurs reprises au passage en automatique
  s.autoBaseFresh = true;
  if (s.autoPalette) {  // automatique : nouvelles couleurs, mêmes seuils calculés
    r.mode = p.mode;
    AutoPaletteChanged();
  } else {
    r.stops = p.stops;
    r.mode = p.mode;
    if (p.safetyOn) { r.safetyOn = true; r.safetyDepth = p.safetyDepth; r.safetyColor = p.safetyColor; }
  }
  ColorsChanged();
  if (m_dlg) { m_dlg->SelectPreset(name); m_dlg->RefreshPalette(); }
}

// ------------------------------------------------------ bandeau de palette
bool BathyView_pi::MouseEventHook(wxMouseEvent& e) {
  if (m_editState == 1) return EditMouse(e);  // tracé d'une zone (T20) : le bandeau attend
  if (!m_bannerDrag && m_bannerDown == BannerHit::NoPart && SeabedLegendMouse(e)) return true;
  if (!m_set.banner || !m_renderer) return false;
  const BannerHit& h = m_renderer->Banner();
  if (!h.valid) return false;
  const bool button = e.ButtonDown() || e.ButtonUp() || e.ButtonDClick() ||
                      e.GetEventType() == wxEVT_MOUSEWHEEL;
  const bool pressed = m_bannerDown != BannerHit::NoPart || m_bannerDrag;
  if (!button && !(pressed && (e.Dragging() || e.Moving()))) return false;
  if (DrawLayers().empty() && ImgLayers().empty()) { m_renderer->HideBanner(); return false; }  // rien d'affiché
  // coordonnées souris (points) -> pixels du point de vue (écrans haute densité)
  wxWindow* win = wxDynamicCast(e.GetEventObject(), wxWindow);
  double k = 1.0;
  if (win && win->GetClientSize().x > 0 && h.pixW > 0) {
    k = (double)h.pixW / win->GetClientSize().x;
    if (std::fabs(k - 1.0) < 0.05) k = 1.0;
  }
  const wxPoint p((int)std::lround(e.GetX() * k), (int)std::lround(e.GetY() * k));

  // Déplacement du bandeau : appui dessus puis glisser (sauf position verrouillée)
  if (pressed && (e.Dragging() || e.Moving() || e.LeftUp())) {
    if (!m_bannerDrag && !e.LeftIsDown() && !e.LeftUp()) {  // bouton relâché hors du canevas
      m_bannerDown = BannerHit::NoPart;
      return false;
    }
    if (!m_bannerDrag && e.Dragging() && !m_set.bannerLock &&
        (std::abs(p.x - m_bannerDownPt.x) > 4 || std::abs(p.y - m_bannerDownPt.y) > 4))
      m_bannerDrag = true;
    if (m_bannerDrag) {
      const int W = h.pixW > 0 ? h.pixW : 1, H = std::max(1, h.pixH);
      const double cx = p.x - m_bannerGrab.x + h.box.width / 2.0;
      const double cy = p.y - m_bannerGrab.y + h.box.height / 2.0;
      m_set.bannerFx = (float)std::min(1.0, std::max(0.0, cx / W));
      m_set.bannerFy = (float)std::min(1.0, std::max(0.0, cy / H));
      m_set.bannerPos = 3;
      if (e.LeftUp() || !e.LeftIsDown()) {  // fin du déplacement
        m_bannerDrag = false;
        m_bannerDown = BannerHit::NoPart;
        SaveConfig();
        if (m_dlg) m_dlg->RefreshPalette();
      }
      RequestRefresh(GetOCPNCanvasWindow());
      return true;
    }
    if (!e.LeftUp()) return true;  // bouton tenu sur le bandeau : la carte ne bouge pas
  }
  const int part = h.PartAt(p);
  if (part == BannerHit::NoPart) {
    m_bannerDown = BannerHit::NoPart;
    return false;
  }
  if (e.LeftDown()) {
    m_bannerDownPt = p;
    m_bannerGrab = wxPoint(p.x - h.box.x, p.y - h.box.y);
  }
  // Action au relâchement du bouton (comme un bouton classique) : sous Windows,
  // OpenCPN capture la souris à l'appui ; ouvrir un menu ou une fenêtre à ce
  // moment-là laissait la carte « bouton enfoncé » (elle suivait la souris).
  if (e.LeftDown()) m_bannerDown = part;
  if (e.LeftUp()) {
    const bool same = (m_bannerDown == part);
    m_bannerDown = BannerHit::NoPart;
    if (same) {
      const wxPoint pos = e.GetPosition();
      if (m_events) m_events->CallAfter([this, part, win, pos] { BannerClick(part, win, pos); });
    }
  }
  return true;  // le clic sur le bandeau ne déplace pas la carte
}

void BathyView_pi::BannerClick(int part, wxWindow* win, wxPoint pos) {
  if (!win) win = GetOCPNCanvasWindow();
  if (win && win->HasCapture()) win->ReleaseMouse();  // par sécurité
  switch (part) {
    case BannerHit::Mode:
      SetAutoPalette(!m_set.autoPalette);
      break;
    case BannerHit::Orient:  // rampe horizontale / verticale
      m_set.bannerVertical = !m_set.bannerVertical;
      SaveConfig();
      RequestRefresh(GetOCPNCanvasWindow());
      break;
    case BannerHit::Source:
      m_set.autoSource = m_set.autoSource == 1 ? 0 : 1;
      AutoPaletteChanged();
      ColorsChanged();
      if (m_dlg) m_dlg->RefreshPalette();
      break;
    case BannerHit::Min:
    case BannerHit::Max:
      BannerRange(part == BannerHit::Min, win);
      break;
    case BannerHit::Bar: {
      wxMenu menu;
      const auto list = PaletteList();
      for (size_t k = 0; k < list.size(); ++k) {
        if (k == 1) menu.AppendSeparator();  // ENC (S-52), puis palettes du dossier
        menu.Append(10000 + (int)k, list[k].label);
      }
      const int id = win->GetPopupMenuSelectionFromUser(menu, pos);
      if (id >= 10000 && id < 10000 + (int)list.size()) ApplyPreset(list[id - 10000].key);
      break;
    }
    // ---- imagerie
    case BannerHit::ImgMode:
      m_set.imgAuto = !m_set.imgAuto;
      UpdateImgAuto(true);
      ImageryChanged();
      break;
    case BannerHit::ImgSource:
      m_set.imgAutoSource = m_set.imgAutoSource == 1 ? 0 : 1;
      UpdateImgAuto(true);
      ImageryChanged();
      break;
    case BannerHit::ImgMin:
    case BannerHit::ImgMax: {
      const bool isMin = part == BannerHit::ImgMin;
      const int cur = isMin ? m_set.imgMin : m_set.imgMax;
      const wxString def = wxString::Format("%d", cur);
      wxString txt = wxGetTextFromUser(isMin ? U8("Imagerie : noir à (en pour cent de l'étirement de chaque image, 0 – 99)")
                                             : U8("Imagerie : blanc à (en pour cent de l'étirement de chaque image, 1 – 100)"),
                                       U8("Imagerie"), def, win);
      txt.Trim(true).Trim(false);
      long v;
      if (txt.empty() || txt.IsSameAs(def) || !txt.ToLong(&v)) break;
      if (isMin) m_set.imgMin = (int)std::max(0L, std::min(99L, v));
      else m_set.imgMax = (int)std::max(1L, std::min(100L, v));
      if (m_set.imgMax <= m_set.imgMin) {  // bornes croisées : l'autre suit
        if (isMin) m_set.imgMax = std::min(100, m_set.imgMin + 1);
        else m_set.imgMin = std::max(0, m_set.imgMax - 1);
      }
      m_set.imgAuto = false;  // borne saisie : contraste manuel
      ImageryChanged();
      break;
    }
    case BannerHit::ImgBar: {
      wxMenu menu;
      const char* pal[] = {"Niveaux de gris", "Cuivre", "Sépia"};
      for (int k = 0; k < 3; ++k) menu.AppendRadioItem(10000 + k, U8(pal[k]))->Check(m_set.imgPalette == k);
      menu.AppendSeparator();
      menu.AppendCheckItem(10010, U8("Inverser (réflectivité forte en sombre)"))->Check(m_set.imgInvert);
      const int id = win->GetPopupMenuSelectionFromUser(menu, pos);
      if (id >= 10000 && id < 10003) m_set.imgPalette = id - 10000;
      else if (id == 10010) m_set.imgInvert = !m_set.imgInvert;
      else break;
      ImageryChanged();
      break;
    }
    case BannerHit::ChartMenu:  // isobathes et sondes
      BannerChartMenu(win, pos);
      break;
    case BannerHit::Gear:
      ShowPanel();
      break;
    default:
      break;
  }
}

// Isobathes / sondes changées depuis le bandeau
void BathyView_pi::ChartTextChanged(bool contours) {
  if (contours) ++m_set.contourVersion;  // isobathes recalculées
  ViewChanged();
  if (m_dlg) m_dlg->RefreshPalette();
}

// Menu de l'icône isobathes du bandeau : affichage des isobathes, seuils de
// la palette ou intervalle régulier (valeurs rondes dans l'unité affichée, ou
// saisie), affichage des sondes ; les autres réglages restent dans le panneau
void BathyView_pi::BannerChartMenu(wxWindow* win, wxPoint pos) {
  DisplaySettings& s = m_set;
  const float k = s.depthK > 0 ? s.depthK : 1.f;
  const std::vector<double> vals = k > 1.5f ? std::vector<double>{1, 2, 5, 10, 20, 50, 100}
                                            : std::vector<double>{0.5, 1, 2, 5, 10, 20, 50};
  const double cur = s.contourStep * k;
  enum { kOn = 9980, kPal, kOther, kSound, kPanel, kVal = 10000 };
  wxMenu menu;
  menu.AppendCheckItem(kOn, U8("Isobathes"))->Check(s.contours);
  menu.AppendSeparator();
  menu.AppendRadioItem(kPal, U8("Seuils de la palette"))->Check(s.contourMode == 1);
  bool found = false;
  for (size_t i = 0; i < vals.size(); ++i) {
    const bool on = s.contourMode == 0 && std::fabs(cur - vals[i]) < 1e-3;
    found = found || on;
    menu.AppendRadioItem(kVal + (int)i, wxString::Format(U8("Intervalle %g %s"), vals[i], s.depthUnit))->Check(on);
  }
  wxString other = U8("Autre intervalle…");
  if (s.contourMode == 0 && !found) other = wxString::Format(U8("Autre intervalle (%g %s)…"),
                                                             std::round(cur * 100.0) / 100.0, s.depthUnit);
  menu.AppendRadioItem(kOther, other)->Check(s.contourMode == 0 && !found);
  menu.AppendSeparator();
  menu.AppendCheckItem(kSound, U8("Sondes"))->Check(s.soundings);
  menu.AppendSeparator();
  menu.Append(kPanel, U8("Réglages des isobathes et des sondes…"));
  const int id = win->GetPopupMenuSelectionFromUser(menu, pos);
  if (id == kOn) {
    s.contours = !s.contours;
    ChartTextChanged(true);
  } else if (id == kSound) {
    s.soundings = !s.soundings;
    ChartTextChanged(false);
  } else if (id == kPal) {
    s.contourMode = 1;
    s.contours = true;
    ChartTextChanged(true);
  } else if (id >= kVal && id < kVal + (int)vals.size()) {
    s.contourStep = (float)(vals[id - kVal] / k);
    s.contourMode = 0;
    s.contours = true;
    ChartTextChanged(true);
  } else if (id == kOther) {
    const wxString def = wxString::Format("%g", std::round(cur * 100.0) / 100.0);
    wxString txt = wxGetTextFromUser(U8("Intervalle des isobathes") + " (" + s.depthUnit + ")", U8("Isobathes"), def, win);
    txt.Trim(true).Trim(false);
    txt.Replace(",", ".");
    double v = 0;
    if (txt.empty() || !txt.ToCDouble(&v) || !(v > 0)) return;
    s.contourStep = (float)std::max(0.01, v / k);
    s.contourMode = 0;
    s.contours = true;
    ChartTextChanged(true);
  } else if (id == kPanel) {
    ShowPanel(2);  // onglet Affichage
  }
}

// Saisie d'une borne de la palette. Automatique : borne imposée (vide = calculée) ;
// manuel : les seuils sont étirés linéairement sur la nouvelle plage.
void BathyView_pi::BannerRange(bool isMin, wxWindow* win) {
  DisplaySettings& s = m_set;
  auto& st = s.ramp.stops;
  if (st.empty()) return;
  const float k = s.depthK > 0 ? s.depthK : 1.f;
  const float lo = st.front().depth, hi = st.back().depth;
  const float cur = isMin ? lo : hi;
  wxString msg = isMin ? U8("Profondeur minimale de la palette") : U8("Profondeur maximale de la palette");
  msg += " (" + s.depthUnit + ")";
  if (s.autoPalette) msg += U8("\n(vide = valeur calculée d'après les données)");
  const wxString def = wxString::Format("%g", std::round(cur * k * 100.0) / 100.0);
  wxString txt = wxGetTextFromUser(msg, U8("Palette"), def, win);
  if (txt.IsSameAs(def)) return;
  txt.Trim(true).Trim(false);
  txt.Replace(",", ".");
  if (txt.empty()) {
    if (!s.autoPalette) return;  // annulé
    (isMin ? s.autoMinOn : s.autoMaxOn) = false;
    AutoPaletteChanged();
    ColorsChanged();
    if (m_dlg) m_dlg->RefreshPalette();
    return;
  }
  double v;
  if (!txt.ToCDouble(&v)) {
    wxMessageBox(U8("Valeur numérique attendue."), U8("Palette"), wxOK | wxICON_WARNING, win);
    return;
  }
  const float m = (float)(v / k);
  const float nlo = isMin ? m : lo, nhi = isMin ? hi : m;
  if (!(nhi > nlo)) {
    wxMessageBox(U8("La profondeur minimale doit être inférieure à la maximale."), U8("Palette"),
                 wxOK | wxICON_WARNING, win);
    return;
  }
  if (s.autoPalette) {
    if (isMin) { s.autoMinOn = true; s.autoMin = m; }
    else { s.autoMaxOn = true; s.autoMax = m; }
    AutoPaletteChanged();
  } else if (hi > lo) {
    for (auto& c : st) c.depth = std::round((nlo + (c.depth - lo) * (nhi - nlo) / (hi - lo)) * 100.f) / 100.f;
  } else {
    st.front().depth = nlo;
    if (st.size() > 1) st.back().depth = nhi;
  }
  ColorsChanged();
  if (m_dlg) m_dlg->RefreshPalette();
}

// Seuils recalculés d'après les profondeurs du moment (sonde ZH + marée) :
// toutes les données (base + couches) ou la seule zone affichée
wxString BathyView_pi::AutoPaletteInfo() const {
  const DisplaySettings& s = m_set;
  if (!s.autoPalette || !m_autoSum.ok) return wxString();
  const float k = s.depthK > 0 ? s.depthK : 1.f;
  return wxString::Format(U8("Automatique : %d seuils de %.1f à %.1f %s (%s%s)"), m_autoSum.n, m_autoSum.lo * k,
                          m_autoSum.hi * k, s.depthUnit,
                          s.autoSource == 1 ? U8("zone affichée") : U8("toutes les données"),
                          s.autoMinOn || s.autoMaxOn ? U8(", bornes imposées") : wxString());
}

void BathyView_pi::UpdateAutoPalette(bool force) {
  DisplaySettings& s = m_set;
  if (!s.autoPalette) { m_autoSum = AutoSummary(); m_autoKey.clear(); return; }
  float lo = 1e30f, hi = -1e30f;
  const auto layers = DrawLayers();
  if (s.autoSource == 1) {
    if (!m_vpValid) return;
    const double* v = m_vpBox;
    for (const auto& l : layers) {
      if (!l->visible || l->state() != BathyLayer::Ready) continue;
      // niveau grossier : ~4 px d'écran par cellule suffisent pour min / max
      const GridLevel& g = l->grid.levels[l->grid.levelFor(m_lastPpd, 4.0)];
      const int i0 = std::max(0, (int)std::floor((v[0] - g.lonW) / g.dlon));
      const int i1 = std::min(g.nx - 1, (int)std::floor((v[1] - g.lonW) / g.dlon));
      const int j0 = std::max(0, (int)std::floor((g.latN - v[3]) / g.dlat));
      const int j1 = std::min(g.ny - 1, (int)std::floor((g.latN - v[2]) / g.dlat));
      for (int j = j0; j <= j1; ++j)
        for (int i = i0; i <= i1; ++i) {
          const float z = g.at(i, j);
          if (std::isnan(z)) continue;
          lo = std::min(lo, z);
          hi = std::max(hi, z);
        }
    }
  } else {
    for (const auto& l : m_layers)
      if (l->visible && l->state() == BathyLayer::Ready) {
        lo = std::min(lo, l->grid.zMin);
        hi = std::max(hi, l->grid.zMax);
      }
    for (const auto& d : m_dbSources)
      if (d.visible) {
        const float off = SourceDisplayOffset(d);  // rangées sous le NM -> référence affichée
        lo = std::min(lo, d.zmin - off);
        hi = std::max(hi, d.zmax - off);
      }
  }
  if (lo <= hi && s.tideOk && s.tide) {  // profondeurs du moment
    lo += s.tide->gridded() ? s.tide->hMin : s.tide->h0;
    hi += s.tide->gridded() ? s.tide->hMax : s.tide->h0;
  }
  // sondes du direct affichées (déjà sous la surface du moment : pas de marée ajoutée) ; rejetées exclues ;
  // zone affichée : seulement celles de l'écran
  if (m_set.liveOn && m_set.liveShow) {
    const bool zone = s.autoSource == 1;
    if (!zone || m_vpValid) {
      for (const auto& p : m_livePts) {
        if (p.state() >= 2) continue;
        if (zone && (p.lon < m_vpBox[0] || p.lon > m_vpBox[1] || p.lat < m_vpBox[2] || p.lat > m_vpBox[3])) continue;
        lo = std::min(lo, p.z);
        hi = std::max(hi, p.z);
      }
    }
  }
  if (lo > hi) return;  // rien à afficher pour l'instant
  // arrondi au décimètre : pas de recalcul pour un simple déplacement
  lo = std::floor(lo * 10.f) / 10.f;
  hi = std::ceil(hi * 10.f) / 10.f;
  const float dataLo = lo;
  // bornes imposées : la palette ne couvre que [min, max] ; au-delà, couleur
  // du premier ou du dernier seuil (ex. min = 0 : palette sur la seule bathymétrie)
  if (s.autoMinOn) lo = s.autoMin;
  if (s.autoMaxOn) hi = s.autoMax;
  if (!(hi > lo)) hi = lo + 1.f;
  char key[256];
  std::snprintf(key, sizeof key, "%.1f %.1f %.1f %d %d %d %zu %.4f", lo, hi, dataLo, s.autoCount,
                s.autoNice ? 1 : 0, s.autoSource, std::hash<std::string>()(s.autoBase), s.depthK);
  if (!force && key == m_autoKey) return;
  m_autoKey = key;
  ColorRamp base;
  if (s.autoBase.empty() || !base.deserialize(s.autoBase)) base = ColorRamp::Preset("TimeZero PBG (bleus)");
  // seuils ronds dans l'unité affichée (m ou ft), ramenés en mètres
  const float k = s.depthK > 0 ? s.depthK : 1.f;
  ColorRamp r = AutoRamp(base, s.ramp, lo * k, hi * k, s.autoCount, s.autoNice);
  for (auto& st : r.stops) st.depth /= k;
  if (r.safetyOn) r.safetyDepth = s.ramp.safetyDepth;
  // estran sous la borne minimale : couleur « terre » de la palette de référence
  // (celle la plus proche de 0), si elle en a une
  const ColorStop* land = nullptr;
  for (const auto& c : base.stops)
    if (c.depth < 0 && (!land || c.depth > land->depth)) land = &c;
  if (land && !r.stops.empty() && r.stops.front().depth >= 0 && r.stops.front().depth <= 0.5f &&
      dataLo < r.stops.front().depth) {
    r.stops.insert(r.stops.begin(), ColorStop{r.stops.front().depth - 0.01f, land->rgba});
  }
  m_autoSum.ok = true;
  m_autoSum.n = (int)r.stops.size();
  m_autoSum.lo = lo;
  m_autoSum.hi = hi;
  if (r.stops.size() >= 2 && !(r == s.ramp)) {
    s.ramp = r;
    ++s.version;
    RequestRefresh(GetOCPNCanvasWindow());
  }
  if (m_dlg) m_dlg->RefreshPalette();
}

// Centre la carte sur l'emprise des sources choisies
void BathyView_pi::DbZoomTo(const std::vector<int64_t>& ids) {
  double lo0 = 1e9, lo1 = -1e9, la0 = 1e9, la1 = -1e9;
  for (const auto& d : m_dbSources)
    if (std::find(ids.begin(), ids.end(), d.id) != ids.end()) {
      lo0 = std::min(lo0, d.lonMin); lo1 = std::max(lo1, d.lonMax);
      la0 = std::min(la0, d.latMin); la1 = std::max(la1, d.latMax);
    }
  if (lo0 > lo1) return;
  const double lat = 0.5 * (la0 + la1), lon = 0.5 * (lo0 + lo1);
  const double wm = (lo1 - lo0) * 111320.0 * std::cos(lat * M_PI / 180.0), hm = (la1 - la0) * 110540.0;
  wxWindow* cv = GetOCPNCanvasWindow();
  const wxSize sz = cv ? cv->GetClientSize() : wxSize(1000, 800);
  JumpToPosition(lat, lon, 0.9 * std::min(sz.x / std::max(wm, 1.0), sz.y / std::max(hm, 1.0)));
}

// ================================================================ imagerie
std::vector<LayerPtr> BathyView_pi::ImgLayers() const {
  std::vector<LayerPtr> v;
  if (m_set.shown && m_set.imgShow && m_vi.view && m_vi.view->state() == BathyLayer::Ready) v.push_back(m_vi.view);
  return v;
}

// Palette de l'imagerie : valeur étirée (0 – 1 entre les 2 % et 98 % de chaque
// source) -> niveau de gris (ou teinte) ; bornes du contraste, gamma, inversion
ColorRamp ImageryRamp(const DisplaySettings& s) {
  ColorRamp r;
  r.mode = ColorRamp::Mode::Continuous;
  float lo = std::max(0, std::min(99, s.imgMin)) / 100.f;
  float hi = std::max(1, std::min(100, s.imgMax)) / 100.f;
  if (hi < lo + 0.01f) hi = lo + 0.01f;
  const float g = std::max(0.1f, std::min(5.f, s.imgGamma));
  const int n = 32;
  for (int k = 0; k <= n; ++k) {
    const float t = (float)k / n;
    float v = std::pow(t, 1.f / g);
    if (s.imgInvert) v = 1.f - v;
    float R, G, B;
    switch (s.imgPalette) {
      case 1:  // cuivre (rendu « sonar » des mosaïques)
        R = std::min(1.f, v * 1.25f); G = v * 0.78f; B = v * 0.5f;
        break;
      case 2: {  // sépia
        R = 0.08f + 0.92f * v; G = 0.06f + 0.88f * v; B = 0.04f + 0.74f * v;
        break;
      }
      default:
        R = G = B = v;
    }
    r.stops.push_back({lo + (hi - lo) * t, RGBA((int)std::lround(R * 255), (int)std::lround(G * 255),
                                                (int)std::lround(B * 255))});
  }
  return r;
}

namespace {
std::string ParamValue(const std::string& params, const std::string& key);  // plus bas
}

// Couches « Nature du fond » (T19i) visibles dans la vue
std::vector<const DbSource*> BathyView_pi::SeabedSources() const {
  std::vector<const DbSource*> v;
  if (ImgLayers().empty()) return v;
  const double* b = m_vpBox;
  for (const auto& d : m_imgSources)
    if (d.visible && pd::IsClassesSource(d) &&
        (!m_vpValid || (d.lonMin <= b[1] && d.lonMax >= b[0] && d.latMin <= b[3] && d.latMax >= b[2])))
      v.push_back(&d);
  return v;
}

// Nom d'une classe : celui donné dans HydroBridge, sinon « Classe n »
static std::string SeabedClassName(const DbSource& d, int n) {
  if (n < 1 || n > bathycore::c2::kSeabedColors) return pd::tr("Indéterminé");
  const std::string s = ParamValue(d.params, "class" + std::to_string(n));
  return s.empty() ? std::string(pd::tr("Classe")) + " " + std::to_string(n) : s;
}
static uint32_t SeabedRgba(int n) {
  const uint32_t c = bathycore::c2::SeabedColor(n);
  return pd::DimClass(RGBA((int)(c >> 16), (int)(c >> 8 & 255), (int)(c & 255)));  // carte et légende
}

void BathyView_pi::RenderSeabedLegend(wxDC* dc, PlugIn_ViewPort* vp) {
  BathyRenderer::ClassLegends brief, full;
  m_renderer->HideClassLegend();
  const auto sources = SeabedSources();
  for (const DbSource* d : sources) {
    BathyRenderer::ClassLegend l;
    const std::string dev = ParamValue(d->params, "device");
    l.title = U8("Nature du fond") + (dev.empty() ? wxString() : U8(" · ") + wxString::FromUTF8(dev.c_str())) +
              (pd::IsSimulatedSource(*d) ? U8(" · SIMULATION") : wxString());
    const int n = std::min(bathycore::c2::kSeabedColors, std::atoi(ParamValue(d->params, "classes").c_str()));
    for (int k = 1; k <= n; ++k) l.rows.emplace_back(SeabedRgba(k), wxString::FromUTF8(SeabedClassName(*d, k).c_str()));
    l.rows.emplace_back(SeabedRgba(255), wxString::Format(U8("Indéterminé (%s %% des mailles)"),
                                                          ParamValue(d->params, "undetermined")));
    BathyRenderer::ClassLegend c = l;  // compacte : l'appareil seulement s'il faut distinguer plusieurs couches
    if (sources.size() < 2)
      c.title = U8("Nature du fond") + (pd::IsSimulatedSource(*d) ? U8(" · SIMULATION") : wxString());
    c.rows.back().second = U8("Indéterminé");
    brief.legends.push_back(std::move(c));
    full.legends.push_back(std::move(l));
    if (full.legends.size() == 3) break;
  }
  if (full.legends.empty()) {
    m_legendOpen = m_legendDown = m_legendDrag = false;
    return;
  }
  brief.note = U8("Classes d'écho, non vérifiées");
  full.note = U8("Classes d'écho, non vérifiées : ce n'est pas une nature de fond. À confirmer par un prélèvement ou une image.");
  if (sources.size() > 1) {
    bool same = true;  // même appareil : ce sont deux sessions, classées séparément
    for (const DbSource* d : sources) same = same && ParamValue(d->params, "device") == ParamValue(sources[0]->params, "device");
    const wxString why = same ? U8("Classes non comparables : sessions différentes")
                              : U8("Classes non comparables : appareil ou portée différents");
    for (wxString* n : {&brief.note, &full.note}) *n = why + ". " + *n;
  }
  BathyRenderer::ClassLegendPlace at;
  at.fx = m_set.legendFx;
  at.fy = m_set.legendFy;
  const wxWindow* canvas = GetOCPNCanvasWindow();  // souris sortie du canevas : OpenCPN ne le dit pas
  if (m_legendOpen && !m_legendDown && canvas && !canvas->GetScreenRect().Contains(wxGetMousePosition())) m_legendOpen = false;
  at.open = m_legendOpen && !m_legendDrag;
  m_renderer->RenderClassLegend(dc, vp, brief, full, at, m_set.fontSize);
}

// Légende des classes de fond (Q74) : détails au survol ; se déplace en la faisant glisser. OpenCPN ne
// transmet pas les doubles clics, et envoie en retard le relâchement d'un simple clic (m_legendUpDue)
bool BathyView_pi::SeabedLegendMouse(wxMouseEvent& e) {
  const auto redraw = [] { RequestRefresh(GetOCPNCanvasWindow()); };
  if (!m_renderer || !m_renderer->LegendHit().valid || SeabedSources().empty()) {
    m_legendOpen = m_legendDown = m_legendDrag = false;
    return false;
  }
  const BathyRenderer::ClassLegendHit& h = m_renderer->LegendHit();
  wxWindow* win = wxDynamicCast(e.GetEventObject(), wxWindow);
  double k = 1.0;  // points de la souris -> pixels du point de vue
  if (win && win->GetClientSize().x > 0 && h.pixW > 0) {
    k = (double)h.pixW / win->GetClientSize().x;
    if (std::fabs(k - 1.0) < 0.05) k = 1.0;
  }
  const wxPoint p((int)std::lround(e.GetX() * k), (int)std::lround(e.GetY() * k));
  if (e.LeftDown()) m_legendUpDue = false;
  if (m_legendDown) {
    if (!e.LeftIsDown() && !e.LeftUp()) {  // bouton relâché hors du canevas
      if (m_legendDrag) SaveConfig();
      m_legendDown = m_legendDrag = false;
    } else {
      if (!m_legendDrag && e.Dragging() && (std::abs(p.x - m_legendDownPt.x) > 4 || std::abs(p.y - m_legendDownPt.y) > 4))
        m_legendDrag = true;
      if (m_legendDrag) {  // la légende compacte reste entière dans le canevas
        const auto part = [](int at, int size, int all) {
          const double half = std::min(0.5, size / 2.0 / std::max(1, all));
          return (float)std::min(1.0 - half, std::max(half, (double)at / std::max(1, all)));
        };
        m_set.legendFx = part(p.x - m_legendGrab.x, h.brief.width, h.pixW);
        m_set.legendFy = part(p.y - m_legendGrab.y, h.brief.height, h.pixH);
        redraw();
      }
      if (e.LeftUp()) {
        if (m_legendDrag) SaveConfig();
        m_legendDown = m_legendDrag = m_legendUpDue = false;
      }
      return true;
    }
  }
  const bool onBanner = m_set.banner && m_renderer->Banner().valid && m_renderer->Banner().box.Contains(p);
  const bool on = !e.Leaving() && h.box.Contains(p) && (m_legendOpen || !onBanner);
  if (on != m_legendOpen && !e.Dragging()) {
    m_legendOpen = on;
    redraw();
  }
  if (e.LeftUp() && m_legendUpDue) {
    m_legendUpDue = false;
    return true;
  }
  if (!on || !e.LeftDown()) return false;  // survol, molette, autres boutons : à la carte
  m_legendDown = m_legendUpDue = true;
  m_legendDownPt = p;
  m_legendGrab = wxPoint(p.x - (h.brief.x + h.brief.width / 2), p.y - (h.brief.y + h.brief.height / 2));
  return true;
}

const DisplaySettings& BathyView_pi::ImgSettings() {
  bool classes = false;  // une couche de classes dans la vue : couleurs propres, sans lissage entre classes
  for (const auto& d : m_imgSources) classes = classes || (d.visible && pd::IsClassesSource(d));
  if (m_imgSetVersion == m_set.imgVersion && m_imgSetClasses == classes &&
      m_imgSetScheme == (int)pd::CurrentScheme())
    return m_imgSet;
  DisplaySettings& d = m_imgSet;
  d.ramp = ImageryRamp(m_set);
  for (auto& st : d.ramp.stops) st.rgba = pd::DimLayer(st.rgba);  // les classes ont leur propre assombrissement
  d.rampDimmed = true;
  if (classes) {
    d.ramp.stops.push_back({5.5f, d.ramp.stops.back().rgba});
    for (int n = 1; n <= 7; ++n)
      for (const float e : {-0.4f, 0.4f})
        d.ramp.stops.push_back({pd::ClassViewValue(n) + e * pd::kClassViewStep, SeabedRgba(n)});
  }
  d.opacity = m_set.imgOpacity;
  d.hillshade = false;
  d.soundings = false;
  d.contours = false;
  d.banner = false;
  d.legend = false;
  d.smooth = m_set.imgSmooth && !classes;
  d.interpShow = true;
  d.interpDistinct = false;
  d.tideMode = 0;
  d.tide.reset();
  d.tideOk = false;
  m_imgSetScheme = (int)pd::CurrentScheme();
  d.version = 3 * (2 * m_set.imgVersion + (classes ? 1 : 0)) + (unsigned)m_imgSetScheme;
  m_imgSetVersion = m_set.imgVersion;
  m_imgSetClasses = classes;
  return d;
}

wxString BathyView_pi::ImgCursorText() {
  const auto img = ImgLayers();
  if (img.empty()) return wxString();
  const double radiusDeg = 2.0 / std::max(m_lastPpd, 1e-3);
  float gz, sz;
  double dist;
  int64_t sid = 0;
  bool gi = false;
  if (!img[0]->probe(m_curLon, m_curLat, radiusDeg, gz, sz, dist, &sid, &gi)) return wxString();
  const float n = !std::isnan(gz) ? gz : sz;
  if (std::isnan(n)) return wxString();
  for (const auto& d : m_imgSources)
    if (d.id == sid) {
      if (const int k = pd::ClassOfViewValue(n))
        return U8("Nature du fond") + " : " + wxString::FromUTF8(SeabedClassName(d, k).c_str());
      const double v = d.vlo + n * (d.vhi - d.vlo);  // valeur d'origine
      wxString t = d.vunit == "dB" ? wxString::Format("%.1f dB", v)
                   : d.vunit.empty() ? wxString::Format("%.4g", v)
                                     : wxString::Format("%.0f", v) + " " + U8(d.vunit.c_str());
      wxString nm = wxString::FromUTF8(d.name.c_str());
      if (nm.size() > 24) nm = nm.Left(22) + "..";
      return U8("Imagerie") + " " + t + "  [" + nm + "]";
    }
  return U8("Imagerie") + wxString::Format(" %.0f %%", n * 100.f);
}

void BathyView_pi::ImageryChanged() {
  ++m_set.imgVersion;
  SaveConfig();
  if (m_dlg) m_dlg->RefreshImageryDisplay();
  RequestRefresh(GetOCPNCanvasWindow());
}

// Contraste automatique de l'imagerie : noir et blanc aux valeurs à 2 % et
// 98 % de la zone affichée, ou étirement d'import de chaque image (0 – 100 %)
void BathyView_pi::UpdateImgAuto(bool force) {
  if (!m_set.imgAuto) return;
  int lo = 0, hi = 100;
  if (m_set.imgAutoSource == 1) {
    const auto img = ImgLayers();
    if (img.empty() || !m_vpValid) return;
    const BathyLayer& l = *img[0];
    const GridLevel& g = l.grid.levels[l.grid.levelFor(m_lastPpd, 2.0)];
    const double* v = m_vpBox;
    const int i0 = std::max(0, (int)std::floor((v[0] - g.lonW) / g.dlon));
    const int i1 = std::min(g.nx - 1, (int)std::floor((v[1] - g.lonW) / g.dlon));
    const int j0 = std::max(0, (int)std::floor((g.latN - v[3]) / g.dlat));
    const int j1 = std::min(g.ny - 1, (int)std::floor((g.latN - v[2]) / g.dlat));
    std::vector<long long> hist(201, 0);  // 0 – 100 % par demi-pour-cent
    long long n = 0;
    for (int j = j0; j <= j1; ++j)
      for (int i = i0; i <= i1; ++i) {
        const float z = g.at(i, j);
        if (std::isnan(z) || pd::ClassOfViewValue(z)) continue;  // classes de fond : hors du contraste
        ++hist[(size_t)std::max(0, std::min(200, (int)std::lround(z * 200.f)))];
        ++n;
      }
    if (n < 100) return;
    long long acc = 0;
    bool loSet = false;
    for (int k = 0; k <= 200; ++k) {
      acc += hist[k];
      if (!loSet && acc > n * 0.02) { lo = k / 2; loSet = true; }
      if (acc >= n * 0.98) { hi = (k + 1) / 2; break; }
    }
    lo = std::max(0, std::min(99, lo));
    hi = std::max(lo + 1, std::min(100, hi));
  }
  if (!force && lo == m_set.imgMin && hi == m_set.imgMax) return;
  if (lo == m_set.imgMin && hi == m_set.imgMax) return;
  m_set.imgMin = lo;
  m_set.imgMax = hi;
  ++m_set.imgVersion;
  if (m_dlg) m_dlg->RefreshImageryDisplay();
  RequestRefresh(GetOCPNCanvasWindow());
}

void BathyView_pi::LayersShownChanged() {
  SaveConfig();
  if (m_renderer) m_renderer->Invalidate();
  if (m_imgRenderer) m_imgRenderer->Invalidate();
  UpdateDbView();
  if (m_dlg && m_dlg->IsShown()) m_dlg->RefreshLayers();
  RequestRefresh(GetOCPNCanvasWindow());
}

// Réimport des images sélectionnées avec les réglages d'import actuels
// (pixel, égalisation, décalage du sonar, fond) : la nouvelle image remplace
// l'ancienne, qui garde sa date et sa classe ; l'ancienne reste si l'import échoue
bool BathyView_pi::ImgReimport(const std::vector<int64_t>& ids, std::string& missing) {
  std::vector<std::string> files;
  std::vector<ImgReplace> rep;
  for (const auto& d : m_imgSources) {
    if (std::find(ids.begin(), ids.end(), d.id) == ids.end()) continue;
    std::error_code ec;
    if (d.path.empty() || !std::filesystem::exists(std::filesystem::u8path(d.path), ec)) {
      missing += (missing.empty() ? "" : "\n") + (d.path.empty() ? d.name : d.path);
      continue;
    }
    files.push_back(d.path);
    rep.push_back({d.id, d.date, d.group});
  }
  if (files.empty()) return false;
  ImgImport(files, std::string(), rep);
  return true;
}

void BathyView_pi::ImgImport(const std::vector<std::string>& files, const std::string& group,
                                 const std::vector<ImgReplace>& replace) {
  if (files.empty()) return;
  ImageryOptions o;
  if (m_set.imgBgMode == 1) o.noBackground = true;
  else if (m_set.imgBgMode == 2) o.background = m_set.imgBgValue;
  SideScanOptions so;
  so.pixel = m_set.imgSonarPixel;
  so.equalize = m_set.imgSonarEqualize;
  so.autoOffset = m_set.imgSonarOffsetAuto;
  so.offsetFwd = m_set.imgSonarOffsetFwd;
  so.offsetStbd = m_set.imgSonarOffsetStbd;
  const std::atomic<bool>* cancel = &m_dbCancel;
  {
    std::lock_guard<std::mutex> lk(m_dbMx);
    m_estSonar = LeverEstimate();
  }
  LeverEstimate* est = &m_estSonar;
  std::mutex* estMx = &m_dbMx;
  StartDbJob(JobLabel(replace.empty() ? "Import d'imagerie (%d fichier(s))" : "Réimport d'imagerie (%d fichier(s))",
                      files.size()),
             [files, o, so, group, replace, cancel, est, estMx](BathyDb& db, std::string& err,
                                                                const DbProgress& prog) {
               std::string errors;
               size_t done = 0;
               for (size_t i = 0; i < files.size(); ++i) {
                 if (*cancel) { err = pd::tr("arrêté"); return false; }
                 const std::string name = std::filesystem::u8path(files[i]).filename().u8string();
                 const float f0 = (float)i / files.size(), f1 = (float)(i + 1) / files.size();
                 const std::string tag = "[" + std::to_string(i + 1) + "/" + std::to_string(files.size()) + "] ";
                 DbSource m;
                 m.name = name;
                 m.path = files[i];
                 m.date = GuessSurveyDate(files[i]);
                 m.group = !group.empty() ? group : GuessSourceGroup(files[i]);
                 const bool re = i < replace.size() && replace[i].id > 0;
                 if (re) {  // réimport : date et classe de l'image remplacée
                   if (!replace[i].date.empty()) m.date = replace[i].date;
                   if (!replace[i].group.empty()) m.group = replace[i].group;
                 }
                 std::string e;
                 auto sub = [&](float f, const std::string& step) { prog(f0 + (f1 - f0) * f, tag + name + " : " + step); };
                 // journal de sondeur (sonar latéral) ou image GeoTIFF
                 const bool sonar = IsSonarLogFile(files[i]);
                 SideScanInfo info;
                 const bool ok = sonar ? ImportSideScan(db, files[i], so, m, DbPriority::ResolutionDate, e, sub, cancel,
                                                        nullptr, &info)
                                       : ImportImagery(db, files[i], o, m, DbPriority::ResolutionDate, e, sub, cancel);
                 if (ok && sonar && so.autoOffset) {  // décalage estimé sur ce journal
                   std::lock_guard<std::mutex> lk(*estMx);
                   est->set = true;
                   est->ok = info.offsetAuto;
                   est->fwd = info.offsetFwd;
                   est->stbd = info.offsetStbd;
                 }
                 if (!ok) {
                   if (*cancel || e == "Annulé") { err = pd::tr("arrêté"); return false; }
                   errors += name + " : " + e + "\n";
                   continue;
                 }
                 if (re) {  // nouvelle image en place : l'ancienne est retirée
                   std::string e2;
                   if (!db.removeSources({replace[i].id}, DbPriority::ResolutionDate, e2, nullptr))
                     errors += name + " : " + e2 + "\n";
                 }
                 ++done;
               }
               if (!errors.empty()) {
                 err = std::to_string(done) + "/" + std::to_string(files.size()) +
                       U8(" importé(s)\n").ToStdString(wxConvUTF8) + errors;
                 return false;
               }
               return true;
             },
             DbKind::Imagery);
}

void BathyView_pi::ImgRemove(const std::vector<int64_t>& ids) {
  if (ids.empty()) return;
  StartDbJob(JobLabel("Retrait de %d image(s)", ids.size()),
             [ids](BathyDb& db, std::string& err, const DbProgress& prog) {
               return db.removeSources(ids, DbPriority::ResolutionDate, err, prog);
             },
             DbKind::Imagery);
}

void BathyView_pi::ImgSetVisible(const std::vector<int64_t>& ids, bool visible) {
  if (ids.empty()) return;
  StartDbJob(JobLabel(visible ? "Affichage de %d image(s)" : "Masquage de %d image(s)", ids.size()),
             [ids, visible](BathyDb& db, std::string& err, const DbProgress& prog) {
               return db.setVisible(ids, visible, DbPriority::ResolutionDate, err, prog);
             },
             DbKind::Imagery);
}

void BathyView_pi::ImgZoomTo(const std::vector<int64_t>& ids) {
  double lo0 = 1e9, lo1 = -1e9, la0 = 1e9, la1 = -1e9;
  for (const auto& d : m_imgSources)
    if (std::find(ids.begin(), ids.end(), d.id) != ids.end()) {
      lo0 = std::min(lo0, d.lonMin); lo1 = std::max(lo1, d.lonMax);
      la0 = std::min(la0, d.latMin); la1 = std::max(la1, d.latMax);
    }
  if (lo0 > lo1) return;
  const double lat = 0.5 * (la0 + la1), lon = 0.5 * (lo0 + lo1);
  const double wm = (lo1 - lo0) * 111320.0 * std::cos(lat * M_PI / 180.0), hm = (la1 - la0) * 110540.0;
  wxWindow* cv = GetOCPNCanvasWindow();
  const wxSize sz = cv ? cv->GetClientSize() : wxSize(1000, 800);
  JumpToPosition(lat, lon, 0.9 * std::min(sz.x / std::max(wm, 1.0), sz.y / std::max(hm, 1.0)));
}

// ------------------------------------------------- réglages d'import d'une source
static std::string EscPref(const std::string& v) {
  std::string o;
  for (char c : v) {
    if (c == '\\') o += "\\\\";
    else if (c == '\n') o += "\\n";
    else o += c;
  }
  return o;
}

std::string SerializeImportPrefs(const DisplaySettings& s) {
  std::ostringstream o;
  auto kv = [&](const char* k, const std::string& v) { o << k << '=' << EscPref(v) << '\n'; };
  auto num = [&](const char* k, double v) {
    char b[48];
    std::snprintf(b, sizeof b, "%.9g", v);
    kv(k, b);
  };
  kv("crsCode", s.crsCode);
  num("crsZone", s.crsZone);
  num("crsSouth", s.crsSouth);
  kv("crsCustom", s.crsCustom);
  num("readPrj", s.readPrj);
  num("vref2", s.vrefMode);
  kv("vrefFranceDir", s.vrefFranceDir);
  kv("vrefZh", s.vrefZh);
  kv("vrefGeoid", s.vrefGeoid);
  kv("vrefDirect", s.vrefDirect);
  num("vrefInvert", s.vrefInvert);
  num("order", s.importOrder);
  num("sign", s.importSign);
  num("offset", s.importOffset);
  num("antAuto", s.importAntAuto);
  num("antFwd", s.importAntFwd);
  num("antStbd", s.importAntStbd);
  num("antEstOk", s.importAntEstOk);
  num("antEstFwd", s.importAntEstFwd);
  num("antEstStbd", s.importAntEstStbd);
  num("swath", s.importSwath);
  num("swathAngle", s.importSwathAngle);
  num("swathMount", s.importSwathMount);
  num("swathSwap", s.importSwathSwap);
  num("zFeet", s.importZFeet);
  num("res", s.importRes);
  num("instr", s.importInstrument);
  num("nature", s.importNature);
  num("interp", s.importInterp);
  num("dmax", s.importInterpD);
  num("imode", s.importInterpMethod);
  kv("fmt", s.importFormat);
  num("waterOn", s.importWaterOn);
  kv("water", s.importWater);
  num("waterSign", s.importWaterSign);
  kv("waterFmt", s.importWaterFormat);
  num("waterFeet", s.importWaterFeet);
  num("cache", s.importCache);
  num("nodataOn", s.importNodataOn);
  kv("nodata", s.importNodata);
  num("boundsOn", s.importBoundsOn);
  num("boundMin", s.boundMin);
  num("boundMax", s.boundMax);
  num("spikeOn", s.importSpikeOn);
  num("spikeRel", s.importSpikeRel);
  num("spikeAbs", s.importSpikeAbs);
  num("spikeCross", s.importSpikeCross);
  num("spikeWin", s.importSpikeWindow);
  return o.str();
}

bool ApplyImportPrefs(const std::string& text, DisplaySettings& s) {
  if (text.empty()) return false;
  s.importRes = 0.f;  // réglages enregistrés avant la résolution imposée : automatique
  s.importInstrument = 0;
  s.importNature = 0;
  s.importInterp = true;
  s.importInterpD = 0.f;
  s.importInterpMethod = 0;
  s.importFormat.clear();
  s.importWaterOn = false;  // réglages antérieurs : pas de hauteurs d'eau
  s.importAntAuto = false;  // ni de décalage sonde / antenne
  s.importAntFwd = s.importAntStbd = 0.f;
  s.importAntEstOk = false;
  s.importAntEstFwd = s.importAntEstStbd = 0.f;
  s.importSwath = s.importSwathSwap = false;  // réglages antérieurs à T21 : une ligne sous le bateau
  s.importSwathAngle = 45.f;
  s.importSwathMount = 0.f;
  s.importSpikeOn = false;  // réglages antérieurs à T20 : sans filtre des sondes aberrantes
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    const size_t e = line.find('=');
    if (e == std::string::npos) continue;
    const std::string k = line.substr(0, e);
    std::string v;
    for (size_t i = e + 1; i < line.size(); ++i) {
      if (line[i] == '\\' && i + 1 < line.size()) { v += line[i + 1] == 'n' ? '\n' : line[i + 1]; ++i; }
      else v += line[i];
    }
    const double d = std::atof(v.c_str());
    if (k == "crsCode") s.crsCode = v;
    else if (k == "crsZone") s.crsZone = (int)d;
    else if (k == "crsSouth") s.crsSouth = d != 0;
    else if (k == "crsCustom") s.crsCustom = v;
    else if (k == "readPrj") s.readPrj = d != 0;
    else if (k == "vrefMode") s.vrefMode = OldVrefMode((int)d);  // ancienne numérotation
    else if (k == "vref2") s.vrefMode = std::max(0, std::min(kVrefModes - 1, (int)d));
    else if (k == "vrefFranceDir") s.vrefFranceDir = v;
    else if (k == "vrefZh") s.vrefZh = v;
    else if (k == "vrefGeoid") s.vrefGeoid = v;
    else if (k == "vrefDirect") s.vrefDirect = v;
    else if (k == "vrefInvert") s.vrefInvert = d != 0;
    else if (k == "order") s.importOrder = (int)d;
    else if (k == "sign") s.importSign = (int)d;
    else if (k == "offset") s.importOffset = (float)d;
    else if (k == "antAuto") s.importAntAuto = d != 0;
    else if (k == "antFwd") s.importAntFwd = (float)d;
    else if (k == "antStbd") s.importAntStbd = (float)d;
    else if (k == "antEstOk") s.importAntEstOk = d != 0;
    else if (k == "antEstFwd") s.importAntEstFwd = (float)d;
    else if (k == "antEstStbd") s.importAntEstStbd = (float)d;
    else if (k == "swath") s.importSwath = d != 0;
    else if (k == "swathAngle") s.importSwathAngle = (float)std::max(5.0, std::min(70.0, d));
    else if (k == "swathMount") s.importSwathMount = (float)std::max(-45.0, std::min(45.0, d));
    else if (k == "swathSwap") s.importSwathSwap = d != 0;
    else if (k == "zFeet") s.importZFeet = d != 0;
    else if (k == "res") s.importRes = (float)d;
    else if (k == "instr") s.importInstrument = std::max(0, std::min(5, (int)d));
    else if (k == "nature") s.importNature = std::max(0, std::min(2, (int)d));
    else if (k == "interp") s.importInterp = d != 0;
    else if (k == "dmax") s.importInterpD = (float)std::max(0.0, d);
    else if (k == "imode") s.importInterpMethod = std::max(0, std::min(3, (int)d));
    else if (k == "fmt") s.importFormat = v;
    else if (k == "waterOn") s.importWaterOn = d != 0;
    else if (k == "water") s.importWater = v;
    else if (k == "waterSign") s.importWaterSign = (int)d;
    else if (k == "waterFmt") s.importWaterFormat = v;
    else if (k == "waterFeet") s.importWaterFeet = d != 0;
    else if (k == "cache") s.importCache = d != 0;
    else if (k == "nodataOn") s.importNodataOn = d != 0;
    else if (k == "nodata") s.importNodata = v;
    else if (k == "boundsOn") s.importBoundsOn = d != 0;
    else if (k == "boundMin") s.boundMin = (float)d;
    else if (k == "boundMax") s.boundMax = (float)d;
    else if (k == "spikeOn") s.importSpikeOn = d != 0;
    else if (k == "spikeRel") s.importSpikeRel = (float)std::max(0.0, std::min(1.0, d));
    else if (k == "spikeAbs") s.importSpikeAbs = (float)std::max(0.0, std::min(100.0, d));
    else if (k == "spikeCross") s.importSpikeCross = d != 0;
    else if (k == "spikeWin") s.importSpikeWindow = std::max(7, std::min(101, (int)d));
  }
  return true;
}

// ------------------------------------------------------------ courbe de marée
time_t BathyView_pi::TideChartTime() const {
  return m_set.tideMode == 1 ? std::time(nullptr)
                             : (time_t)(m_set.tideTime + (long long)m_set.tideShiftMin * 60);
}

std::vector<TideChartPoint> BathyView_pi::TideChartPoints(wxString& source, wxString& why) {
  std::vector<TideChartPoint> pts;
  source.clear();
  why.clear();
  if (m_set.tideMode == 0) { why = U8("Marée désactivée (profondeurs au zéro hydrographique)"); return pts; }
  if (m_set.tideSource == kTideNone) { why = U8("Sans marée (lac, rivière)"); return pts; }
  if (!m_tideBoxOk) { why = U8("En attente de données affichées"); return pts; }
  if (m_set.tideSource == 1) {  // FES2022 : 9 points répartis sur l'emprise des données
    if (!m_fes) { why = U8("Marée FES2022 en préparation"); return pts; }
    source = U8("FES2022 maillé");
    static const char* names[3][3] = {{"NO", "N", "NE"}, {"O", "Centre", "E"}, {"SO", "S", "SE"}};
    const double fx[3] = {0.1, 0.5, 0.9}, fy[3] = {0.9, 0.5, 0.1};
    for (int j = 0; j < 3; ++j)
      for (int i = 0; i < 3; ++i) {
        TideChartPoint p;
        p.lon = m_tideBox[0] + fx[i] * (m_tideBox[1] - m_tideBox[0]);
        p.lat = m_tideBox[2] + fy[j] * (m_tideBox[3] - m_tideBox[2]);
        // hors du modèle (à terre) ou sans référence : point écarté
        if (std::isnan(m_fes->z0At(p.lon, p.lat)) ||
            std::isnan(m_fes->heightNM(p.lon, p.lat, (double)TideChartTime())))
          continue;
        p.name = U8(names[j][i]);
        pts.push_back(p);
      }
    if (pts.empty()) why = U8("Aucun point de l'emprise dans le modèle FES2022");
    // le centre en premier
    std::stable_sort(pts.begin(), pts.end(), [](const TideChartPoint& a, const TideChartPoint& b) {
      return a.name == "Centre" && b.name != "Centre";
    });
    return pts;
  }
  if (m_set.tideSource == 2) {  // marégraphe : mesures, et prédiction de la station OpenCPN voisine
    if (m_gauge.id.empty()) { why = U8("Aucun marégraphe"); return pts; }
    const GaugeProvider* gp = FindGaugeProvider(m_gauge.provider);
    const bool pred = gp && gp->predicted();
    source = pred ? U8("Port (marée prédite)") : U8("Marégraphe (hauteur observée)");
    TideChartPoint p;
    p.name = W8(m_gauge.label().c_str()) + (pred ? U8(" (prédiction)") : U8(" (mesures)"));
    p.lon = m_gauge.lon;
    p.lat = m_gauge.lat;
    p.kind = 1;
    pts.push_back(p);
    std::unique_ptr<HostApi> api;
    try { api = GetHostApi(); } catch (...) {}
    HostApi121* a = static_cast<HostApi121*>(api.get());  // pas de dynamic_cast (T15)
    PlugIn_TideStation st;
    if (a && a->GetNearestTideStation(m_gauge.lat, m_gauge.lon, &st) &&
        gauge::DistanceKm(m_gauge.lon, m_gauge.lat, st.lon, st.lat) < 30) {
      TideChartPoint q;
      wxString n = wxString(st.name, wxConvUTF8);
      if (n.empty()) n = wxString(st.name, wxConvISO8859_1);
      n = n.Trim().Trim(false);
      q.name = wxString::Format(U8("Prédiction OpenCPN (%s) : %s"), TideDatasetLabel(n), n);
      q.lon = st.lon;
      q.lat = st.lat;
      q.kind = 2;
      q.station = st.index;
      q.unitK = TideStationToMetres(n, st.lat, st.lon);
      pts.push_back(q);
    }
    return pts;
  }
  if (m_tideStation < 0) { why = U8("Aucune station de marée"); return pts; }
  source = U8("Station OpenCPN");
  TideChartPoint p;
  p.name = m_tideStationName;
  p.lon = m_tideStationLon;  // position de la station
  p.lat = m_tideStationLat;
  pts.push_back(p);
  return pts;
}

void BathyView_pi::TideChartSeries(const std::vector<TideChartPoint>& pts,
                                       const std::vector<time_t>& t,
                                       std::vector<std::vector<double>>& h) {
  h.assign(pts.size(), std::vector<double>(t.size(), NAN));
  if (pts.empty() || t.empty()) return;
  if (m_set.tideSource == 1) {
    if (!m_fes) return;
    for (size_t k = 0; k < pts.size(); ++k) {
      const double z0 = m_fes->z0At(pts[k].lon, pts[k].lat);
      for (size_t i = 0; i < t.size(); ++i)
        h[k][i] = m_fes->heightNM(pts[k].lon, pts[k].lat, (double)t[i]) + z0;  // au-dessus du ZH
    }
    return;
  }
  std::unique_ptr<HostApi> api;
  try { api = GetHostApi(); } catch (...) {}
  HostApi121* a = static_cast<HostApi121*>(api.get());  // pas de dynamic_cast (T15)
  if (m_set.tideSource == 2) {
    const GaugeProvider* prov = FindGaugeProvider(m_gauge.provider);
    for (size_t k = 0; k < pts.size(); ++k) {
      if (pts[k].kind == 1 && prov) {
        // mesures de la période de la courbe (moins d'un mois : téléchargées au besoin)
        const long long t0 = (long long)t.front(), t1 = (long long)t.back() + 1;
        if (t1 - t0 <= 31LL * 86400) Gauges().Ensure(*prov, m_gauge, t0, t1, 1800);
        GaugeSeries gs;
        gs.load(*prov, Gauges().StationDir(*prov, m_gauge).ToStdString(wxConvUTF8), t0 - 3600, t1 + 3600);
        for (size_t i = 0; i < t.size(); ++i) {
          double v;
          if (gs.at((long long)t[i], 1800, 0, v)) h[k][i] = v;  // trous laissés vides
        }
      } else if (pts[k].kind == 2 && a) {
        auto st = OpenCpnStation(a, pts[k].station, t.front());
        for (size_t i = 0; i < t.size(); ++i) h[k][i] = st.at(t[i]) * pts[k].unitK;
      }
    }
    return;
  }
  if (!a || m_tideStation < 0) return;
  auto st = OpenCpnStation(a, m_tideStation, t.front());
  for (size_t i = 0; i < t.size(); ++i) h[0][i] = st.at(t[i]) * m_tideStationK;
}

// Nom de station présent dans un fichier .tcd (chaînes de 8 bits rangées à
// n'importe quelle position de bit)
static bool TcdHasName(const wxString& file, const wxString& station) {
  const wxScopedCharBuffer nb = station.mb_str(wxConvISO8859_1);
  const std::string name(nb.data() ? nb.data() : "");
  if (name.size() < 3) return false;
  std::string d;
  FILE* in = bathycore::util::OpenUtf8(file.ToStdString(wxConvUTF8), "rb");
  if (!in) return false;
  char b[65536];
  size_t k;
  while ((k = std::fread(b, 1, sizeof b, in)) > 0) d.append(b, k);
  std::fclose(in);
  if (d.find(name) != std::string::npos) return true;
  std::string sh(d.size(), 0);
  for (int s = 1; s < 8; ++s) {
    for (size_t i = 0; i + 1 < d.size(); ++i)
      sh[i] = (char)((((unsigned char)d[i]) << s) | (((unsigned char)d[i + 1]) >> (8 - s)));
    if (sh.find(name) != std::string::npos) return true;
  }
  return false;
}

// Jeu de marées d'OpenCPN d'où vient une station (l'API ne le dit pas) :
// fichiers actifs lus dans la configuration d'OpenCPN ; un HARMONIC.IDX
// (texte) qui contient le nom de la station l'emporte, sinon le seul .tcd
// actif, sinon le .tcd qui contient ce nom. Zéro connu seulement pour TICON
// (LAT de TICON).
// Listes de wxString : parcourues par indice. En 3.4, wxArrayString hérite de std::vector<wxString>, que MSVC
// importe alors en entier de la DLL de wxWidgets ; elle n'exporte pas _Unchecked_begin, dont se sert
// « for (x : liste) » (erreur d'édition de liens, selon l'optimiseur).
std::vector<wxString> BathyView_pi::TideDataFiles() {
  std::vector<wxString> files;
  if (wxFileConfig* c = GetOCPNConfigObject()) {
    const wxString old = c->GetPath();
    c->SetPath("/TideCurrentDataSources");
    wxString key;
    long idx = 0;
    for (bool more = c->GetFirstEntry(key, idx); more; more = c->GetNextEntry(key, idx)) {
      wxString v;
      if (!c->Read(key, &v) || v.empty()) continue;
      if (!wxFileExists(v) && !wxDirExists(v)) {  // chemin relatif : dossier tcdata d'OpenCPN
        wxString d = *GetpSharedDataLocation();
        if (!d.EndsWith(wxFileName::GetPathSeparator())) d += wxFileName::GetPathSeparator();
        v = d + "tcdata" + wxFileName::GetPathSeparator() + wxFileName(v).GetFullName();
      }
      files.push_back(v);
    }
    c->SetPath(old);
  }
  return files;
}

double BathyView_pi::TideStationToMetres(const wxString& station, double lat, double lon) {
  auto it = m_tideStationUnits.find(station);
  if (it != m_tideStationUnits.end()) return it->second;
  double k = NAN;
  const wxScopedCharBuffer nb = station.mb_str(wxConvISO8859_1);  // noms des fichiers : Latin-1
  const std::string name(nb.data() ? nb.data() : "");
  const wxScopedCharBuffer nu = station.ToUTF8();
  const std::string name8(nu.data() ? nu.data() : "");
  const std::vector<wxString> files = TideDataFiles();
  for (size_t i = 0; i < files.size(); ++i) {
    const wxString& f = files[i];
    const wxFileName fn(f);
    const std::string p = f.ToStdString(wxConvUTF8);
    if (fn.GetExt().Lower() == "tcd") {
      k = pd::TcdStationToMetres(p, name, lat, lon);
      if (std::isnan(k) && name8 != name) k = pd::TcdStationToMetres(p, name8, lat, lon);
    } else {
      // HARMONIC (fichier, dossier, ou son .IDX) : fichier des harmoniques
      wxString h = f;
      if (wxDirExists(f)) h = f + wxFileName::GetPathSeparator() + "HARMONIC";
      else if (fn.GetExt().IsSameAs("idx", false)) h = fn.GetPath(wxPATH_GET_VOLUME | wxPATH_GET_SEPARATOR) + fn.GetName();
      k = pd::HarmonicStationToMetres(h.ToStdString(wxConvUTF8), name);
    }
    if (!std::isnan(k)) break;
  }
  if (std::isnan(k)) k = 1.0;  // station non retrouvée : mètres (cas de la plupart des jeux)
  m_tideStationUnits[station] = k;
  return k;
}

wxString BathyView_pi::TideDatasetLabel(const wxString& station) {
  auto it = m_tideDatasetLabels.find(station);
  if (it != m_tideDatasetLabels.end()) return it->second;
  const std::vector<wxString> files = TideDataFiles();
  wxString label, tcd;
  int nTcd = 0;
  const wxString lname = station.Lower().Left(40);
  for (size_t i = 0; i < files.size(); ++i) {
    const wxString& f = files[i];
    const wxFileName fn(f);
    if (fn.GetExt().Lower() == "tcd") {
      ++nTcd;
      tcd = fn.GetName();
      // les noms des stations d'un .tcd sont rangés bit à bit (libtcd) : le
      // nom est cherché aux 8 décalages possibles
      if (label.empty() && TcdHasName(f, station)) label = fn.GetName();
      continue;
    }
    // HARMONIC.IDX (ou dossier qui le contient) : index texte des stations
    wxString idx = f;
    if (wxDirExists(f)) idx = f + wxFileName::GetPathSeparator() + "HARMONIC.IDX";
    if (!fn.GetExt().IsSameAs("idx", false) && !wxDirExists(f)) idx = f + ".IDX";
    if (!label.empty() || !wxFileExists(idx)) continue;
    const std::string text = [&] {
      std::string s8;
      FILE* in = bathycore::util::OpenUtf8(idx.ToStdString(wxConvUTF8), "rb");
      if (!in) return s8;
      char b[16384];
      size_t k;
      while ((k = std::fread(b, 1, sizeof b, in)) > 0) s8.append(b, k);
      std::fclose(in);
      return s8;
    }();
    wxString lower = wxString(text.c_str(), wxConvISO8859_1).Lower();
    if (!lname.empty() && lower.Contains(lname)) label = wxFileName(idx).GetName();
  }
  if (label.empty()) {
    if (nTcd == 1) label = tcd;  // nom non retrouvé : le seul .tcd actif
    else label = U8("fichiers de marée");
  }
  if (label.Lower().Contains("ticon")) label = U8("TICON, zéro LAT de TICON");
  m_tideDatasetLabels[station] = label;
  return label;
}

bool BathyView_pi::TideChartDownloading() const {
  return m_set.tideSource == 2 && m_gauges && m_gauges->Busy();
}

int BathyView_pi::TideChartDataVersion() const { return m_gauges ? m_gauges->Version() : 0; }

void BathyView_pi::ShowTideChart() {
  if (!m_chart) m_chart = new TideChartDialog(GetOCPNCanvasWindow(), this);
  m_chart->Show();
  m_chart->Raise();
  m_chart->TideUpdated();
}

// ------------------------------------------------- direct de HydroBridge (contrat C2 ; A-VALIDER Q14, Q15)
void BathyView_pi::ApplyLiveSettings() {
  if (!m_set.liveOn) {
    if (m_live) m_live->stop();
    m_liveView = bathycore::c2::ClientView();
    m_liveLogged = bathycore::c2::LinkState::Stopped;
    m_liveLost = false;
    m_liveChanges = ~0ull;
    if (m_dlg) m_dlg->RefreshLive();
    RequestRefresh(GetOCPNCanvasWindow());
    return;
  }
  if (!m_live) m_live = std::make_unique<bathycore::c2::Client>();
  bathycore::c2::ClientOptions o = LiveClientOptions();
  o.resumeSession = m_set.liveSession;  // OpenCPN relancé pendant la session : toute la session est renvoyée
  m_live->start(o);  // les sondes déjà reçues sont gardées (même session : resume)
  m_liveLogged = bathycore::c2::LinkState::Stopped;
  m_liveLost = false;
  m_liveChanges = ~0ull;
}

void BathyView_pi::ClearLive() {
  if (m_live) m_live->clear();
  m_livePts.clear();
  m_liveFirstUs = 0;
  m_liveChanges = ~0ull;
  UpdateLive();
  RequestRefresh(GetOCPNCanvasWindow());
}

// Appelé par le minuteur (250 ms) : copie les nouvelles sondes reçues par le fil du client
void BathyView_pi::UpdateLive() {
  if (!m_cursorNote.empty() && wxGetLocalTimeMillis() >= m_cursorNoteUntil) {  // bandeau du curseur : 5 s
    m_cursorNote.clear();
    RequestRefresh(GetOCPNCanvasWindow());
  }
  if (!m_live || !m_set.liveOn) {
    UpdateCursorMenu(false);
    return;
  }
  if (m_contactRetryAt > 0 && wxGetLocalTimeMillis() >= m_contactRetryAt) {  // contact depuis la carte : redemandé
    m_contactRetryAt = 0;
    m_contactReq = m_live->requestContactAt(m_contactLat, m_contactLon, m_liveView.cursorSession);
  }
  const bathycore::c2::ClientView v = m_live->view();
  if (v.changes == m_liveChanges) return;
  m_liveChanges = v.changes;
  std::vector<bathycore::c2::LiveSounding> add;
  const uint64_t gen = m_live->copy(m_liveGen, m_livePts.size(), add);
  if (gen != m_liveGen) {
    m_livePts.swap(add);
    m_liveGen = gen;
    m_liveFirstUs = 0;
    add = m_livePts;
  } else {
    m_livePts.insert(m_livePts.end(), add.begin(), add.end());
  }
  for (const auto& s : add)
    if (m_liveFirstUs == 0 || s.t_us < m_liveFirstUs) m_liveFirstUs = s.t_us;
  LiveIntake(v);  // sondes à ranger dans la source « Direct » de la session
  LiveImageryIntake(v);  // tuiles d'imagerie à ranger dans la base d'imagerie (T14e)
  // journal d'OpenCPN (opencpn.log), diagnostic du direct : une ligne par changement, pas à chaque nouvel essai
  if (bathycore::c2::LinkStateToLog(v.state, m_liveLogged)) {
    static const char* const kState[] = {"arrêté", "connexion", "connecté", "déconnecté", "version incompatible"};
    wxLogMessage("BathyView : HydroBridge %s:%d %s%s", wxString::FromUTF8(m_set.liveHost.c_str()), m_set.livePort,
                 wxString::FromUTF8(kState[static_cast<int>(v.state)]),
                 v.error.empty() ? wxString() : " (" + wxString::FromUTF8(v.error.c_str()) + ")");
  }
  if (v.state == bathycore::c2::LinkState::Connected)
    m_liveLost = false;
  else if (v.everConnected && (v.state == bathycore::c2::LinkState::Disconnected ||
                               v.state == bathycore::c2::LinkState::Connecting))
    m_liveLost = true;
  m_liveView = v;
  CursorTick(v);
  ContactAtTick(v);
  UpdateCursorMenu(false);
  if (m_dlg) m_dlg->RefreshLive();
  RequestRefresh(GetOCPNCanvasWindow());
}

namespace {
bool LiveSimulated(const bathycore::c2::ClientView& v) { return v.hasStatus && v.status.simulated; }
bool LiveDeadReckoning(const bathycore::c2::ClientView& v) {
  if (v.state != bathycore::c2::LinkState::Connected || !v.hasStatus) return false;
  for (const auto& g : v.status.gnss)
    if (g.fix == 6 || g.drSince >= 0) return true;
  return false;
}
}  // namespace

bool BathyView_pi::LiveVisible() const {
  if (SimSourceShown()) return true;  // bandeau SIMULATION (A-VALIDER Q29 e)
  if (!m_cursorNote.empty()) return true;  // bandeau du curseur de l'échogramme (T16)
  if (!m_live || !m_set.liveOn) return false;
  if (CursorShown()) return true;
  const bool pts = m_set.liveShow && !m_livePts.empty();
  return pts || m_liveLost || LiveDeadReckoning(m_liveView) ||
         (LiveSimulated(m_liveView) && (pts || m_liveView.state == bathycore::c2::LinkState::Connected));
}

void BathyView_pi::RenderLive(wxDC* dc, PlugIn_ViewPort* vp) {
  static const std::vector<bathycore::c2::LiveSounding> kNone;
  const auto& pts = m_set.liveOn && m_set.liveShow ? m_livePts : kNone;
  std::vector<BathyRenderer::LiveNote> notes;
  if ((LiveSimulated(m_liveView) && (!pts.empty() || m_liveView.state == bathycore::c2::LinkState::Connected)) ||
      SimSourceShown())
    notes.push_back({U8("SIMULATION"), pd::RGBA(200, 30, 30), true});
  if (LiveDeadReckoning(m_liveView)) notes.push_back({U8("GNSS À L'ESTIME"), pd::RGBA(215, 110, 0), true});
  if (m_liveLost) notes.push_back({U8("HydroBridge : déconnecté"), pd::RGBA(90, 90, 90), true});  // en haut (A-VALIDER Q19)
  if (!m_cursorNote.empty()) notes.push_back({m_cursorNote, pd::RGBA(40, 70, 110), true});  // curseur (T16)
  if (RejectedNoteShown())  // couche « Sondes rejetées » limitée (T20)
    notes.push_back({wxString::Format(U8("Sondes rejetées : %d premières seulement, zoomer pour les voir toutes"),
                                      (int)m_rejPts.size()),
                     pd::RGBA(150, 40, 210), true});
  BathyRenderer::LiveMark mark;
  const BathyRenderer::LiveMark* pm = nullptr;
  if (CursorShown()) {  // marqueur du curseur de l'échogramme (T16, A-VALIDER Q53 a)
    const bathycore::c2::Cursor& c = m_liveView.cursor;
    pd::LiveCursorInfo ci;
    ci.tGnssUs = c.tGnssUs;
    ci.tLogUs = c.tLogUs;
    ci.depthM = c.depthM;
    ci.positionSource = c.positionSource;
    ci.simulated = c.simulated;
    mark.lat = c.lat;
    mark.lon = c.lon;
    mark.label = wxString::FromUTF8(pd::CursorLabel(ci).c_str());
    pm = &mark;
  }
  if (dc)
    m_renderer->RenderLiveDC(*dc, vp, pts, m_set.ramp, notes, m_set.fontSize, pm);
  else
    m_renderer->RenderLiveGL(vp, pts, m_set.ramp, notes, m_set.fontSize, pm);
}

// ------------------------------------------------- curseur partagé avec l'échogramme de HydroBridge (T16)
bool BathyView_pi::CursorShown() const {
  return m_live && m_set.liveOn && m_liveView.state == bathycore::c2::LinkState::Connected && m_liveView.hasCursor &&
         m_liveView.cursor.hasPosition();
}

void BathyView_pi::UpdateCursorMenu(bool rebuild) {
  if (rebuild && m_ctxCursorId >= 0) {  // langue changée : texte refait
    RemoveCanvasContextMenuItem(m_ctxCursorId);
    if (m_ctxHbContactId >= 0) RemoveCanvasContextMenuItem(m_ctxHbContactId);
    m_ctxCursorId = m_ctxHbContactId = -1;
  }
  if (m_ctxCursorId < 0) {
    m_ctxCursorId =
        AddCanvasContextMenuItem(new wxMenuItem(nullptr, wxID_ANY, U8("Échogramme : ping le plus proche")), this);
    m_ctxHbContactId =
        AddCanvasContextMenuItem(new wxMenuItem(nullptr, wxID_ANY, U8("Contact ici dans HydroBridge…")), this);
    m_ctxCursorViz = true;
  }
  const bool viz = m_live && m_set.liveOn && m_liveView.state == bathycore::c2::LinkState::Connected;
  if (viz != m_ctxCursorViz && m_ctxCursorId >= 0) {
    SetCanvasContextMenuItemViz(m_ctxCursorId, viz);
    if (m_ctxHbContactId >= 0) SetCanvasContextMenuItemViz(m_ctxHbContactId, viz);
    m_ctxCursorViz = viz;
  }
}

void BathyView_pi::AskCursorAt(double lat, double lon) {
  m_cursorRadiusM = pd::CursorSearchRadiusM(m_vpPpm);
  m_cursorReq = m_live && m_set.liveOn ? m_live->requestCursorAt(lat, lon, m_cursorRadiusM, m_liveView.cursorSession)
                                       : -1;
  if (m_cursorReq < 0) {
    m_cursorNote = wxString::FromUTF8(pd::CursorErrorText("offline", std::string(), m_cursorRadiusM).c_str());
    m_cursorNoteUntil = wxGetLocalTimeMillis() + 5000;
    RequestRefresh(GetOCPNCanvasWindow());
  }
}

void BathyView_pi::ShowCursorNote(const std::string& text) {
  m_cursorNote = wxString::FromUTF8(text.c_str());
  m_cursorNoteUntil = wxGetLocalTimeMillis() + 5000;
  RequestRefresh(GetOCPNCanvasWindow());
}

// Contact demandé depuis la carte (T19k) : BathyView n'écrit rien, une page de HydroBridge ouvre sa fenêtre
void BathyView_pi::AskContactAt(double lat, double lon) {
  m_contactLat = lat;
  m_contactLon = lon;
  m_contactTries = 0;
  m_contactRetryAt = 0;
  m_contactReq = m_live && m_set.liveOn ? m_live->requestContactAt(lat, lon, m_liveView.cursorSession) : -1;
  if (m_contactReq < 0) ShowCursorNote(pd::MapContactText("offline", 0));
}

void BathyView_pi::ContactAtTick(const bathycore::c2::ClientView& v) {
  if (m_contactReq < 0 || v.contactReq != m_contactReq || v.contactPending) return;
  m_contactReq = -1;
  if (v.contactErrorCode == "pending" && m_contactTries < 15) {  // navigation en lecture : redemandé par UpdateLive
    ++m_contactTries;
    m_contactRetryAt = wxGetLocalTimeMillis() + 1000;
    return;
  }
  const int pages = v.contactAnswer.pages;
  if (v.contactErrorCode.empty() && pages == 0) {
    const std::string url = pd::MapContactUrl(m_set.liveHost, m_set.livePort, v.contactAnswer.id);
    if (!wxLaunchDefaultBrowser(wxString::FromUTF8(url.c_str()))) {
      ShowCursorNote(url);  // pas de navigateur : adresse à ouvrir à la main
      return;
    }
  }
  ShowCursorNote(pd::MapContactText(v.contactErrorCode, pages));
}

void BathyView_pi::CursorTick(const bathycore::c2::ClientView& v) {
  if (m_cursorReq < 0 || v.cursorReq != m_cursorReq || v.cursorPending) return;
  m_cursorReq = -1;
  // journal d'OpenCPN : délai entre la demande et la réponse (A-VALIDER Q53, mesures)
  wxLogMessage(wxString::FromUTF8("BathyView : curseur de l'échogramme, réponse de HydroBridge en %.1f ms (%s)"),
               v.cursorRttMs,
               wxString::FromUTF8(v.cursorErrorCode.empty() ? "ping trouvé" : v.cursorErrorCode.c_str()));
  if (v.cursorErrorCode.empty()) {
    m_cursorNote.clear();
    return;
  }
  m_cursorNote =
      wxString::FromUTF8(pd::CursorErrorText(v.cursorErrorCode, v.cursorErrorReason, m_cursorRadiusM).c_str());
  m_cursorNoteUntil = wxGetLocalTimeMillis() + 5000;
}

// ------------------------------------------------- source « Direct » dans la base (T07a, A-VALIDER Q29)
namespace {
constexpr long kLivePassMs = 30000;       // mise en grille toutes les 30 s et à la fin de la session (Q29 c)
constexpr long kLiveRetryMs = 5000;       // nouvel essai (marée en préparation, base occupée)
constexpr long kLiveTideWaitMs = 600000;  // marée toujours en préparation après 10 min : session « sans marée »
constexpr size_t kLivePendingMax = 2000000;

// valeur d'un réglage « clé=valeur » (une ligne chacun)
std::string ParamValue(const std::string& params, const std::string& key) {
  size_t k = 0;
  while (k < params.size()) {
    size_t e = params.find('\n', k);
    if (e == std::string::npos) e = params.size();
    if (params.compare(k, key.size() + 1, key + "=") == 0)
      return params.substr(k + key.size() + 1, e - k - key.size() - 1);
    k = e + 1;
  }
  return std::string();
}

wxString Thousands(unsigned long long n) {
  return wxNumberFormatter::ToString(static_cast<wxLongLong_t>(n), wxNumberFormatter::Style_WithThousandsSep);
}
}  // namespace

BathyView_pi::LiveSessionState* BathyView_pi::LiveSessionOf(const std::string& session) {
  for (auto& L : m_liveSessions)
    if (L.session == session) return &L;
  return nullptr;
}

// Nouvelles sondes du client : retenues pour la source de leur session (valides, et douteuses si demandé)
void BathyView_pi::LiveIntake(const bathycore::c2::ClientView& v) {
  if (!m_live || v.session.empty()) return;
  LiveSessionState* L = m_liveSessions.empty() ? nullptr : &m_liveSessions.back();
  if (!L || L->session != v.session) {
    if (L) L->ended = true;  // session précédente : sa dernière mise en grille se fait tout de suite
    m_liveSessions.emplace_back();
    L = &m_liveSessions.back();
    L->session = v.session;
    L->firstMs = L->lastPassMs = wxGetLocalTimeMillis();
    // source déjà rangée (OpenCPN relancé pendant la session) : reprise ; HydroBridge renvoie toute la session
    // (resume), les cases sont recalculées à l'identique
    for (const auto& d : m_dbSources) {
      std::string ses;
      if (!IsLiveSource(d, &ses) || ses != v.session) continue;
      L->meta = d;
      L->tide = d.datum == (int)Datum::Free ? 0 : 1;
      L->tideLabel = ParamValue(d.params, "tide");
      L->simulated = IsSimulatedSource(d);
      L->grid = std::make_shared<LiveGrid>(d.level);
    }
    if (m_set.liveSession != v.session) {
      m_set.liveSession = v.session;
      SaveConfig();
    }
  }
  std::vector<bathycore::c2::LiveSounding> add;
  std::string ses;
  uint64_t missed = 0;
  const uint64_t total = m_live->copyReceived(L->taken, add, &ses, &missed);
  if (ses != L->session) return;  // session changée entre-temps : vue au prochain tour
  L->taken = total;
  L->missed += missed;
  if (v.hasStatus && v.status.session == L->session && v.status.simulated) L->simulated = true;
  LiveBottomIntake(v, add, L->session, L->simulated);  // attributs de fond (T14f)
  for (const auto& p : add) {
    if (p.simulated()) L->simulated = true;
    const int st = p.state();
    if (st != 0 && !(st == 1 && m_set.liveDoubtful)) continue;  // rejetées jamais (Q29 c)
    L->pending.push_back(p);
    ++L->received;
    if (L->startUs == 0 || p.t_us < L->startUs) L->startUs = p.t_us;
    L->box[0] = std::min(L->box[0], p.lon);
    L->box[1] = std::max(L->box[1], p.lon);
    L->box[2] = std::min(L->box[2], p.lat);
    L->box[3] = std::max(L->box[3], p.lat);
  }
  if (L->pending.size() > kLivePendingMax) {  // pas de base pendant longtemps : les plus anciennes oubliées
    const size_t cut = L->pending.size() - kLivePendingMax;
    L->pending.erase(L->pending.begin(), L->pending.begin() + (std::ptrdiff_t)cut);
    L->missed += cut;
  }
  if (v.sessionEnded) L->ended = true;
}

bool BathyView_pi::LiveWantsTide() const {
  if (m_set.dbFolder.empty()) return false;
  if (!m_hbjTasks.empty() && m_hbjTasks.front()->stage == 2) return true;  // journal en attente de marée (T07b)
  for (const auto& L : m_liveSessions)
    if (L.tide != 0 && L.received > 0 && (!L.ended || !L.pending.empty())) return true;
  return false;
}

// Hauteurs d'eau (m au-dessus du zéro des cartes) des minutes rondes qui encadrent les sondes en attente, par la
// source de l'onglet Marée : stations OpenCPN, FES2022 ou marégraphe (A-VALIDER Q29 b)
int BathyView_pi::LiveTide(LiveSessionState& L) {
  std::map<int64_t, std::pair<double, double>> need;  // minute -> position (lon, lat) d'une sonde de la minute
  for (const auto& p : L.pending) {
    const int64_t m = LiveTideSteps::MinuteOf(p.t_us);
    for (int64_t k = m; k <= m + 1; ++k)
      if (!L.tideSteps.has(k)) need.emplace(k, std::make_pair(p.lon, p.lat));
  }
  if (need.empty()) return 1;
  // « Sans marée » choisie pendant une session déjà réduite : elle garde sa source, sinon ses sondes attendraient
  if (L.tide != 1 || m_set.tideSource != kTideNone) L.tideSource = m_set.tideSource;
  return TideForMinutes(L.tideSource, need, L.tideSteps, L.station, L.stationK, L.tideLabel);
}

// Hauteurs d'eau (m au-dessus du zéro des cartes) des minutes demandées par la source de l'onglet Marée (stations
// OpenCPN, FES2022, marégraphe) : direct (T07a) et journaux de HydroBridge (T07b) ; fil principal (API d'OpenCPN)
int BathyView_pi::TideForMinutes(int source, const std::map<int64_t, std::pair<double, double>>& need,
                                 LiveTideSteps& steps, int& station, double& stationK, std::string& label) {
  if (need.empty()) return 1;
  if (source == kTideNone) return -1;
  int got = 0;
  if (source == 1) {  // FES2022 maillé : zone préparée sur l'emprise des données et du direct
    if (m_set.tideAtlas.empty() || !wxFileExists(W8(m_set.tideAtlas.c_str()))) return -1;
    label = "FES2022";
    if (!m_fes) {
      if (!m_fesBusy && !m_fesThread.joinable() && !m_fesErr.empty()) return -1;
      UpdateTide(false);  // préparation de la zone
      return 0;
    }
    for (const auto& kv : need) {
      const double lon = kv.second.first, lat = kv.second.second;
      const double z0 = m_fes->z0At(lon, lat), h = m_fes->heightNM(lon, lat, (double)kv.first * 60.0);
      if (std::isfinite(z0) && std::isfinite(h)) {
        steps.set(kv.first, h + z0);
        ++got;
      }
    }
    if (!got) UpdateTide(false);  // sondes hors de la zone préparée : zone étendue
    return got ? 1 : 0;
  }
  if (source == 2) {  // marégraphe (mesures) : choisi sur la zone des données et du direct
    if (m_gauge.id.empty()) UpdateTide(false);
    if (m_gauge.id.empty()) return Gauges().Busy() ? 0 : -1;
    const GaugeProvider* prov = FindGaugeProvider(m_gauge.provider);
    if (!prov) return -1;
    label = std::string(prov->predicted() ? pd::tr("marée prédite") : pd::tr("marégraphe")) + " " + m_gauge.label();
    const long long t0 = need.begin()->first * 60, t1 = need.rbegin()->first * 60;
    Gauges().Ensure(*prov, m_gauge, t0 - 3600, t1 + 3600, 300);
    GaugeSeries gs;
    gs.load(*prov, Gauges().StationDir(*prov, m_gauge).ToStdString(wxConvUTF8), t0 - 3600, t1 + 3600);
    for (const auto& kv : need) {
      double h = 0;
      // interpolation entre mesures à moins de 30 min ; dernière mesure gardée 30 min (comme l'onglet Marée)
      if (gs.at(kv.first * 60, 1800, 1800, h) && std::isfinite(h)) {
        steps.set(kv.first, h);
        ++got;
      }
    }
    return got ? 1 : 0;  // mesures à venir (téléchargement, retard de diffusion)
  }
  // stations de marée d'OpenCPN : la plus proche du début de la session
  std::unique_ptr<HostApi> api;
  try { api = GetHostApi(); } catch (...) {}
  HostApi121* a = static_cast<HostApi121*>(api.get());  // pas de dynamic_cast (T15)
  if (!a) return -1;
  if (station < 0) {
    PlugIn_TideStation st;
    const auto& p0 = need.begin()->second;
    if (!a->GetNearestTideStation(p0.second, p0.first, &st)) return -1;
    const double km = gauge::DistanceKm(p0.first, p0.second, st.lon, st.lat);
    if (km > kTideStationFarKm) {  // lac, large : marée d'ailleurs jamais appliquée (A-VALIDER Q79 b)
      label = wxString::Format(U8("station la plus proche à %.0f km"), km).ToStdString(wxConvUTF8);
      return -2;
    }
    wxString n = wxString(st.name, wxConvUTF8);
    if (n.empty()) n = wxString(st.name, wxConvISO8859_1);
    n = n.Trim().Trim(false);
    station = st.index;
    stationK = TideStationToMetres(n, st.lat, st.lon);
    label = std::string(pd::tr("station")) + " " + std::string(n.ToUTF8().data());
  }
  auto st = OpenCpnStation(a, station, (time_t)(need.begin()->first * 60));
  for (const auto& kv : need) {
    const double h = st.at(kv.first * 60);
    if (std::isfinite(h)) {
      steps.set(kv.first, h * stationK);
      ++got;
    }
  }
  return got ? 1 : -1;
}

void BathyView_pi::LiveStoreTick() {
  const wxLongLong now = wxGetLocalTimeMillis();
  // sessions finies dont tout est rangé : oubliées (la dernière reste pour l'onglet Direct) ; sondes toujours sans
  // marée une heure après le dernier passage : abandonnées (journal d'OpenCPN)
  while (m_liveSessions.size() > 1) {
    LiveSessionState& F = m_liveSessions.front();
    const bool inJob = m_liveJob && m_liveJob->session == F.session;
    if (!inJob && !F.pending.empty() && SinceMs(now, F.lastPassMs) > 3600000L) {
      wxLogMessage("BathyView : direct, session %s : %llu sondes sans marée abandonnées",
                   wxString::FromUTF8(F.session.c_str()), (unsigned long long)F.pending.size());
      F.pending.clear();
    }
    if (inJob || !F.pending.empty() || F.dirty) break;
    m_liveSessions.pop_front();
  }
  if (m_liveJob || m_dbBusy || m_dbThread.joinable() || m_set.dbFolder.empty() || DbNeedsMigration()) return;
  for (auto& L : m_liveSessions) {
    if (L.pending.empty() && !L.dirty) continue;
    const bool current = &L == &m_liveSessions.back() && !L.ended;
    if (current && SinceMs(now, L.lastPassMs) < kLivePassMs) continue;
    if (SinceMs(now, L.lastTryMs) < kLiveRetryMs) continue;
    L.lastTryMs = now;
    // source supprimée par l'utilisateur ou autre base ouverte : recréée avec toutes les cases de la session
    if (L.meta.id) {
      bool found = false;
      for (const auto& d : m_dbSources) found = found || d.id == L.meta.id;
      if (!found) {
        L.meta = DbSource();
        if (L.grid) {
          L.grid->restore(L.grid->all());
          L.dirty = L.grid->cells() > 0;
        }
      }
    }
    // marée : décidée au premier passage (Q29 b) ; sans marée disponible, source non rattachée
    if (!L.pending.empty() && L.tide != 0) {
      const int t = LiveTide(L);
      if (L.tide < 0) {
        if (t > 0)
          L.tide = 1;
        else if (t < 0 || SinceMs(now, L.firstMs) > kLiveTideWaitMs)
          L.tide = 0;
        else
          continue;  // marée en préparation
        if (L.tide == 0) {
          L.tideWhy = t == -2 ? L.tideLabel : std::string();
          L.tideLabel.clear();
        }
      }
    }
    std::vector<double> batch;  // lon, lat, profondeur réduite
    std::vector<bathycore::c2::LiveSounding> rest;
    for (const auto& p : L.pending) {
      double h = 0;
      if (L.tide == 1 && !L.tideSteps.at(p.t_us, h)) {
        rest.push_back(p);
        continue;
      }
      batch.push_back(p.lon);
      batch.push_back(p.lat);
      batch.push_back((double)p.z - (L.tide == 1 ? h : 0.0));  // sous la surface -> sous le zéro des cartes
    }
    L.waitingTide = rest.size();
    if (batch.empty() && !L.dirty) continue;
    if (!L.grid) {
      const double lat0 = batch.size() >= 3 ? batch[1] : L.box[2];
      L.grid = std::make_shared<LiveGrid>(LiveGridLevel(m_set.liveStep, lat0));
    }
    if (!L.meta.id && SessionConverted(L.session)) {  // session déjà convertie (reprise) : plus de source « Direct »
      L.pending.clear();
      L.dirty = false;
      continue;
    }
    if (!L.meta.id) {  // première mise en grille : description de la source (Q29 a, e)
      DbSource& m = L.meta;
      m.name = LiveSourceName(L.startUs, L.simulated, L.tide == 0);
      m.path = std::string(kLivePathPrefix) + L.session;
      m.date = LiveSourceDate(L.startUs);
      m.group = pd::tr(kLiveGroup);
      m.datum = L.tide == 1 ? (int)Datum::Cd : (int)Datum::Free;
      m.level = L.grid->level();
      m.res = m_set.liveStep;
      m.crs = "WGS84";
      m.vref = DatumName((Datum)m.datum);  // comme un import ; la marée employée est dans l'information
      m.params = "live=1\nsession=" + L.session + "\nsimulated=" + (L.simulated ? "1" : "0") +
                 "\nstep=" + std::to_string(m_set.liveStep) + "\ndoubtful=" + (m_set.liveDoubtful ? "1" : "0") +
                 "\ntide=" + L.tideLabel + "\nzFeet=0\n";  // sondes de HydroBridge : mètres (SI)
      if (m_liveView.hasStatus && m_liveView.status.session == L.session) {
        std::vector<std::string> sensors;
        for (const auto& s : m_liveView.status.streams)
          if (s.kind == "soundings") sensors.push_back(s.sensor);
        m.params += SensorsParam(sensors);
      }
      char b[512];
      std::snprintf(b, sizeof b,
                    pd::tr("Direct de HydroBridge, session %s ; grille au pas de %d m, sans interpolation ; "
                           "marée : %s"),
                    L.session.c_str(), m_set.liveStep, L.tide == 1 ? L.tideLabel.c_str() : pd::tr("sans marée"));
      m.info = b;
    }
    auto res = std::make_shared<LiveJobResult>();
    res->session = L.session;
    auto grid = L.grid;
    const DbSource meta = L.meta;
    const DbPriority prio = (DbPriority)m_set.dbPriority;
    m_liveJob = res;
    m_dbJobQuiet = true;
    StartDbJob(pd::tr("Direct : mise en grille"),
               [grid, batch, meta, prio, res](BathyDb& db, std::string& err, const DbProgress&) {
                 for (size_t k = 0; k + 2 < batch.size(); k += 3) grid->add(batch[k], batch[k + 1], batch[k + 2]);
                 const std::vector<LivePixel> px = grid->take();
                 DbSource m = meta;
                 long long skipped = 0;
                 const bool ok = db.updateLiveSource(m, px, prio, err, nullptr, &skipped);
                 if (!ok) grid->restore(px);  // réécrites au passage suivant
                 res->ok = ok;
                 res->err = err;
                 res->meta = m;
                 res->gridded = grid->soundings();
                 res->skipped = skipped;
                 res->done = true;
                 return ok;
               });
    if (!m_dbThread.joinable()) {  // refusée (ne devrait pas arriver : base libre)
      m_liveJob.reset();
      return;
    }
    L.pending.swap(rest);
    L.dirty = false;
    if (!L.pending.empty()) L.tideSteps.forgetBefore(LiveTideSteps::MinuteOf(L.pending.front().t_us) - 1);
    return;  // un passage à la fois
  }
}

// Journal d'OpenCPN : état du rangement du direct quand des sondes ou des tuiles attendent depuis plus d'une minute
// sans aucun passage fini (une ligne par minute au plus ; diagnostic d'un direct reçu mais non rangé)
void BathyView_pi::LiveDiagTick() {
  size_t snd = 0, img = 0;
  for (const auto& L : m_liveSessions) snd += L.pending.size();
  for (const auto& S : m_liveImg) img += S.pending.size();
  const wxLongLong now = wxGetLocalTimeMillis();
  if (!snd && !img && m_liveTileHold.empty()) {
    m_liveWaitMs = 0;
    return;
  }
  if (m_liveWaitMs == 0) m_liveWaitMs = now;
  if (SinceMs(now, m_liveWaitMs) < 60000 || (m_liveDiagMs != 0 && SinceMs(now, m_liveDiagMs) < 60000)) return;
  m_liveDiagMs = now;
  std::string t = "direct en attente :";
  t += " sondes " + std::to_string(snd) + ", tuiles " + std::to_string(img) + ", lots sans description " +
       std::to_string(m_liveTileHold.size()) + " ; base";
  if (!m_set.dbFolder.empty() && !m_dbBusy && !m_dbThread.joinable()) t += " libre";
  if (m_set.dbFolder.empty()) t += " absente";
  if (m_dbBusy) t += " occupée (" + m_dbTitle + ")";
  if (m_dbThread.joinable()) t += " fil actif";
  if (DbNeedsMigration()) t += " à migrer";
  if (m_liveJob) t += std::string(" mise en grille ") + (m_liveJob->done ? "finie" : "en cours");
  if (m_liveImgJob) t += std::string(" imagerie ") + (m_liveImgJob->done ? "finie" : "en cours");
  for (const auto& L : m_liveSessions)
    t += " ; session " + L.session.substr(0, 8) + " marée " + std::to_string(L.tide) + " (" + L.tideLabel +
         "), sans marée " + std::to_string(L.waitingTide) + (L.error.empty() ? "" : ", erreur " + L.error);
  for (const auto& S : m_liveImg)
    t += " ; imagerie " + S.product.substr(0, 8) + " source " + std::to_string(S.meta.id) + ", rangées " +
         std::to_string(S.stored) + (S.error.empty() ? "" : ", erreur " + S.error);
  wxLogMessage("BathyView : %s", wxString::FromUTF8(t.c_str()));
}

// ------------------------------------------------- imagerie du direct (T14e, contrat C2 § 4.3)
namespace {
constexpr long kLiveImgPassMs = 2000;  // tuiles regroupées : un passage toutes les 2 s au plus (dernier lot : aussitôt)

// Nom d'une source d'imagerie tirée d'une session : « Direct 2026-11-26 10:00 mosaïque hds.sl2 SIMULATION »
std::string ImagerySourceName(const std::string& prefix, const bathycore::c2::StatusProduct& p) {
  std::string n = pd::SessionSourceName(prefix, p.t0 > 0 ? p.t0 : 0, false, false);
  if (p.kind == "classes") {
    n += std::string(" ") + pd::tr("Nature du fond") + (p.device.empty() ? "" : " " + p.device);
    return p.simulated ? n + " SIMULATION" : n;
  }
  n += std::string(" ") + pd::tr("mosaïque");
  if (!p.log.empty()) n += " " + p.log;
  if (p.simulated) n += " SIMULATION";
  return n;
}

std::string ImageryParams(bool live, const std::string& session, const bathycore::c2::StatusProduct& p) {
  std::string s = std::string(live ? "live=1\n" : "hbj=1\n") + "session=" + session + "\nproduct=" + p.id + "\nrev=" + p.rev +
                  "\nkind=" + p.kind + "\nlog=" + p.log + "\nsimulated=" + (p.simulated ? "1" : "0") + "\n";
  if (p.kind != "classes") return s;
  const auto clean = [](std::string t) {  // reçu du réseau : une ligne par valeur
    for (char& c : t)
      if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    return t;
  };
  char u[16];
  std::snprintf(u, sizeof u, "%.0f", 100 * p.undetermined);
  s += "device=" + clean(p.device) + "\nundetermined=" + u + "\nclasses=" + std::to_string(p.classes.size()) + "\n";
  for (const auto& c : p.classes) s += "class" + std::to_string(c.n) + "=" + clean(c.name) + "\n";
  return s;
}

std::string ImageryInfoText(const std::string& session, const bathycore::c2::StatusProduct& p, double stepX,
                            double stepY) {
  if (p.kind == "classes")
    return std::string(pd::tr("Classes de fond de HydroBridge, session")) + " " + session + ", " + p.device + ", " + p.log + ". " +
           pd::tr("Classes d'écho, non vérifiées : ce n'est pas une nature de fond. À confirmer par un prélèvement ou une image.");
  char b[512];
  std::snprintf(b, sizeof b,
                pd::tr("Mosaïque du sonar latéral de HydroBridge, session %s, journal %s ; pixel %.2f × %.2f m, "
                       "affichage %g – %g %s"),
                session.c_str(), p.log.c_str(), stepX, stepY, p.lo, p.hi, pd::tr("niveau"));
  return b;
}

double Requantize(double deg) {  // position rangée d'un point (pd::PointCloud)
  return (int32_t)std::llround(deg / pd::PointCloud::kQ) * pd::PointCloud::kQ;
}
}  // namespace

// Lots de tuiles reçus : rangés par produit (description dans status.products)
void BathyView_pi::LiveImageryIntake(const bathycore::c2::ClientView& v) {
  if (!m_live) return;
  std::vector<bathycore::c2::TileBatch> got;
  m_live->takeTiles(got);
  for (auto& b : got) m_liveTileHold.push_back(std::move(b));
  std::vector<bathycore::c2::TileBatch> keep;
  for (auto& b : m_liveTileHold) {
    const bathycore::c2::StatusProduct* info = nullptr;
    if (v.hasStatus && v.status.session == b.session)
      for (const auto& p : v.status.products)
        if (p.id == b.product) info = &p;
    if (!info) {  // description pas encore reçue : gardé (session courante seulement)
      if (b.session == v.session && keep.size() < 4096) keep.push_back(std::move(b));
      continue;
    }
    if ((info->kind != "mosaic" && info->kind != "classes") || !info->hasGrid || b.level != info->level) continue;  // autres produits : plus tard
    LiveImageryState* S = nullptr;
    for (auto& x : m_liveImg)
      if (x.session == b.session && x.product == b.product) S = &x;
    if (!S) {
      m_liveImg.emplace_back();
      S = &m_liveImg.back();
      S->session = b.session;
      S->product = b.product;
      S->rev = info->rev;
      // source déjà rangée (OpenCPN relancé) : reprise si même version, sinon remplacée
      for (const auto& d : m_imgSources) {
        std::string ses;
        if (!IsLiveSource(d, &ses) || ses != b.session || ParamValue(d.params, "product") != b.product) continue;
        if (ParamValue(d.params, "rev") == info->rev) S->meta = d;
        else S->replaceId = d.id;
      }
    } else if (S->rev != info->rev) {  // produit recalculé : nouvelle source à la place de l'ancienne
      if (S->meta.id) S->replaceId = S->meta.id;
      S->meta = pd::DbSource();
      S->pending.clear();
      S->finalSeen = false;
      S->stored = 0;
      S->rev = info->rev;
    }
    S->info = *info;
    for (auto& t : b.tiles) S->pending[TileKey(t.x, t.y)] = std::move(t.z);
    if (b.isFinal) S->finalSeen = true;
  }
  m_liveTileHold.swap(keep);
  // classes de fond (T19i) : noms changés dans HydroBridge sans nouvelle tuile (même `rev`), aussi après un redémarrage
  if (!v.hasStatus) return;
  for (const auto& p : v.status.products) {
    if (p.kind != "classes") continue;
    LiveImageryState* S = nullptr;
    for (auto& x : m_liveImg)
      if (x.session == v.status.session && x.product == p.id) S = &x;
    if (!S)
      for (const auto& d : m_imgSources)
        if (!S && ParamValue(d.params, "session") == v.status.session && ParamValue(d.params, "product") == p.id &&
            ParamValue(d.params, "rev") == p.rev) {
          m_liveImg.emplace_back();
          S = &m_liveImg.back();
          S->session = v.status.session;
          S->product = p.id;
          S->rev = p.rev;
          S->meta = d;
          S->finalSeen = true;
        }
    if (S && S->rev == p.rev) S->info = p;
  }
}

// Un passage à la fois, dans le fil de la base d'imagerie : tuiles rangées, ou source convertie avec sa session
void BathyView_pi::LiveImageryTick() {
  if (m_liveImgJob || m_liveJob || m_dbBusy || m_dbThread.joinable() || m_set.dbFolder.empty()) return;
  const wxLongLong now = wxGetLocalTimeMillis();
  // classes de fond (T19i) remplacées par un nouveau classement : couches retirées, comme dans HydroBridge
  if (m_liveView.state == bathycore::c2::LinkState::Connected && m_liveView.hasStatus && SinceMs(now, m_staleTryMs) >= 500) {
    std::vector<std::string> listed;
    for (const auto& p : m_liveView.status.products)
      if (p.kind == "classes") listed.push_back(p.id);
    const std::string session = m_liveView.status.session;
    if (!listed.empty())
      m_liveImg.erase(std::remove_if(m_liveImg.begin(), m_liveImg.end(),
                                     [&](const LiveImageryState& S) {
                                       return S.session == session && S.info.kind == "classes" &&
                                              std::find(listed.begin(), listed.end(), S.product) == listed.end();
                                     }),
                      m_liveImg.end());
    const std::vector<int64_t> stale = pd::StaleClassSources(m_imgSources, session, listed);
    if (!stale.empty()) {
      m_staleTryMs = now;
      const DbPriority prio = (DbPriority)m_set.dbPriority;
      m_dbJobQuiet = true;
      StartDbJob(pd::tr("Direct : imagerie"),
                 [stale, prio](BathyDb& db, std::string& err, const DbProgress&) { return db.removeSources(stale, prio, err); },
                 DbKind::Imagery);
      return;
    }
  }
  for (auto& S : m_liveImg) {
    // source supprimée par l'utilisateur : plus rien n'y est rangé (redemandée seulement avec la session)
    if (S.meta.id) {
      bool found = false;
      for (const auto& d : m_imgSources) found = found || d.id == S.meta.id;
      if (!found && S.pending.empty()) continue;
      if (!found) S.meta = pd::DbSource();
    }
    const bool convert = S.meta.id && S.finalSeen && S.pending.empty() && IsLiveSource(S.meta) &&
                         SessionConverted(S.session);
    const bool live = S.meta.id && IsLiveSource(S.meta);
    bool rename = false;  // classes de fond : noms de la source différents de ceux de HydroBridge
    if (S.meta.id && S.pending.empty() && !convert && S.info.kind == "classes")
      for (const auto& d : m_imgSources) rename = rename || (d.id == S.meta.id && d.params != ImageryParams(live, S.session, S.info));
    if (S.pending.empty() && !convert && !rename) continue;
    if (!convert && !rename && !S.finalSeen && SinceMs(now, S.lastTryMs) < kLiveImgPassMs) continue;
    if (SinceMs(now, S.lastTryMs) < 500) continue;  // échec : nouvel essai un peu plus tard
    S.lastTryMs = now;
    const bathycore::c2::StatusProduct& p = S.info;
    const bathycore::geo::RasterGround g = bathycore::geo::GroundOf(p.latNorth, p.dLon, p.dLat, p.height);
    auto res = std::make_shared<LiveImgJobResult>();
    res->session = S.session;
    res->product = S.product;
    res->convert = convert;
    const DbPriority prio = (DbPriority)m_set.dbPriority;
    if (rename) {
      DbSource d;
      for (const auto& x : m_imgSources)
        if (x.id == S.meta.id) d = x;
      d.params = ImageryParams(live, S.session, p);
      res->meta = d;
      m_liveImgJob = res;
      m_dbJobQuiet = true;
      StartDbJob(pd::tr("Direct : imagerie"),
                 [res, d](BathyDb& db, std::string& err, const DbProgress&) {
                   res->ok = db.setDescription(d.id, d.name, d.path, d.group, d.params, d.info, err);
                   res->err = err;
                   res->done = true;
                   return res->ok;
                 },
                 DbKind::Imagery);
      if (!m_dbThread.joinable()) m_liveImgJob.reset();
      return;
    }
    if (convert) {  // session convertie en source normale : l'imagerie aussi (classe et nom « HydroBridge »)
      const int64_t id = S.meta.id;
      const std::string name = ImagerySourceName(kHbjGroup, p), params = ImageryParams(false, S.session, p);
      const std::string info = ImageryInfoText(S.session, p, g.stepX, g.stepY);
      m_liveImgJob = res;
      m_dbJobQuiet = true;
      StartDbJob(pd::tr("Direct : conversion de l'imagerie"),
                 [res, id, name, params, info](BathyDb& db, std::string& err, const DbProgress&) {
                   res->ok = db.setDescription(id, name, std::string(), kHbjGroup, params, info, err);
                   res->err = err;
                   res->done = true;
                   return res->ok;
                 },
                 DbKind::Imagery);
      if (!m_dbThread.joinable()) m_liveImgJob.reset();
      return;
    }
    DbSource m = S.meta;
    if (!m.id) {  // première fois : description de la source (comme l'import du GeoTIFF de la mosaïque)
      m.name = ImagerySourceName(pd::tr(kLiveGroup), p);
      m.path = std::string(kLivePathPrefix) + S.session;
      m.date = p.t0 > 0 ? LiveSourceDate(p.t0) : std::string();
      m.group = pd::tr(kLiveGroup);
      m.level = p.level;
      m.res = g.resM;
      m.gridStepX = g.stepX;
      m.gridStepY = g.stepY;
      m.crs = "WGS84";
      m.vunit = p.unit == "niveau" ? std::string(pd::tr("niveau")) : p.unit;
      m.params = ImageryParams(true, S.session, p);
      m.info = ImageryInfoText(S.session, p, g.stepX, g.stepY);
    }
    m.vlo = p.hasStretch ? p.lo : 0;
    m.vhi = p.hasStretch ? p.hi : 255;
    if (p.hasBbox) {  // emprise des points de la mosaïque (positions rangées comme à l'import)
      m.lonMin = Requantize(p.bbox[0]);
      m.latMin = Requantize(p.bbox[1]);
      m.lonMax = Requantize(p.bbox[2]);
      m.latMax = Requantize(p.bbox[3]);
    }
    res->tiles.swap(S.pending);
    const int64_t replaceId = S.replaceId;
    const double midLat = g.midLat;
    m_liveImgJob = res;
    m_dbJobQuiet = true;
    StartDbJob(pd::tr("Direct : imagerie"),
               [res, m, midLat, prio, replaceId](BathyDb& db, std::string& err, const DbProgress&) {
                 std::vector<ImageryTile> tiles;
                 tiles.reserve(res->tiles.size());
                 for (const auto& kv : res->tiles) {
                   ImageryTile t;
                   t.x = (int)kv.first.first;
                   t.y = (int)kv.first.second;
                   if (!bathycore::c2::InflateTile(kv.second, t.px)) continue;  // contrôlée à la réception
                   tiles.push_back(std::move(t));
                 }
                 bool ok = true;
                 if (replaceId) {  // version précédente du produit
                   bool had = false;
                   for (const auto& d : db.sources()) had = had || d.id == replaceId;
                   if (had) ok = db.removeSources({replaceId}, prio, err);
                 }
                 DbSource mm = m;
                 ok = ok && db.updateLiveImagery(mm, midLat, tiles, prio, err);
                 res->ok = ok;
                 res->err = err;
                 res->meta = mm;
                 res->done = true;
                 return ok;
               },
               DbKind::Imagery);
    if (!m_dbThread.joinable()) {  // refusée : tuiles rendues
      S.pending.swap(res->tiles);
      m_liveImgJob.reset();
    }
    return;  // un passage à la fois
  }
}

// Sondes reçues aux attributs de fond : rangées par flux et par attribut (valides et douteuses : les attributs ne
// dépendent pas de la profondeur ; rejetées jamais)
void BathyView_pi::LiveBottomIntake(const bathycore::c2::ClientView& v,
                                    const std::vector<bathycore::c2::LiveSounding>& add, const std::string& session,
                                    bool simulated) {
  const wxLongLong now = wxGetLocalTimeMillis();
  for (const auto& p : add) {
    if (p.state() > 1 || !std::isfinite(p.lat) || !std::isfinite(p.lon)) continue;
    for (BottomAttr a : {BottomAttr::kIntensity, BottomAttr::kHardness}) {
      const float val = BottomAttrValue(a, p.bi, p.e1);
      if (!std::isfinite(val)) continue;
      LiveBottomState* B = nullptr;
      for (auto& x : m_liveBottom)
        if (x.layer.session == session && x.layer.stream == p.stream && x.layer.attr == a) B = &x;
      if (!B) {
        m_liveBottom.emplace_back();
        B = &m_liveBottom.back();
        B->layer.session = session;
        B->layer.stream = p.stream;
        B->layer.attr = a;
        B->layer.t0 = p.t_us;
        B->layer.chan = p.chan != 255 ? p.chan : -1;
        B->layer.fkhz = p.fkhz ? p.fkhz : -1;
        if (v.hasStatus && v.status.session == session)
          for (const auto& st : v.status.streams)
            if (st.id == p.stream) B->layer.sensor = st.sensor;
        // source déjà rangée (OpenCPN relancé) : remplacée par la couche recalculée (HydroBridge renvoie tout)
        for (const auto& d : m_imgSources) {
          std::string at;
          int st = 0;
          if (IsBottomLayerSource(d, &st, &at) && st == p.stream && at == BottomAttrKey(a) &&
              ParamValue(d.params, "session") == session)
            B->sourceId = d.id;
        }
      }
      B->layer.simulated = B->layer.simulated || simulated || p.simulated();
      B->layer.t0 = std::min(B->layer.t0, p.t_us);
      B->layer.samples.push_back({p.lon, p.lat, val});
      B->lastAddMs = now;
    }
  }
}

// Un passage à la fois, dans le fil de la base d'imagerie : couche recalculée (2 s sans nouvelle sonde, au plus une
// fois par kLiveImgPassMs), ou convertie avec sa session
void BathyView_pi::LiveBottomTick() {
  if (m_liveBottomJob || m_liveImgJob || m_liveJob || m_dbBusy || m_dbThread.joinable() || m_set.dbFolder.empty())
    return;
  const wxLongLong now = wxGetLocalTimeMillis();
  for (auto& B : m_liveBottom) {
    if (B.removed || B.converted) continue;
    if (B.sourceId) {  // source supprimée par l'utilisateur : plus rien n'y est rangé
      bool found = false;
      for (const auto& d : m_imgSources) found = found || d.id == B.sourceId;
      if (!found && B.stored) {
        B.removed = true;
        continue;
      }
    }
    const bool convert = B.sourceId && B.stored == B.layer.samples.size() && SessionConverted(B.layer.session);
    if (!convert && B.layer.samples.size() <= B.stored) continue;
    if (!convert && SinceMs(now, B.lastAddMs) < 2000) continue;  // sondes encore en cours d'arrivée
    if (SinceMs(now, B.lastTryMs) < kLiveImgPassMs) continue;
    B.lastTryMs = now;
    auto res = std::make_shared<LiveBottomJob>();
    res->session = B.layer.session;
    res->stream = B.layer.stream;
    res->attr = (int)B.layer.attr;
    res->samples = B.layer.samples.size();
    res->convert = convert;
    const DbPriority prio = (DbPriority)m_set.dbPriority;
    m_liveBottomJob = res;
    m_dbJobQuiet = true;
    if (convert) {  // session convertie en source normale : la couche aussi (classe et nom « HydroBridge »)
      const int64_t id = B.sourceId;
      std::string info;
      for (const auto& d : m_imgSources)
        if (d.id == id) info = d.info;
      const std::string name = BottomLayerName(kHbjGroup, B.layer), params = BottomLayerParams(false, B.layer);
      StartDbJob(pd::tr("Direct : conversion des attributs de fond"),
                 [res, id, name, params, info](BathyDb& db, std::string& err, const DbProgress&) {
                   res->ok = db.setDescription(id, name, std::string(), kHbjGroup, params, info, err);
                   res->err = err;
                   res->done = true;
                   return res->ok;
                 },
                 DbKind::Imagery);
    } else {
      DbSource m;
      m.name = BottomLayerName(pd::tr(kLiveGroup), B.layer);
      m.path = std::string(kLivePathPrefix) + B.layer.session;
      m.group = pd::tr(kLiveGroup);
      m.params = BottomLayerParams(true, B.layer);
      const pd::BottomLayer layer = B.layer;  // copie : les sondes continuent d'arriver
      const int64_t replaceId = B.sourceId;
      StartDbJob(pd::tr("Direct : attributs de fond"),
                 [res, layer, m, replaceId, prio](BathyDb& db, std::string& err, const DbProgress&) {
                   int64_t id = 0;
                   res->ok = StoreBottomLayer(db, layer, m, replaceId, prio, err, &id);
                   res->id = id;
                   res->err = err;
                   res->done = true;
                   return res->ok;
                 },
                 DbKind::Imagery);
    }
    if (!m_dbThread.joinable()) m_liveBottomJob.reset();  // refusée : nouvel essai plus tard
    return;
  }
}

bool BathyView_pi::SimSourceShown() const {
  if (m_set.shown && m_set.imgShow)  // imagerie simulée affichée (mosaïque reçue d'une session simulée, T14e)
    for (const auto& d : m_imgSources) {
      if (!d.visible || !IsSimulatedSource(d)) continue;
      if (!m_vpValid || (d.lonMax >= m_vpBox[0] && d.lonMin <= m_vpBox[1] && d.latMax >= m_vpBox[2] &&
                         d.latMin <= m_vpBox[3]))
        return true;
    }
  if (ContactsVisible())  // contact simulé dans la vue (T19e)
    for (const auto& c : m_contacts)
      if (c.simulated && ContactShown(c) &&
          (!m_vpValid || (c.lon >= m_vpBox[0] && c.lon <= m_vpBox[1] && c.lat >= m_vpBox[2] && c.lat <= m_vpBox[3])))
        return true;
  if (!BathyNeeded()) return false;
  for (const auto& d : m_dbSources) {
    if (!d.visible || !IsSimulatedSource(d)) continue;
    if (!m_vpValid || (d.lonMax >= m_vpBox[0] && d.lonMin <= m_vpBox[1] && d.latMax >= m_vpBox[2] &&
                       d.latMin <= m_vpBox[3]))
      return true;
  }
  return false;
}

wxString BathyView_pi::LiveSourceText(bool& warn) const {
  warn = false;
  if (!m_set.liveOn || m_liveSessions.empty()) return wxString();
  const LiveSessionState& L = m_liveSessions.back();
  if (m_set.dbFolder.empty()) {
    warn = true;
    return U8("Source : aucune base (dossier à choisir dans Gestion des données)");
  }
  if (L.received == 0 && !L.meta.id) return wxString();
  const wxString name =
      L.meta.id ? W8(L.meta.name.c_str()) : W8(LiveSourceName(L.startUs, L.simulated, L.tide == 0).c_str());
  const wxString grid =
      L.meta.id ? wxString::Format(U8("grille il y a %d s"),
                                   (int)(SinceMs(wxGetLocalTimeMillis(), L.lastPassMs) / 1000))
                : U8("grille en attente");
  const wxString tide = L.tide < 0 ? U8("en attente") : L.tide == 0 ? U8("sans marée") : W8(L.tideLabel.c_str());
  const wxString why = L.tide == 0 && !L.tideWhy.empty() ? " (" + W8(L.tideWhy.c_str()) + ")" : wxString();
  wxString t = wxString::Format(U8("Source : %s — %s sondes, %s, marée : %s"), name, Thousands(L.gridded), grid,
                                tide + why);
  if (L.waitingTide) t += wxString::Format(U8(" — %s sondes en attente de marée"), Thousands(L.waitingTide));
  if (!L.error.empty()) {
    t += "\n" + U8("Mise en grille : ") + W8(L.error.c_str());
    warn = true;
  }
  if (L.tide == 0) warn = true;
  return t;
}

// ------------------------------------------------- journaux de HydroBridge (T07b, A-VALIDER Q30, Q32)

bathycore::c2::ClientOptions BathyView_pi::LiveClientOptions() const {
  bathycore::c2::ClientOptions o;
  o.host = m_set.liveHost.empty() ? std::string("localhost") : m_set.liveHost;
  o.port = m_set.livePort;
  o.from = "BathyView";
  o.version = std::to_string(PLUGIN_VERSION_MAJOR) + "." + std::to_string(PLUGIN_VERSION_MINOR) + "." +
              std::to_string(PLUGIN_VERSION_PATCH);
  o.clientId = m_set.liveClientId;
  // tiles : imagerie de HydroBridge (T14e) ; cursor : curseur de l'échogramme (T16) ; contacts : T19e
  o.subscribe = {"status", "soundings", "journal", "tiles", "cursor", "contacts"};
  return o;
}

// ligne « clé=valeur » exacte dans les réglages d'une source
static bool HasParamLine(const std::string& params, const std::string& line) {
  size_t k = 0;
  while (k < params.size()) {
    size_t e = params.find('\n', k);
    if (e == std::string::npos) e = params.size();
    if (params.compare(k, e - k, line) == 0) return true;
    k = e + 1;
  }
  return false;
}

bool BathyView_pi::SessionConverted(const std::string& session) const {
  for (const auto& d : m_dbSources)
    if (!IsLiveSource(d) && HasParamLine(d.params, "hbj=1") && HasParamLine(d.params, "session=" + session))
      return true;
  return false;
}

bool BathyView_pi::LiveConvertible(const DbSource& d, wxString* why) const {
  std::string s;
  if (!IsLiveSource(d, &s) || !m_hbjTasks.empty()) return false;
  // session en cours : celle que HydroBridge enregistre, ou la dernière reçue sans fin annoncée (Q32 a)
  const bool running =
      (m_liveView.hasStatus && m_liveView.status.session == s && !m_liveView.sessionEnded &&
       m_liveView.state == bathycore::c2::LinkState::Connected) ||
      (!m_liveSessions.empty() && m_liveSessions.back().session == s && !m_liveSessions.back().ended);
  if (running) {
    if (why) *why = U8("Possible après la fin de la session");
    return false;
  }
  return true;
}

int64_t BathyView_pi::LastLiveSourceId() const {
  // session suivie depuis le lancement, sinon dernière session reçue (gardée dans la configuration)
  const std::string s = !m_liveSessions.empty() ? m_liveSessions.back().session : m_set.liveSession;
  if (s.empty()) return 0;
  std::string x;
  for (const auto& d : m_dbSources)
    if (IsLiveSource(d, &x) && x == s) return d.id;
  return 0;
}

wxWindow* BathyView_pi::HbjParent() {
  if (m_dlg && m_dlg->IsShown()) return m_dlg;
  return GetOCPNCanvasWindow();
}

void BathyView_pi::ConvertLiveSource(int64_t id, wxWindow* parent) {
  const DbSource* src = nullptr;
  for (const auto& d : m_dbSources)
    if (d.id == id) src = &d;
  if (!src || !LiveConvertible(*src)) return;
  const DbSource d = *src;
  std::string session;
  IsLiveSource(d, &session);
  if (IsSimulatedSource(d) &&
      wxMessageBox(U8("Données simulées : la source restera marquée SIMULATION. Convertir quand même ?"),
                   "BathyView", wxYES_NO | wxICON_WARNING, parent) != wxYES)
    return;
  ImportDialog dlg(parent, this, d);
  if (dlg.ShowModal() != wxID_OK || dlg.Params().empty()) return;
  auto t = std::make_shared<HbjTask>();
  t->p = dlg.Params().front();
  t->group = dlg.Group();
  t->liveId = d.id;
  t->replace = {d.id};
  t->session = session;
  t->confirmed = true;
  m_hbjTasks.push_back(t);
  if (m_dlg) m_dlg->RefreshDb();
}

bool BathyView_pi::HbjChooseFile(HbjTask& t, const wxString& why) {
  wxWindow* parent = HbjParent();
  wxMessageBox(why, "BathyView", wxOK | wxICON_INFORMATION, parent);
  wxFileDialog fd(parent, U8("Journal HydroBridge (*.hbj)"), "", "", U8("Journal HydroBridge (*.hbj)|*.hbj;*.HBJ"),
                  wxFD_OPEN | wxFD_FILE_MUST_EXIST);
  if (fd.ShowModal() != wxID_OK) return false;
  t.p.path = fd.GetPath().ToStdString(wxConvUTF8);
  t.noFetch = true;
  return true;
}

void BathyView_pi::HbjTick() {
  if (m_hbjTasks.empty() || m_hbjInTick) return;
  m_hbjInTick = true;  // fenêtres modales ouvertes d'ici : pas de réentrée par la minuterie
  struct Reset {
    bool& b;
    ~Reset() { b = false; }
  } reset{m_hbjInTick};
  std::shared_ptr<HbjTask> T = m_hbjTasks.front();
  auto drop = [&]() {
    m_hbjTasks.pop_front();
    if (m_dlg) {
      m_dlg->RefreshDb();
      m_dlg->RefreshLive();
      m_dlg->SetDbStatus(DbStatus());
    }
  };
  auto warn = [&](const wxString& t) { wxMessageBox(t, "BathyView", wxOK | wxICON_WARNING, HbjParent()); };
  auto status = [&](const std::string& t) {
    {
      std::lock_guard<std::mutex> lk(m_dbMx);
      m_dbLast = t;
    }
    if (m_dlg) m_dlg->SetDbStatus(DbStatus());
  };
  const bool dbFree = !m_dbBusy && !m_dbThread.joinable();
  const wxString notServed = U8("HydroBridge ne sert plus cette session : choisissez son journal (.hbj) — dossier de "
                                "la session, ou sortie de « hydrobridge rejeu ».");
  if (m_set.dbFolder.empty() && T->stage != 1 && T->stage != 4) {
    drop();
    return;
  }

  if (T->stage == 0) {  // lecture (et réception de la session) dans le fil de la base
    if (!dbFree || DbNeedsMigration()) return;
    bool fetch = false;
    if (T->p.path.empty()) {
      fetch = !T->noFetch && m_live && m_liveView.hasStatus &&
              m_liveView.state == bathycore::c2::LinkState::Connected && m_liveView.status.session == T->session;
      if (!fetch && !HbjChooseFile(*T, notServed)) {
        drop();
        return;
      }
    }
    auto rd = std::make_shared<HbjRead>();
    const std::string path = T->p.path, session = T->session;
    const bool doubtful = m_set.liveDoubtful;
    const bathycore::c2::ClientOptions o = LiveClientOptions();
    const std::string dir = (bathycore::util::U8Path(m_set.dbFolder) / kHbjGroup).u8string();
    const std::atomic<bool>* cancel = &m_dbCancel;
    const std::string title =
        T->liveId && T->session.size() ? U8("Convertir en source normale").ToStdString(wxConvUTF8)
                                       : JobLabel("Import (%d fichier(s))", 1);
    StartDbJob(title, [rd, path, session, doubtful, o, dir, cancel, fetch](BathyDb&, std::string& err,
                                                                          const DbProgress& prog) {
      namespace fs = std::filesystem;
      using bathycore::util::U8Path;
      std::string first = path, part;
      auto fail = [&](const std::string& e) {
        if (!part.empty()) bathycore::util::RemoveFile(part);
        err = e;
        rd->err = e;
        rd->done = true;
        return false;
      };
      if (fetch) {  // session entière redemandée à HydroBridge, gardée dans la base (Q32 b, c)
        std::error_code ec;
        fs::create_directories(U8Path(dir), ec);
        part = (U8Path(dir) / (session + ".part")).u8string();
        const std::string step = pd::tr("réception de la session");
        prog(0.f, step);
        const bathycore::c2::SessionFetchResult r = bathycore::c2::FetchSessionToHbj(
            o, session, part,
            [&](uint64_t got, uint64_t exp) {
              prog(exp ? 0.9f * static_cast<float>(std::min(1.0, double(got) / double(exp))) : 0.f, step);
            },
            cancel);
        rd->fetch = static_cast<int>(r.status);
        rd->got = r.received;
        rd->expected = r.expected;
        rd->fetchErr = r.error;
        if (r.status == bathycore::c2::SessionFetchStatus::Cancelled) return fail("Annulé");
        if (r.status != bathycore::c2::SessionFetchStatus::Ok) {  // fichier effacé par FetchSessionToHbj
          part.clear();
          rd->done = true;
          err = r.error;
          return false;
        }
        first = part;
      }
      const std::string step = pd::tr("lecture du journal");
      const float f0 = fetch ? 0.9f : 0.f;
      prog(f0, step);
      HbjInfo info;
      std::string e;
      if (!ScanHbj(first, doubtful, info, e, [&](float f) { prog(f0 + (1.f - f0) * f, step); }, cancel))
        return fail(e);
      if (fetch) {  // « HydroBridge AAAA-MM-JJ hh-mm[ SIMULATION].hbj » (« : » interdit dans un nom Windows)
        std::string base = SessionSourceName(kHbjGroup, info.tMinUs, info.simulated, false);
        for (char& c : base)
          if (c == ':') c = '-';
        std::error_code ec;
        std::string fin = (U8Path(dir) / (base + ".hbj")).u8string();
        for (int n = 2; fs::exists(U8Path(fin), ec); ++n)
          fin = (U8Path(dir) / (base + " (" + std::to_string(n) + ").hbj")).u8string();
        fs::rename(U8Path(part), U8Path(fin), ec);
        if (ec) return fail(ec.message());
        first = fin;
        info.files = {fin};
      }
      rd->path = first;
      rd->info = info;
      rd->done = true;
      return true;
    });
    if (!m_dbThread.joinable()) return;  // refusée : nouvel essai au tour suivant
    T->rd = rd;
    T->stage = 1;
    return;
  }

  if (T->stage == 1) {  // fin de la lecture
    if (m_dbBusy || m_dbThread.joinable()) return;  // rd n'est lu qu'après la fin du fil de la base
    if (!T->rd || !T->rd->done) {  // ne devrait pas arriver
      drop();
      return;
    }
    const HbjRead& r = *T->rd;
    using bathycore::c2::SessionFetchStatus;
    if (r.fetch >= 0 && r.fetch != static_cast<int>(SessionFetchStatus::Ok)) {
      if (r.fetch == static_cast<int>(SessionFetchStatus::Cancelled)) {
        drop();
        return;
      }
      wxLogMessage("BathyView : session %s non reçue de HydroBridge (%llu sondes sur %llu) : %s",
                   wxString::FromUTF8(T->session.c_str()), (unsigned long long)r.got, (unsigned long long)r.expected,
                   wxString::FromUTF8(r.fetchErr.c_str()));
      wxString why = notServed;
      if (r.fetch == static_cast<int>(SessionFetchStatus::Incomplete))
        why = wxString::Format(U8("Session incomplète reçue de HydroBridge (%s sondes sur %s)."), Thousands(r.got),
                               Thousands(r.expected));
      else if (r.fetch == static_cast<int>(SessionFetchStatus::Failed))
        why = W8(r.fetchErr.c_str());
      if (!HbjChooseFile(*T, why)) {
        drop();
        return;
      }
      T->rd.reset();
      T->stage = 0;
      return;
    }
    if (!r.err.empty()) {
      if (r.err != "Annulé") warn(W8(r.err.c_str()));
      drop();
      return;
    }
    const HbjInfo& info = r.info;
    if (!T->session.empty() && info.session != T->session) {
      warn(U8("Ce journal est celui d'une autre session."));
      drop();
      return;
    }
    T->p.path = r.path;
    if (!T->liveId)  // import d'une session qui a sa source « Direct » : traité comme une conversion (Q32 g)
      for (const auto& d : m_dbSources) {
        std::string s;
        if (IsLiveSource(d, &s) && s == info.session &&
            std::find(T->replace.begin(), T->replace.end(), d.id) == T->replace.end()) {
          T->replace.push_back(d.id);
          T->liveId = d.id;
        }
      }
    if (info.simulated && !T->confirmed &&
        wxMessageBox(U8("Données simulées : la source sera marquée SIMULATION. Importer quand même ?"), "BathyView",
                     wxYES_NO | wxICON_WARNING, HbjParent()) != wxYES) {
      drop();
      return;
    }
    T->confirmed = true;
    if (info.kept == 0) {
      warn(U8("Aucune sonde retenue dans le journal (valides, ou douteuses si la case est cochée)"));
      drop();
      return;
    }
    if (info.zrefDatum) {  // déjà réduit par HydroBridge
      T->tide = 1;
      T->stage = 3;
    } else {
      T->steps = std::make_shared<LiveTideSteps>();
      T->tideSince = wxGetLocalTimeMillis();
      T->stage = 2;
      UpdateTide(false);  // zone de la marée étendue à l'emprise du journal
    }
    return;
  }

  if (T->stage == 2) {  // marée de l'onglet Marée à l'heure de chaque sonde (Q32 h)
    status(U8("Conversion : préparation de la marée").ToStdString(wxConvUTF8));
    std::map<int64_t, std::pair<double, double>> need;
    for (const auto& kv : T->rd->info.minutes)
      if (!T->steps->has(kv.first)) need.insert(kv);
    const int r = need.empty() ? 1 : TideForMinutes(m_set.tideSource, need, *T->steps, T->station, T->stationK,
                                                    T->tideLabel);
    const bool gaugeBusy = m_set.tideSource == 2 && Gauges().Busy();  // mesures encore en téléchargement
    if (r > 0 && !gaugeBusy) {
      T->tide = 1;
      T->stage = 3;
    } else if (r < 0 || SinceMs(wxGetLocalTimeMillis(), T->tideSince) > kLiveTideWaitMs) {
      if (m_set.tideSource != kTideNone &&  // choisie : rien à demander
          wxMessageBox(U8("Pas de marée pour cette session : importer sans marée (source non rattachée) ?"),
                       "BathyView", wxYES_NO | wxICON_QUESTION, HbjParent()) != wxYES) {
        status(std::string());
        drop();
        return;
      }
      T->tide = 0;
      T->tideLabel.clear();
      T->stage = 3;
    }
    return;
  }

  if (T->stage == 3) {  // import (analyse du levé, interpolation, priorités : comme tout fichier)
    if (!dbFree) return;
    const HbjInfo& info = T->rd->info;
    // la session n'est plus mise en grille dans une source « Direct »
    for (auto it = m_liveSessions.begin(); it != m_liveSessions.end();)
      it = it->session == info.session ? m_liveSessions.erase(it) : it + 1;
    for (auto it = m_liveBottom.begin(); it != m_liveBottom.end();)  // attributs de fond : couches du journal
      it = it->layer.session == info.session ? m_liveBottom.erase(it) : it + 1;
    LayerParams p = T->p;
    const bool noTide = T->tide == 0;
    p.load.hbjTide = (!noTide && !info.zrefDatum) ? T->steps : nullptr;
    p.load.hbjDoubtful = m_set.liveDoubtful;
    p.datum = (int)(noTide ? Datum::Free : Datum::Cd);
    p.sourceName = SessionSourceName(kHbjGroup, info.tMinUs, info.simulated, noTide);
    if (p.group.empty()) p.group = T->group.empty() ? std::string(kHbjGroup) : T->group;
    const std::string tide = noTide ? std::string(pd::tr("sans marée"))
                                    : info.zrefDatum ? std::string(kHbjGroup) : T->tideLabel;
    char b[640];
    std::snprintf(b, sizeof b, pd::tr("Session HydroBridge %s ; %s sondes (%s) ; marée : %s"), info.session.c_str(),
                  Thousands(info.kept).ToStdString(wxConvUTF8).c_str(),
                  m_set.liveDoubtful ? pd::tr("douteuses comprises") : pd::tr("valides seulement"), tide.c_str());
    p.sourceInfo = b;
    p.sourceParams = "hbj=1\nsession=" + info.session + "\nsimulated=" + (info.simulated ? "1" : "0") +
                     "\ndoubtful=" + (m_set.liveDoubtful ? "1" : "0") + "\ntide=" + tide + "\n" + SensorsParam(info.sensors);
    p.keepRank = !T->replace.empty();
    T->miss = std::make_shared<std::atomic<long long>>(0);
    p.tideMiss = T->miss;
    DbImportFiles({p}, "", {T->replace});
    if (!m_dbThread.joinable()) return;  // refusée : nouvel essai au tour suivant
    T->stage = 4;
    return;
  }

  if (T->stage == 4) {  // fin de l'import
    if (m_dbBusy || m_dbThread.joinable()) return;
    if (T->miss && *T->miss > 0) {
      std::lock_guard<std::mutex> lk(m_dbMx);
      m_dbLast += " — " + wxString::Format(U8("%s sondes sans marée écartées"), Thousands((unsigned long long)*T->miss))
                              .ToStdString(wxConvUTF8);
    }
    // couches d'attributs de fond du journal (T14f : sondes d'un journal d'écran) : base d'imagerie ; couches de la
    // même session (direct ou import précédent) remplacées
    const std::string path = T->p.path, session = T->rd ? T->rd->info.session : std::string();
    const DbPriority prio = (DbPriority)m_set.dbPriority;
    T->stage = 5;
    StartDbJob(pd::tr("Journal HydroBridge : attributs de fond"),
               [path, session, prio](BathyDb& db, std::string& err, const DbProgress&) {
                 std::vector<BottomLayer> layers;
                 if (!LoadHbjBottomLayers(path, true, layers, err)) return false;
                 for (const auto& L : layers) {
                   int64_t replaceId = 0;
                   for (const auto& d : db.sources()) {
                     int st = 0;
                     std::string at;
                     if (IsBottomLayerSource(d, &st, &at) && st == L.stream && at == BottomAttrKey(L.attr) &&
                         ParamValue(d.params, "session") == L.session)
                       replaceId = d.id;
                   }
                   DbSource m;
                   m.name = BottomLayerName(kHbjGroup, L);
                   m.group = kHbjGroup;
                   m.params = BottomLayerParams(false, L);
                   if (!StoreBottomLayer(db, L, m, replaceId, prio, err)) return false;
                 }
                 return true;
               },
               DbKind::Imagery);
    if (!m_dbThread.joinable()) drop();  // refusée : sans couches (journal importé)
    return;
  }

  if (T->stage == 5) {  // fin des couches d'attributs de fond
    if (m_dbBusy || m_dbThread.joinable()) return;
    drop();
  }
}

// ======================================================= édition des sondes (T20)
// A-VALIDER Q64 d et e : fenêtre « Éditer les sondes », zone tracée sur la carte, couche « Sondes rejetées »
namespace {
const size_t kRejectedMax = 100000;  // sondes rejetées dessinées au plus (au-delà : bandeau « zoomer »)
}

void BathyView_pi::ShowSoundingEdits(DataDialog* data) {
  if (!data) return;
  if (!m_editDlg) m_editDlg = new SoundingEditDialog(data, this);
  m_editDlg->RefreshAll();
  m_editDlg->Show();
  m_editDlg->Raise();
}

void BathyView_pi::EditDialogGone(SoundingEditDialog* d) {
  if (m_editDlg != d) return;
  m_editDlg = nullptr;
  m_editState = 0;  // plus de fenêtre : plus de tracé
  m_editPoly.clear();
  m_editHoverOn = false;
}

void BathyView_pi::RefreshEditDialog() {
  if (m_editDlg && m_editDlg->IsShown()) m_editDlg->UpdateState();
}

void BathyView_pi::StartEditDraw() {
  m_editPoly.clear();
  m_editState = 1;
  m_editHoverOn = false;
  RefreshEditDialog();
  RequestRefresh(GetOCPNCanvasWindow());
}

void BathyView_pi::CancelEditDraw() {
  if (!m_editState && m_editPoly.empty()) return;
  m_editPoly.clear();
  m_editState = 0;
  m_editHoverOn = false;
  RefreshEditDialog();
  RequestRefresh(GetOCPNCanvasWindow());
}

void BathyView_pi::StoreCanvasViewport(int canvasIndex, PlugIn_ViewPort* vp) {
  if (canvasIndex < 0 || canvasIndex > 8 || !vp) return;
  if ((size_t)canvasIndex >= m_canvasVp.size()) m_canvasVp.resize((size_t)canvasIndex + 1);
  CanvasVp& c = m_canvasVp[(size_t)canvasIndex];
  c.win = GetCanvasByIndex(canvasIndex);
  c.vp = *vp;
  c.ok = vp->pix_width > 0 && vp->pix_height > 0;
}

// Tracé : clic = sommet, double-clic = zone fermée (3 sommets au moins). Le bouton gauche est gardé par le plugin
// pendant le tracé (appui, glisser, relâchement, double-clic) : la carte ne bouge pas aux clics ; molette (zoom) et
// clavier laissés à OpenCPN.
bool BathyView_pi::EditMouse(wxMouseEvent& e) {
  wxWindow* win = wxDynamicCast(e.GetEventObject(), wxWindow);
  const CanvasVp* cv = nullptr;
  for (const CanvasVp& c : m_canvasVp) {
    if (!c.ok) continue;
    if (c.win == win) { cv = &c; break; }
    if (!cv) cv = &c;
  }
  if (!cv) return false;
  // coordonnées souris (points) -> pixels du point de vue (écrans haute densité), comme pour le bandeau
  double k = 1.0;
  if (win && win->GetClientSize().x > 0 && cv->vp.pix_width > 0) {
    k = (double)cv->vp.pix_width / win->GetClientSize().x;
    if (std::fabs(k - 1.0) < 0.05) k = 1.0;
  }
  const wxPoint p((int)std::lround(e.GetX() * k), (int)std::lround(e.GetY() * k));
  PlugIn_ViewPort vp = cv->vp;
  double lat = 0, lon = 0;
  GetCanvasLLPix(&vp, p, &lat, &lon);
  if (!std::isfinite(lat) || !std::isfinite(lon)) return false;
  if (e.LeftDown()) return true;
  if (e.LeftDClick()) {
    if (m_editPoly.size() >= 3) {
      m_editState = 2;
      m_editHoverOn = false;
      RefreshEditDialog();
      RequestRefresh(GetOCPNCanvasWindow());
    }
    return true;
  }
  if (e.LeftUp()) {
    if (!m_editPoly.empty()) {  // même point que le sommet précédent (second clic d'un double-clic) : ignoré
      wxPoint2DDouble q;
      GetDoubleCanvasPixLL(&vp, &q, m_editPoly.back().y, m_editPoly.back().x);
      if (std::fabs(q.m_x - p.x) < 4 && std::fabs(q.m_y - p.y) < 4) return true;
    }
    m_editPoly.emplace_back(lon, lat);
    m_editHover = wxRealPoint(lon, lat);
    m_editHoverOn = true;
    RefreshEditDialog();
    RequestRefresh(GetOCPNCanvasWindow());
    return true;
  }
  if ((e.Moving() || e.Dragging()) && !m_editPoly.empty()) {  // trait du dernier sommet au curseur
    m_editHover = wxRealPoint(lon, lat);
    m_editHoverOn = true;
    RequestRefresh(GetOCPNCanvasWindow());
  }
  return e.Dragging() && e.LeftIsDown();  // glisser bouton gauche : pas de déplacement de la carte
}

bool BathyView_pi::KeyboardEventHook(wxKeyEvent& e) {
  if (m_editState != 1 || e.GetKeyCode() != WXK_ESCAPE) return false;
  CancelEditDraw();
  return true;
}

bool BathyView_pi::EditVisible() const {
  if (m_editState != 0 && !m_editPoly.empty()) return true;
  return m_set.shown && m_set.rejectedShow && (!m_rejPts.empty() || m_rejTruncated);
}

void BathyView_pi::RenderEdit(wxDC* dc, PlugIn_ViewPort* vp) {
  if (!m_renderer || !EditVisible()) return;
  BathyRenderer::EditOverlay o;
  if (m_set.shown && m_set.rejectedShow) o.rejected = &m_rejPts;
  o.poly = m_editPoly;
  o.closed = m_editState == 2;
  o.hoverOn = m_editState == 1 && m_editHoverOn;
  o.hover = m_editHover;
  if (dc) m_renderer->RenderEditDC(*dc, vp, o);
  else m_renderer->RenderEditGL(vp, o);
}

void BathyView_pi::RejectedShowChanged() {
  SaveConfig();
  m_rejEpoch = 0;  // relue tout de suite
  UpdateRejected();
  UpdateCursorText();
  RequestRefresh(GetOCPNCanvasWindow());
}

void BathyView_pi::StopRejected() {
  if (m_rejThread.joinable()) m_rejThread.join();
  m_rejLoad.reset();
}

// Couche « Sondes rejetées » : emprise de la vue élargie d'un quart, relue quand la vue en sort, quand la base change
// (fin d'une opération) ou, si la couche était limitée, à chaque nouvelle vue ; jamais pendant un déplacement
void BathyView_pi::UpdateRejected() {
  if (m_rejLoad && m_rejLoad->done) {  // lecture finie
    if (m_rejThread.joinable()) m_rejThread.join();
    m_rejPts.swap(m_rejLoad->pts);
    m_rejTruncated = m_rejLoad->truncated;
    m_rejLoad.reset();
    RequestRefresh(GetOCPNCanvasWindow());
  }
  if (!m_set.rejectedShow || !m_set.shown || m_set.dbFolder.empty() || m_dbSources.empty() || !m_vpValid) {
    if (!m_rejPts.empty() || m_rejTruncated) {
      std::vector<RejectedSounding>().swap(m_rejPts);
      m_rejTruncated = false;
      RequestRefresh(GetOCPNCanvasWindow());
    }
    m_rejEpoch = 0;
    return;
  }
  if (m_rejLoad) return;  // une lecture à la fois
  const double* v = m_vpBox;
  const bool inside = v[0] >= m_rejBox[0] && v[1] <= m_rejBox[1] && v[2] >= m_rejBox[2] && v[3] <= m_rejBox[3];
  const bool sameView = std::equal(v, v + 4, m_rejView);
  if (m_rejEpoch == m_dbEpoch && m_rejFolder == m_set.dbFolder && inside && (!m_rejTruncated || sameView)) return;
  if (m_rejEpoch && (wxGetLocalTimeMillis() - m_vpMoveTime).ToDouble() < 300) return;  // carte en mouvement
  const double w = v[1] - v[0], h = v[3] - v[2];
  const double box[4] = {v[0] - w * 0.25, v[1] + w * 0.25, v[2] - h * 0.25, v[3] + h * 0.25};
  std::copy(box, box + 4, m_rejBox);
  std::copy(v, v + 4, m_rejView);
  m_rejEpoch = m_dbEpoch;
  m_rejFolder = m_set.dbFolder;
  auto load = std::make_shared<RejectedLoad>();
  m_rejLoad = load;
  const std::string folder = m_set.dbFolder;
  const double b0 = box[0], b1 = box[1], b2 = box[2], b3 = box[3];
  m_rejThread = std::thread([load, folder, b0, b1, b2, b3]() {
    BathyDb db;  // connexion à part, comme la vue de la base
    std::string err;
    if (db.open(folder, err, 0, DbKind::Depth) && db.rejectedIn(b0, b1, b2, b3, load->pts, err, 0, kRejectedMax + 1) &&
        load->pts.size() > kRejectedMax) {
      load->pts.resize(kRejectedMax);
      load->truncated = true;
    }
    load->done = true;
  });
}

// Sonde rejetée la plus proche du curseur (6 pixels au plus) : profondeur à la référence d'origine de la source
wxString BathyView_pi::RejectedCursorText() const {
  if (!m_set.shown || !m_set.rejectedShow || m_rejPts.empty()) return wxString();
  const double ppd = std::max(m_lastPpd, 1e-3);  // pixels par degré de longitude
  const double c = std::max(std::cos(m_curLat * M_PI / 180.0), 1e-3);
  const RejectedSounding* best = nullptr;
  double bd = 6.0 * 6.0;
  for (const RejectedSounding& r : m_rejPts) {
    const double dx = (r.lon - m_curLon) * ppd, dy = (r.lat - m_curLat) * ppd / c;
    const double d = dx * dx + dy * dy;
    if (d <= bd) { bd = d; best = &r; }
  }
  if (!best) return wxString();
  wxString t = wxString::Format(U8("Sonde rejetée %.2f %s (réf. d'origine, %s)"), best->z * m_set.depthK,
                                m_set.depthUnit, best->why == kSoundManual ? U8("édition") : U8("filtre"));
  for (const auto& d : m_dbSources)
    if (d.id == best->src) {
      wxString n = wxString::FromUTF8(d.name.c_str());
      if (n.size() > 28) n = n.Left(26) + "..";
      t += "  [" + n + "]";
    }
  return t;
}

// Suppression d'une édition : retour exact en arrière par le réimport des sources concernées (A-VALIDER Q64 e).
// Les fichiers d'origine sont vérifiés d'abord ; la fenêtre d'import (réglages de chaque source, relecture
// imposée) s'ouvre par groupe de sources aux mêmes réglages ; l'édition n'est retirée qu'une fois tout validé.
void BathyView_pi::DbRemoveSoundingEdit(const std::string& uuid, wxWindow* parent) {
  if (DbBusy() || m_set.dbFolder.empty()) return;
  SoundingEditSet set;
  std::string err;
  if (!set.load(m_set.dbFolder, err)) {
    wxMessageBox(W8(err.c_str()), "BathyView", wxOK | wxICON_WARNING, parent);
    return;
  }
  const SoundingEdit* e = nullptr;
  for (const SoundingEdit& x : set.edits())
    if (x.uuid == uuid) e = &x;
  if (!e) return;
  double lo0, lo1, la0, la1;
  e->bounds(lo0, lo1, la0, la1);
  std::vector<DbSource> hit;  // sources concernées : visées par l'édition et dont l'emprise touche la zone
  wxString missing;
  int nMissing = 0;
  for (const DbSource& d : m_dbSources) {
    if (!e->appliesTo(d.name) || d.lonMax < lo0 || d.lonMin > lo1 || d.latMax < la0 || d.latMin > la1) continue;
    hit.push_back(d);
    if (d.path.empty() || !wxFileExists(W8(d.path.c_str())))
      if (nMissing++ < 8) missing += "\n  " + W8((d.path.empty() ? d.name : d.path).c_str());
  }
  const auto removeOnly = [&]() {
    SoundingEditSet s2;
    std::string e2;
    if (!s2.load(m_set.dbFolder, e2) || !s2.remove(uuid) || !s2.save(m_set.dbFolder, e2)) {
      wxMessageBox(W8(e2.c_str()), "BathyView", wxOK | wxICON_WARNING, parent);
      return false;
    }
    return true;
  };
  if (hit.empty()) {
    if (wxMessageBox(U8("Supprimer cette édition ? Aucune source de la base n'est concernée."), "BathyView",
                     wxYES_NO | wxICON_QUESTION, parent) == wxYES)
      removeOnly();
    return;
  }
  if (nMissing) {
    wxMessageBox(wxString::Format(U8("%d fichier(s) d'origine introuvable(s) :"), nMissing) + missing +
                     U8("\n\nL'édition ne peut être supprimée qu'en réimportant les sources concernées : remettre "
                        "les fichiers à leur place."),
                 "BathyView", wxOK | wxICON_WARNING, parent);
    return;
  }
  if (wxMessageBox(wxString::Format(U8("Supprimer cette édition ? Les %d source(s) concernée(s) vont être relues "
                                       "depuis leurs fichiers d'origine (durée comparable à l'import), avec leurs "
                                       "réglages d'import : la fenêtre d'import s'ouvre pour les vérifier."),
                                    (int)hit.size()),
                   "BathyView", wxYES_NO | wxICON_QUESTION, parent) != wxYES)
    return;
  // une fenêtre d'import par groupe de sources aux mêmes réglages (chaque source garde les siens)
  std::map<std::string, std::vector<DbSource>> groups;
  for (const DbSource& d : hit) groups[d.params].push_back(d);
  std::vector<LayerParams> params;
  std::vector<std::vector<int64_t>> replace;
  for (const auto& g : groups) {
    ImportDialog dlg(parent, this, &g.second);
    dlg.ForceReread();
    if (dlg.ShowModal() != wxID_OK) return;  // abandon : rien de changé
    const std::vector<LayerParams>& p = dlg.Params();
    for (size_t i = 0; i < p.size() && i < g.second.size(); ++i) {
      params.push_back(p[i]);
      replace.push_back({g.second[i].id});
    }
  }
  if (params.empty() || DbBusy() || !removeOnly()) return;
  DbImport(params, "", replace);
}

// ======================================================= contacts du sonar latéral (T19e)
// A-VALIDER Q69 : reçus de HydroBridge (contrat C2, abonnement « contacts »), montrés tout de suite, rangés dans la base
// d'imagerie dès qu'elle est libre ; validés ou rejetés par l'utilisateur, rien n'est écrit chez HydroBridge
namespace {
constexpr double kContactLabelScale = 20000;  // étiquettes à partir de 1:20 000
constexpr double kContactOutlineScale = 5000;  // contours à partir de 1:5 000 (A-VALIDER Q70 b)
constexpr double kContactPickPx = 24;
int ContactKindIndex(const std::string& k) { return k == "wreck" ? 0 : k == "rock" ? 1 : k == "structure" ? 2 : 3; }
}  // namespace

void BathyView_pi::LoadContacts(BathyDb* db) {
  std::string err;
  m_contactBase.clear();
  m_contactErr.clear();
  if (db && !db->contacts(m_contactBase, err)) m_contactErr = err;
  err.clear();
  m_contactChoicesOk = m_contactChoices.load(m_set.dbFolder, err);
  if (!m_contactChoicesOk) m_contactErr = err;
  RebuildContacts();
}

void BathyView_pi::RebuildContacts() {
  m_contacts = m_contactBase;
  for (const ContactUpdate& u : m_contactHold) ApplyContactUpdate(m_contacts, u, m_contactChoices);
  if (m_contactDlg) m_contactDlg->RefreshAll();
  RequestRefresh(GetOCPNCanvasWindow());
}

void BathyView_pi::ContactsTick() {
  if (m_live && m_set.liveOn) {
    std::vector<bathycore::c2::ContactBatch> got;
    m_live->takeContacts(got);
    for (const auto& b : got) {
      ContactUpdate u;
      u.remove = b.remove;
      for (size_t k = 0; k < b.contacts.size(); ++k) {
        const bathycore::c2::Contact& c = b.contacts[k];
        DbContact d;
        d.uuid = c.id;
        d.session = b.session;
        d.product = b.product;
        d.t = c.t;
        d.lat = c.lat;
        d.lon = c.lon;
        d.kind = c.kind;
        d.name = c.label;
        d.note = c.note;
        d.lengthM = c.lengthM;
        d.widthM = c.widthM;
        d.heightM = c.heightM;
        d.simulated = c.simulated;
        d.outline = c.outline;
        if (k < b.thumbs.size() && !b.thumbs[k].empty()) {
          d.thumb = b.thumbs[k];
          std::copy(c.thumbBox, c.thumbBox + 4, d.box);
        }
        u.contacts.push_back(std::move(d));
      }
      m_contactHold.push_back(std::move(u));
    }
    if (!got.empty()) RebuildContacts();
  }
  // rangement : base d'imagerie libre, choix lisibles (un contact supprimé et choisi doit être gardé)
  if (m_contactHold.empty() || m_contactJob || m_liveJob || m_liveImgJob || m_liveBottomJob || m_dbBusy ||
      m_dbThread.joinable() || !ContactsEditable())
    return;
  const wxLongLong now = wxGetLocalTimeMillis();
  if (SinceMs(now, m_contactTryMs) < 1000) return;
  m_contactTryMs = now;
  auto job = std::make_shared<ContactJob>();
  job->n = m_contactHold.size();
  const std::vector<ContactUpdate> updates = m_contactHold;
  const ContactChoices choices = m_contactChoices;
  job->err = pd::tr("échec");
  m_contactJob = job;
  m_dbJobQuiet = true;
  StartDbJob(pd::tr("Contacts"),
             [job, updates, choices](BathyDb& db, std::string& err, const DbProgress&) {
               job->ok = db.applyContacts(updates, choices, err, &job->all);
               job->err = err;
               return job->ok;
             },
             DbKind::Imagery);
  if (!m_dbThread.joinable()) m_contactJob.reset();
}

bool BathyView_pi::ContactShown(const DbContact& c) const {
  return m_set.contactsRejected || m_contactChoices.state(c.uuid) != ContactState::Rejected;
}

bool BathyView_pi::ContactsVisible() const { return m_set.shown && m_set.contactsShow && !m_contacts.empty(); }

void BathyView_pi::RenderContacts(wxDC* dc, PlugIn_ViewPort* vp) {
  if (!m_renderer || !ContactsVisible()) return;
  const bool labels = vp->chart_scale > 0 && vp->chart_scale <= kContactLabelScale;
  const bool outlines = vp->chart_scale > 0 && vp->chart_scale <= kContactOutlineScale;  // contours (T19e, suite)
  std::vector<BathyRenderer::ContactMark> marks;
  for (const DbContact& c : m_contacts) {
    if (!ContactShown(c)) continue;
    BathyRenderer::ContactMark m;
    m.lat = c.lat;
    m.lon = c.lon;
    m.kind = ContactKindIndex(c.kind);
    m.state = (int)m_contactChoices.state(c.uuid);
    m.selected = m_contactDlg && m_contactDlg->IsShown() && c.uuid == m_contactSel;
    if (labels)
      m.label = wxString::FromUTF8(ContactLabel(c, m_set.depthK, m_set.depthUnit.ToStdString(wxConvUTF8)).c_str());
    if (outlines)
      for (const auto& v : c.outline) m.outline.emplace_back(v[1], v[0]);
    marks.push_back(m);
  }
  if (dc) m_renderer->RenderContactsDC(*dc, vp, marks, m_set.fontSize);
  else m_renderer->RenderContactsGL(vp, marks, m_set.fontSize);
}

std::string BathyView_pi::ContactNear(double lat, double lon) const {
  std::string best;
  if (!ContactsVisible()) return best;
  double bd = kContactPickPx;
  for (const CanvasVp& cv : m_canvasVp) {
    if (!cv.ok) continue;
    PlugIn_ViewPort vp = cv.vp;
    wxPoint2DDouble at;
    GetDoubleCanvasPixLL(&vp, &at, lat, lon);
    if (at.m_x < 0 || at.m_y < 0 || at.m_x > vp.pix_width || at.m_y > vp.pix_height) continue;
    for (const DbContact& c : m_contacts) {
      if (!ContactShown(c)) continue;
      wxPoint2DDouble p;
      GetDoubleCanvasPixLL(&vp, &p, c.lat, c.lon);
      const double d = std::hypot(p.m_x - at.m_x, p.m_y - at.m_y);
      if (d < bd) {
        bd = d;
        best = c.uuid;
      }
    }
  }
  return best;
}

void BathyView_pi::UpdateContactsMenu(bool rebuild) {
  if (rebuild && m_ctxContactsId >= 0) {  // langue changée : texte refait
    RemoveCanvasContextMenuItem(m_ctxContactsId);
    m_ctxContactsId = -1;
  }
  if (m_ctxContactsId < 0)
    m_ctxContactsId = AddCanvasContextMenuItem(new wxMenuItem(nullptr, wxID_ANY, U8("Contacts…")), this);
}

void BathyView_pi::ShowContacts(const std::string& select) {
  if (!m_contactDlg) m_contactDlg = new ContactDialog(GetOCPNCanvasWindow(), this);
  if (!select.empty()) m_contactSel = select;
  m_contactDlg->RefreshAll();
  m_contactDlg->Show();
  m_contactDlg->Raise();
  RequestRefresh(GetOCPNCanvasWindow());
}

void BathyView_pi::SelectContact(const std::string& uuid) {
  if (uuid == m_contactSel) return;
  m_contactSel = uuid;
  RequestRefresh(GetOCPNCanvasWindow());
}

void BathyView_pi::ContactsShowChanged() {
  SaveConfig();
  RequestRefresh(GetOCPNCanvasWindow());
}

bool BathyView_pi::SaveContactChoices(wxWindow* parent) {
  std::string err;
  if (m_contactChoices.save(m_set.dbFolder, err)) return true;
  wxMessageBox(W8(err.c_str()), "BathyView", wxOK | wxICON_WARNING, parent);
  return false;
}

void BathyView_pi::SetContactState(const std::string& uuid, ContactState s, wxWindow* parent) {
  if (!ContactsEditable()) return;
  for (const DbContact& c : m_contacts) {
    if (c.uuid != uuid) continue;
    const ContactChoices before = m_contactChoices;
    m_contactChoices.set(c, s);
    if (!SaveContactChoices(parent)) m_contactChoices = before;
    break;
  }
  RebuildContacts();
}

// Contact supprimé dans HydroBridge : le choix oublié, le message « supprimé » le retire de la base
void BathyView_pi::DropContact(const std::string& uuid, wxWindow* parent) {
  if (!ContactsEditable()) return;
  const ContactChoices before = m_contactChoices;
  m_contactChoices.forget(uuid);
  if (!SaveContactChoices(parent)) {
    m_contactChoices = before;
    return;
  }
  ContactUpdate u;
  u.remove = true;
  u.contacts.resize(1);
  u.contacts[0].uuid = uuid;
  m_contactHold.push_back(std::move(u));
  RebuildContacts();
}

void BathyView_pi::CenterOnContact(const std::string& uuid) {
  for (const DbContact& c : m_contacts)
    if (c.uuid == uuid) JumpToPosition(c.lat, c.lon, m_vpPpm > 0 ? m_vpPpm : 1.0);
}
