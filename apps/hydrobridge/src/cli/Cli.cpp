// OpenBathy - HydroBridge : ligne de commande (info, rejeu, export)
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

#include "cli/Cli.h"

#include "app/App.h"
#include "app/Config.h"
#include "app/Csb.h"
#include "app/Exports.h"
#include "app/Lang.h"
#include "cli/RawSession.h"
#include "cli/Sonar.h"
#include "io/Message.h"
#include "io/NavForwarder.h"
#include "service/Journal.h"
#include "service/Service.h"

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Number.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Time.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <system_error>
#include <thread>

namespace hb::cli {

namespace fs = std::filesystem;
namespace model = bathycore::model;
using bathycore::util::Format;
using bathycore::util::JsonWriter;
using bathycore::util::Tr;
using service::CsvResult;
using service::ExportCsv;
using service::FindJournals;
using service::JournalFile;
using service::OpenJournal;
using service::ReadSoundings;
using service::TextUtcNs;

namespace {

// Nom de capteur affiché : « Sondeur SD (DPT, …) », écrit en français dans les journaux, dans la langue de l'utilisateur
std::string SensorText(const std::string& s) {
  return s.rfind("Sondeur ", 0) == 0 ? Format(Tr("Sondeur {0}"), {s.substr(8)}) : s;
}

constexpr int kOk = 0, kFail = 1, kUsage = 2;

// Options : nom canonique → noms acceptés (français, anglais)
struct OptSpec {
  const char* name;
  bool value;
  std::vector<const char*> aliases;
};
const std::vector<OptSpec>& Options() {
  static const std::vector<OptSpec> v = {
      {"aide", false, {"--aide", "--help", "-h"}},
      {"langue", true, {"--langue", "--language"}},
      {"json", false, {"--json"}},
      {"sortie", true, {"--sortie", "--output"}},
      {"remplacer", false, {"--remplacer", "--replace"}},
      {"rejetees", false, {"--rejetees", "--rejetées", "--include-rejected"}},
      {"servir", false, {"--servir", "--serve"}},
      {"vitesse", true, {"--vitesse", "--speed"}},
      {"config", true, {"--config"}},
      {"pashr", true, {"--pashr"}},  // répétable : une connexion par occurrence
      {"latence", true, {"--latence", "--latency"}},  // répétable : une clé par occurrence (T10b)
      {"decalage", true, {"--decalage", "--décalage", "--offset"}},  // sonar (T14c, A-VALIDER Q46 g)
      {"mosaique", false, {"--mosaique", "--mosaïque", "--mosaic"}},  // sonar (T14d, A-VALIDER Q48)
      {"levier", true, {"--levier", "--lever-arm"}},
      {"pixel", true, {"--pixel"}},
      {"sondes", false, {"--sondes", "--soundings"}},  // sonar (T14f, A-VALIDER Q51)
      {"classes", true, {"--classes"}},  // sonar (T19i, A-VALIDER Q73)
      {"immersion", true, {"--immersion", "--draft"}},  // sonar (T14g, A-VALIDER Q51 i, Q52)
      {"ecran", true, {"--ecran", "--écran", "--display"}},  // sonar (T14g, A-VALIDER Q48 b 2, Q52)
      {"produit", true, {"--produit", "--product"}},  // export (T19h, A-VALIDER Q71)
      {"debut", true, {"--debut", "--début", "--start"}},
      {"fin", true, {"--fin", "--end"}},
      {"csv", false, {"--csv"}},
      {"cc0", false, {"--cc0"}},
      {"sonar", true, {"--sonar"}},  // rejeu --servir : journal relu en direct (T19b), répétable
  };
  return v;
}

std::string Command(const std::string& a) {
  if (a == "info") return "info";
  if (a == "rejeu" || a == "replay") return "rejeu";
  if (a == "export") return "export";
  if (a == "sonar") return "sonar";
  return std::string();
}

struct Parsed {
  std::string command;
  std::vector<std::string> positional;
  std::map<std::string, std::string> opts;
  std::vector<std::string> pashr;  // valeurs de --pashr, dans l'ordre
  std::vector<std::string> latency;  // valeurs de --latence, dans l'ordre
  std::vector<std::string> sonarLogs;  // valeurs de --sonar, dans l'ordre (T19b)
  std::string bad;  // option inconnue ou sans valeur
  bool has(const char* k) const { return opts.count(k) > 0; }
  std::string get(const char* k) const {
    auto it = opts.find(k);
    return it == opts.end() ? std::string() : it->second;
  }
};

Parsed Parse(const std::vector<std::string>& args) {
  Parsed p;
  size_t i = 1;
  if (i < args.size() && !Command(args[i]).empty()) p.command = Command(args[i++]);
  for (; i < args.size(); ++i) {
    const std::string& a = args[i];
    if (a.size() > 1 && a[0] == '-') {
      const OptSpec* spec = nullptr;
      for (const auto& o : Options())
        for (const char* al : o.aliases)
          if (a == al) spec = &o;
      if (!spec || (spec->value && i + 1 >= args.size())) {
        if (p.bad.empty()) p.bad = a;
        continue;
      }
      p.opts[spec->name] = spec->value ? args[++i] : std::string("1");
      if (std::string(spec->name) == "pashr") p.pashr.push_back(p.opts[spec->name]);
      if (std::string(spec->name) == "latence") p.latency.push_back(p.opts[spec->name]);
      if (std::string(spec->name) == "sonar") p.sonarLogs.push_back(p.opts[spec->name]);
    } else {
      p.positional.push_back(a);
    }
  }
  return p;
}

void SetCliLanguage(const Parsed& p) {
  app::Language l = app::SystemLanguage();
  std::string text;
  const std::string cfg = app::ResolveConfigPath(p.get("config"));
  if (!cfg.empty() && bathycore::util::ReadWholeFile(cfg, text)) {
    app::AppConfig c;
    std::vector<std::string> errors;
    if (app::ParseConfig(text, c, errors)) app::ParseLanguage(c.language, l);
  }
  if (p.has("langue")) app::ParseLanguage(p.get("langue"), l);
  app::SetLanguage(l);
}

void HelpGeneral(const CliContext& c) {
  c.out(Tr("usage : hydrobridge [--config <fichier>] [--version] [--nouveau-code]   (service)"));
  c.out(Tr("        hydrobridge <commande> [options]   (hydrobridge <commande> --aide : détail)"));
  c.out(Tr("commandes :"));
  c.out(Tr("  info     décrit un brut (.hbr.mcap), un journal de sondes (.hbj) ou un dossier de session"));
  c.out(Tr("  rejeu    recalcule les sondes d'une session à partir du brut ; --servir : la sert à BathyView"));
  c.out(Tr("  export   écrit les sondes d'un journal en CSV (lisible par BathyView)"));
  c.out(Tr("           ; --produit : mosaïques, contacts, recettes, CSB de l'OHI"));
  c.out(Tr("  sonar    recale l'heure des journaux sonar d'écran (.sl2, .sl3, Humminbird .DAT, Garmin .RSD) sur la"));
  c.out(Tr("           navigation d'une session"));
  c.out(Tr("           (et journaux de sonar latéral XTF, EdgeTech JSF)"));
  c.out(Tr("           ; --mosaique : mosaïque du sonar latéral en GeoTIFF"));
  c.out(Tr("           ; --sondes : sondes du journal avec les attributs de fond (.hbj)"));
  c.out(Tr("           ; --classes : classes de fond d'après la force de l'écho"));
  c.out(Tr("option de toutes les commandes : --langue fr|en|ru"));
}

void HelpInfo(const CliContext& c) {
  c.out(Tr("usage : hydrobridge info <brut .hbr.mcap | journal .hbj | dossier de session> [--json]"));
  c.out(Tr("  décrit la session : fichiers, connexions, événements ; sondes par flux et par état"));
  c.out(Tr("  --json   sortie JSON (clés anglaises) pour les outils"));
}

void HelpReplay(const CliContext& c) {
  c.out(Tr("usage : hydrobridge rejeu <dossier de session | brut .hbr.mcap> [--sortie <dossier>] [--remplacer]"));
  c.out(Tr("        hydrobridge rejeu <dossier de session | brut .hbr.mcap> --servir [--vitesse <x>] [--sonar <journal>] [--config <fichier>]"));
  c.out(Tr("  recalcule les sondes avec la recette « direct » et l'immersion des sondeurs enregistrée dans le brut ;"));
  c.out(Tr("  nouveau journal marqué « rejeu » ; le brut n'est jamais modifié"));
  c.out(Tr("  --sortie <dossier>   dossier du nouveau journal (par défaut : <session>/rejeu)"));
  c.out(Tr("  --remplacer          remplace le journal de la même session déjà dans ce dossier"));
  c.out(Tr("  --servir             sert la session rejouée à BathyView comme le direct et renvoie la navigation"));
  c.out(Tr("                       vers OpenCPN (réseau et renvoi de la configuration) ; Ctrl+C pour arrêter"));
  c.out(Tr("                       mosaïques du sonar latéral de la session (sonar --mosaique) envoyées en tuiles"));
  c.out(Tr("                       à BathyView une fois la session rejouée"));
  c.out(Tr("                       sondes des journaux d'écran (sonar --sondes) envoyées de même"));
  c.out(Tr("  --vitesse <x>        rythme du rejeu servi : 1 = celui d'origine (0,1 à 100)"));
  c.out(Tr("  --sonar <journal>    relit un journal d'écran (.sl2, .sl3, Humminbird .DAT, Garmin .RSD) au rythme du"));
  c.out(Tr("                       rejeu servi : mosaïque du sonar latéral construite en direct et envoyée en tuiles"));
  c.out(Tr("                       à BathyView pendant le rejeu ;"));
  c.out(Tr("                       journaux de sonar latéral XTF et EdgeTech JSF aussi ;"));
  c.out(Tr("                       provisoire : celle de sonar --mosaique, si elle existe, la remplace à la fin ;"));
  c.out(Tr("                       répétable, un journal à la fois"));
  c.out(Tr("  --pashr <connexion>=<variante>"));
  c.out(Tr("                       variante de $PASHR essayée pour ce rejeu (novatel, sbg, sbg_wassp) au lieu de"));
  c.out(Tr("                       celle enregistrée : sens du pilonnement ; répétable, une connexion à la fois"));
  c.out(Tr("  --latence <clé>=<s>  latence essayée pour ce rejeu (0 à 5 s) au lieu de celle enregistrée : clé d'un"));
  c.out(Tr("                       sondeur (n2k/35, nmea/SD) ou connexion (n2k : cap, assiette, pilonnement) ;"));
  c.out(Tr("                       répétable, une clé à la fois"));
}

// --pashr <connexion>=<variante> : variante de $PASHR remplacée pour ce rejeu seulement (A-VALIDER Q35 a)
bool ApplyPashrOptions(const Parsed& p, const CliContext& c, RawSessionInfo& s) {
  for (const std::string& v : p.pashr) {
    const size_t eq = v.find('=');
    if (eq == std::string::npos || eq == 0 || eq + 1 >= v.size()) {
      c.err(Format(Tr("--pashr : <connexion>=<variante> attendu : {0}"), {v}));
      return false;
    }
    const std::string conn = v.substr(0, eq), variant = v.substr(eq + 1);
    if (!process::PashrVariant(variant)) {
      c.err(Format(Tr("--pashr : variante inconnue : {0} (novatel, sbg ou sbg_wassp)"), {variant}));
      return false;
    }
    std::string names;
    bool known = false;
    for (const auto& src : s.sources) {
      known = known || src.name == conn;
      names += (names.empty() ? "" : ", ") + src.name;
    }
    if (!known) {
      c.err(Format(Tr("--pashr : connexion absente du brut : {0} (connexions : {1})"), {conn, names}));
      return false;
    }
    auto it = s.recipe.pashrVariant.find(conn);
    const std::string before = it == s.recipe.pashrVariant.end() ? Tr("non réglée") : it->second;
    s.recipe.pashrVariant[conn] = variant;
    c.out(Format(Tr("variante de $PASHR de {0} pour ce rejeu : {1} (enregistrée : {2})"), {conn, variant, before}));
  }
  return true;
}

std::string Seconds(double s, bool sign);

// --latence <clé>=<s> : latence d'un sondeur (« connexion/émetteur ») ou d'une connexion (« connexion ») remplacée
// pour ce rejeu seulement (A-VALIDER Q38 b) ; 0 à 5 s
bool ApplyLatencyOptions(const Parsed& p, const CliContext& c, RawSessionInfo& s) {
  for (const std::string& v : p.latency) {
    const size_t eq = v.find('=');
    if (eq == std::string::npos || eq == 0 || eq + 1 >= v.size()) {
      c.err(Format(Tr("--latence : <clé>=<secondes> attendu : {0}"), {v}));
      return false;
    }
    const std::string key = v.substr(0, eq);
    std::string num = v.substr(eq + 1);
    std::replace(num.begin(), num.end(), ',', '.');
    double sec = 0;
    if (!bathycore::util::ParseNumber(num, '.', sec) || !(sec >= 0 && sec <= 5)) {
      c.err(Format(Tr("--latence : latence invalide : {0} (0 à 5 s)"), {v.substr(eq + 1)}));
      return false;
    }
    const size_t slash = key.find('/');
    const std::string conn = key.substr(0, slash);
    std::string names;
    const process::RecipeSource* src = nullptr;
    for (const auto& x : s.sources) {
      if (x.name == conn) src = &x;
      names += (names.empty() ? "" : ", ") + x.name;
    }
    if (!src) {
      c.err(Format(Tr("--latence : connexion absente du brut : {0} (connexions : {1})"), {conn, names}));
      return false;
    }
    const int64_t ns = std::llround(sec * 1e9);
    if (slash == std::string::npos) {  // connexion : messages sans heure, sauf les sondeurs
      auto it = s.recipe.connectionLatencyNs.find(conn);
      const int64_t before = it == s.recipe.connectionLatencyNs.end() ? 0 : it->second;
      if (ns > 0) s.recipe.connectionLatencyNs[conn] = ns;
      else s.recipe.connectionLatencyNs.erase(conn);
      c.out(Format(Tr("latence de {0} (navigation) pour ce rejeu : {1} s (enregistrée : {2} s)"),
                   {conn, Seconds(sec, false), Seconds(double(before) * 1e-9, false)}));
      continue;
    }
    // sondeur : émetteur NMEA 0183, ou adresse NMEA 2000 (0 à 251 en chiffres sans zéro devant)
    const std::string dev = key.substr(slash + 1);
    bool ok = !dev.empty() && dev.find('/') == std::string::npos;
    if (ok && src->encoding.compare(0, 4, "n2k-") == 0) {
      ok = dev.size() <= 3 && std::all_of(dev.begin(), dev.end(), [](char ch) { return ch >= '0' && ch <= '9'; }) &&
           (dev.size() == 1 || dev[0] != '0') && std::atoi(dev.c_str()) <= 251;
    }
    if (!ok) {
      c.err(Format(Tr("--latence : sondeur invalide : {0} (<connexion>/<émetteur> ou <connexion>/<adresse 0 à 251>)"),
                   {key}));
      return false;
    }
    auto& m = s.recipe.sounderLatencyNs;
    auto it = m.find(key);
    if (it == m.end()) it = m.find(conn);  // réglage de toute la connexion
    const int64_t before = it == m.end() ? 0 : it->second;
    m[key] = ns;
    if (ns == 0 && m.find(conn) == m.end()) m.erase(key);  // rien à masquer : pas de 0 dans la recette
    c.out(Format(Tr("latence du sondeur {0} pour ce rejeu : {1} s (enregistrée : {2} s)"),
                 {key, Seconds(sec, false), Seconds(double(before) * 1e-9, false)}));
  }
  return true;
}

void HelpExport(const CliContext& c) {
  c.out(Tr("usage : hydrobridge export <journal .hbj | dossier de session> [--sortie <fichier.csv>] [--rejetees] [--remplacer]"));
  c.out(Tr("        hydrobridge export <dossier de session> --produit <produit> [--sortie <dossier>] [--remplacer]"));
  c.out(Tr("  --sortie <fichier.csv>   par défaut : à côté du journal, même nom en .csv"));
  c.out(Tr("  --rejetees               garde les sondes rejetées (colonne quality)"));
  c.out(Tr("  --remplacer              remplace un fichier existant"));
  c.out(Tr("  session simulée : nom du fichier toujours en …_SIMULATION.csv"));
  c.out(Tr("  --debut <heure>, --fin <heure>   intervalle UTC (2026-12-23T14:05) : sondes, contacts et CSB"));
  c.out(Tr("  --produit <produit>      sondes (par défaut), sondes-journaux, mosaiques, contacts-gpx, contacts-geojson,"));
  c.out(Tr("                           classes-tif, classes-csv (classes de fond),"));
  c.out(Tr("                           recettes ou csb ; écrit dans le dossier de la session, ou --sortie <dossier>"));
  c.out(Tr("  --produit csb --cc0      CSB de l'OHI : réglages « csb » de hydrobridge.json (--config) ; --cc0 : vous"));
  c.out(Tr("                           acceptez que ces données soient versées au domaine public (CC0 1.0) si vous les"));
  c.out(Tr("                           transmettez ; HydroBridge n'envoie rien ; --csv : CSV et métadonnées JSON"));
  c.out(Tr("  BathyView : Format personnalisé, 1 ligne d'entête, virgule, X = colonne 3, Y = 2, Z = 4, date = 1"));
}

std::string Bytes(int64_t n) {
  char b[32];
  if (n >= 1000000000) std::snprintf(b, sizeof b, "%.1f %s", double(n) / 1e9, Tr("Go"));
  else if (n >= 1000000) std::snprintf(b, sizeof b, "%.1f %s", double(n) / 1e6, Tr("Mo"));
  else std::snprintf(b, sizeof b, "%.1f %s", double(n) / 1e3, Tr("ko"));
  return b;
}

std::string Duration(int64_t ns) {
  const int64_t s = std::max<int64_t>(0, ns / 1000000000);
  char b[32];
  std::snprintf(b, sizeof b, "%lld:%02lld:%02lld", static_cast<long long>(s / 3600),
                static_cast<long long>(s / 60 % 60), static_cast<long long>(s % 60));
  return b;
}

std::string FileName(const std::string& p) { return bathycore::util::U8Path(p).filename().u8string(); }

std::string Seconds(double s, bool sign) {
  char b[32];
  std::snprintf(b, sizeof b, sign ? "%+.2f" : "%.2f", s);
  return b;
}

// Horloge de la recette (consigne T10, A-VALIDER Q37 e) : « GNSS (n2k, PGN126992) — ordinateur +2.10 s — saut de
// -2.00 s à … », ou « ordinateur (aucune heure GNSS reçue) »
std::string ClockText(const process::RecipeClock& k, const std::vector<process::RecipeSource>& sources) {
  if (!k.gnss) return Tr("ordinateur (aucune heure GNSS reçue)");
  const std::string conn = k.source >= 0 && k.source < static_cast<int>(sources.size())
                               ? sources[static_cast<size_t>(k.source)].name
                               : std::string("?");
  std::string t = Format(Tr("GNSS ({0}, {1}) — ordinateur {2} s"),
                         {conn, k.sentence, Seconds(double(k.pcMinusGnssNs) * 1e-9, true)});
  for (const auto& j : k.jumps)
    t += Format(j.sourceChanged ? Tr(" — source changée, saut de {0} s à {1}") : Tr(" — saut de {0} s à {1}"),
                {Seconds(double(j.stepNs) * 1e-9, true), TextUtcNs(j.utcNs)});
  return t;
}

// Latences réglées (Q37 b, c) : « n2k/35 0.20 s · nmea/SD 0.20 s · n2k (navigation) 0.05 s » ; vide : aucune
std::string LatencyText(const process::RecipeOptions& o) {
  std::string t;
  const auto add = [&](const std::string& x) { t += (t.empty() ? "" : " · ") + x; };
  for (const auto& kv : o.sounderLatencyNs) add(kv.first + " " + Seconds(double(kv.second) * 1e-9, false) + " s");
  for (const auto& kv : o.connectionLatencyNs)
    add(Format(Tr("{0} (navigation) {1} s"), {kv.first, Seconds(double(kv.second) * 1e-9, false)}));
  return t;
}

// Nom d'un code fix (contrat C2 § 2 bis)
std::string FixName(int fix) {
  switch (fix) {
    case 0: return Tr("aucun fix");
    case 1: return Tr("autonome");
    case 2: return Tr("DGNSS");
    case 3: return Tr("précis");
    case 4: return Tr("RTK fixe");
    case 5: return Tr("RTK flottant");
    case 6: return Tr("estime");
    case 7: return Tr("manuel");
    case 8: return Tr("simulateur");
    default: return Format(Tr("code {0}"), {std::to_string(fix)});
  }
}

std::string Span(double s) {  // durée lisible : « 12 s », « 3 min 05 s », « 1 h 02 min »
  const long long n = static_cast<long long>(s + 0.5);
  char b[64];
  if (n < 60) std::snprintf(b, sizeof b, "%lld s", n);
  else if (n < 3600) std::snprintf(b, sizeof b, "%lld min %02lld s", n / 60, n % 60);
  else std::snprintf(b, sizeof b, "%lld h %02lld min", n / 3600, n / 60 % 60);
  return b;
}

// Qualité GNSS (T11, A-VALIDER Q39 f) : temps par code fix, périodes d'estime, positions écartées, changements
void PrintGnss(const CliContext& c, const process::RecipeGnssSummary& g) {
  std::string t;
  for (const auto& kv : g.fixSeconds)
    t += (t.empty() ? "" : ", ") + FixName(kv.first) + " " + Span(kv.second);
  c.out(Format(Tr("  GNSS : {0}"), {t.empty() ? Tr("aucune position") : t}));
  for (const auto& d : g.drPeriods)
    c.out(Format(d.hb ? Tr("    estime de HydroBridge (depuis {0}) : {1} → {2} ({3})")
                      : Tr("    estime du récepteur {0} : {1} → {2} ({3})"),
                 {d.receiver, TextUtcNs(d.startUtcNs), TextUtcNs(d.endUtcNs),
                  Span(double(d.endUtcNs - d.startUtcNs) * 1e-9)}));
  const auto count = [](uint64_t n, const char* one, const char* many) {
    return Format(Tr(n > 1 ? many : one), {std::to_string(n)});
  };
  c.out(Format(Tr("  positions écartées : {0}, {1}"),
               {count(g.jumps, "{0} saut", "{0} sauts"),
                count(g.frozen, "{0} position figée", "{0} positions figées")}));
  c.out(Format(Tr("  changements de récepteur : {0}"), {std::to_string(g.switches.size())}));
  for (const auto& sw : g.switches)
    c.out("    " + TextUtcNs(sw.utcNs) + "  " +
          (sw.from.empty() ? Format(Tr("premier récepteur {0}"), {sw.to}) : sw.from + " → " + sw.to));
}

void JsonGnss(JsonWriter& w, const process::RecipeGnssSummary& g) {
  w.key("gnss").beginObject().key("fix_s").beginObject();
  for (const auto& kv : g.fixSeconds) w.key(std::to_string(kv.first)).value(kv.second);
  w.endObject().key("dead_reckoning").beginArray();
  for (const auto& d : g.drPeriods)
    w.beginObject().key("by").value(d.hb ? "hydrobridge" : "receiver").key("receiver").value(d.receiver)
        .key("start_ns").value(d.startUtcNs).key("end_ns").value(d.endUtcNs).endObject();
  w.endArray().key("discarded").beginObject().key("jumps").value(g.jumps).key("frozen").value(g.frozen);
  w.endObject().key("switches").beginArray();
  for (const auto& sw : g.switches)
    w.beginObject().key("t_ns").value(sw.utcNs).key("from").value(sw.from).key("to").value(sw.to).endObject();
  w.endArray().endObject();
}

void JsonClock(JsonWriter& w, const process::RecipeClock& k, const std::vector<process::RecipeSource>& sources) {
  w.key("clock").beginObject().key("reference").value(k.gnss ? "gnss" : "system").key("connection");
  if (k.gnss && k.source >= 0 && k.source < static_cast<int>(sources.size()))
    w.value(sources[static_cast<size_t>(k.source)].name);
  else
    w.null();
  w.key("device").value(k.device).key("sentence").value(k.sentence).key("pc_minus_gnss_s");
  if (k.gnss) w.value(double(k.pcMinusGnssNs) * 1e-9); else w.null();
  w.key("marks").value(k.marks).key("rejected").value(k.rejected).key("jumps").beginArray();
  for (const auto& j : k.jumps)
    w.beginObject().key("utc_ns").value(j.utcNs).key("step_s").value(double(j.stepNs) * 1e-9).key("source_changed")
        .value(j.sourceChanged).endObject();
  w.endArray().endObject();
}

std::string EventText(const RawEventScan& e) {
  if (e.type == "session_start") return Tr("début de session");
  if (e.type == "session_end") return Tr("fin de session");
  if (e.type == "line_start") return Format(Tr("début de ligne {0}"), {std::to_string(e.line)});
  if (e.type == "line_end") return Format(Tr("fin de ligne {0}"), {std::to_string(e.line)});
  if (e.type == "source_lost")
    return Format(Tr("source « {0} » perdue : {1}"),
                  {e.connection, e.reason.empty() ? std::string("?") : std::string(app::Translate(e.reason.c_str()))});
  if (e.type == "source_back") return Format(Tr("source « {0} » active"), {e.connection});
  if (e.type == "config_changed") return Tr("réglages changés");
  if (e.type == "note") return Format(Tr("note : {0}"), {e.text});
  return e.type;
}

// ---------------------------------------------------------------- info
struct JournalStats {
  JournalFile head;  // premier journal
  std::vector<std::string> files;
  uint64_t total = 0, byState[4] = {0, 0, 0, 0}, deadReckoning = 0, replay = 0, simulated = 0;
  struct Stream {
    uint64_t n = 0;
    int64_t t0 = 0, t1 = 0;
  };
  std::map<int, Stream> streams;
  std::map<int, std::string> sensors;
  double latMin = 0, latMax = 0, lonMin = 0, lonMax = 0, zMin = 0, zMax = 0;
};

bool StatJournals(const std::vector<std::string>& files, JournalStats& st, std::string& err) {
  std::vector<model::Sounding> all;
  std::vector<JournalFile> heads;
  if (!ReadSoundings(files, all, heads, err)) return false;
  st.head = heads.front();
  st.files = files;
  for (const auto& h : heads)
    for (const auto& kv : h.streams) st.sensors[kv.first] = kv.second;
  bool first = true;
  for (const auto& s : all) {
    ++st.total;
    ++st.byState[static_cast<int>(s.state) & 3];
    if (s.deadReckoning) ++st.deadReckoning;
    if (s.replay) ++st.replay;
    if (s.simulated) ++st.simulated;
    auto& x = st.streams[s.stream];
    if (!x.n) x.t0 = s.t_us;
    x.t1 = s.t_us;
    ++x.n;
    if (first) {
      st.latMin = st.latMax = s.lat;
      st.lonMin = st.lonMax = s.lon;
      st.zMin = st.zMax = s.z;
      first = false;
    }
    st.latMin = std::min(st.latMin, s.lat);
    st.latMax = std::max(st.latMax, s.lat);
    st.lonMin = std::min(st.lonMin, s.lon);
    st.lonMax = std::max(st.lonMax, s.lon);
    st.zMin = std::min(st.zMin, double(s.z));
    st.zMax = std::max(st.zMax, double(s.z));
  }
  return true;
}

void PrintJournal(const CliContext& c, const JournalStats& st) {
  const JournalFile& h = st.head;
  c.out(Format(Tr("journal de sondes : {0}"), {h.path}));
  for (size_t i = 1; i < st.files.size(); ++i) c.out(Format(Tr("  suite : {0}"), {FileName(st.files[i])}));
  c.out(Format(Tr("  session {0} ; format {1} ; enregistrements de {2} octets"),
               {h.session, std::to_string(h.header.version), std::to_string(h.header.recordSize)}));
  if (h.header.simulated || st.simulated) c.out(Tr("  SIMULATION : données simulées (HydroSim)"));
  c.out(Format(Tr("  profondeurs : {0}"),
               {h.header.zrefDatum ? Format(Tr("réduites au zéro {0}"), {h.datum}) : Tr("sous la surface")}));
  if (!h.recipe.empty()) c.out(Format(Tr("  recette : {0}"), {h.recipe}));
  c.out(Format(Tr("  sondes : {0} (valides {1}, douteuses {2}, rejetées {3}, interpolées {4})"),
               {std::to_string(st.total), std::to_string(st.byState[0]), std::to_string(st.byState[1]),
                std::to_string(st.byState[2]), std::to_string(st.byState[3])}));
  if (st.deadReckoning) c.out(Format(Tr("  position à l'estime : {0} sondes"), {std::to_string(st.deadReckoning)}));
  if (st.replay) c.out(Format(Tr("  rejeu : {0} sondes"), {std::to_string(st.replay)}));
  for (const auto& kv : st.streams) {
    auto s = st.sensors.find(kv.first);
    c.out(Format(Tr("  flux {0} « {1} » : {2} sondes, {3} → {4}"),
                 {std::to_string(kv.first), s == st.sensors.end() ? std::string("?") : SensorText(s->second),
                  std::to_string(kv.second.n), TextUtcNs(kv.second.t0 * 1000), TextUtcNs(kv.second.t1 * 1000)}));
  }
  if (st.total) {
    char b[160];
    std::snprintf(b, sizeof b, "%.6f … %.6f", st.latMin, st.latMax);
    const std::string lat = b;
    std::snprintf(b, sizeof b, "%.6f … %.6f", st.lonMin, st.lonMax);
    const std::string lon = b;
    std::snprintf(b, sizeof b, "%.2f … %.2f", st.zMin, st.zMax);
    c.out(Format(Tr("  emprise : latitude {0}, longitude {1} ; profondeur {2} m"), {lat, lon, std::string(b)}));
  }
}

void JsonJournal(JsonWriter& w, const JournalStats& st) {
  const JournalFile& h = st.head;
  w.beginObject().key("kind").value("journal").key("files").beginArray();
  for (const auto& f : st.files) w.value(f);
  w.endArray();
  w.key("session").value(h.session).key("format").value(static_cast<int>(h.header.version));
  w.key("record_size").value(static_cast<int>(h.header.recordSize));
  w.key("simulated").value(h.header.simulated || st.simulated > 0);
  w.key("zref").value(h.header.zrefDatum ? "datum" : "surface").key("datum");
  if (h.header.zrefDatum) w.value(h.datum); else w.null();
  w.key("recipe").value(h.recipe).key("soundings").value(st.total);
  w.key("valid").value(st.byState[0]).key("doubtful").value(st.byState[1]).key("rejected").value(st.byState[2]);
  w.key("interpolated").value(st.byState[3]).key("dead_reckoning").value(st.deadReckoning);
  w.key("replay").value(st.replay).key("streams").beginArray();
  for (const auto& kv : st.streams) {
    auto s = st.sensors.find(kv.first);
    w.beginObject().key("id").value(kv.first).key("sensor").value(s == st.sensors.end() ? std::string() : s->second);
    w.key("soundings").value(kv.second.n).key("first_us").value(kv.second.t0).key("last_us").value(kv.second.t1);
    w.endObject();
  }
  w.endArray();
  if (st.total) {
    w.key("bbox").beginObject().key("lat_min").value(st.latMin).key("lat_max").value(st.latMax);
    w.key("lon_min").value(st.lonMin).key("lon_max").value(st.lonMax).endObject();
    w.key("z_min_m").value(st.zMin).key("z_max_m").value(st.zMax);
  }
  w.endObject();
}

void PrintRaw(const CliContext& c, const RawSessionInfo& s, const RawScan& sc, const process::RecipeGnssSummary& g) {
  c.out(Format(Tr("brut : session {0}"), {s.sessionId}));
  if (s.simulated) c.out(Tr("  SIMULATION : données simulées (HydroSim)"));
  c.out(Format(Tr("  HydroBridge {0} ; installation {1}"),
               {s.hbVersion, s.hostId.empty() ? std::string("—") : s.hostId}));
  if (!s.hydrosimSession.empty()) c.out(Format(Tr("  session HydroSim : {0}"), {s.hydrosimSession}));
  if (sc.firstNs >= 0)
    c.out(Format(Tr("  du {0} au {1} (durée {2})"),
                 {TextUtcNs(sc.firstNs), TextUtcNs(sc.lastNs), Duration(sc.lastNs - sc.firstNs)}));
  c.out(Format(Tr("  fichiers : {0}"), {std::to_string(sc.files.size())}));
  for (const auto& f : sc.files) {
    std::string l = "    " + FileName(f.path) + "  " + Bytes(f.size) + "  ";
    l += f.complete ? Tr("complet") : Tr("coupé (arrêt brutal)");
    if (f.problems) l += Format(Tr(" ; {0} anomalies tolérées en fin de fichier"), {std::to_string(f.problems)});
    c.out(l);
  }
  c.out(Format(Tr("  connexions : {0}"), {std::to_string(sc.channels.size())}));
  for (const auto& ch : sc.channels) {
    std::string l = "    " + ch.topic.substr(5) + " (" + ch.transport + ") : " +
                    Format(Tr("{0} messages"), {std::to_string(ch.messages)});
    if (ch.firstNs >= 0) l += ", " + TextUtcNs(ch.firstNs) + " → " + TextUtcNs(ch.lastNs);
    c.out(l);
    if (ch.ping)
      for (const auto& x : PingLines(ch.topic.substr(5), ch.omniscan, ch.pingStats, "      ")) c.out(x);
    if (!ch.n2k) continue;
    c.out(Format(Tr("      NMEA 2000 ({0}) : {1} messages, {2} fast-packets incomplets, {3} illisibles"),
                 {ch.encoding, std::to_string(ch.n2kMessages), std::to_string(ch.n2kIncomplete),
                  std::to_string(ch.n2kUnreadable)}));
    for (const auto& d : ch.devices)
      c.out(Format(Tr("      appareil {0} : {1}"),
                   {std::to_string(d.first), d.second.empty() ? Tr("modèle inconnu (PGN 126996 non reçu)") : d.second}));
  }
  const auto m2 = [](double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.2f", v);
    return std::string(b);
  };
  for (const auto& sd : s.config.sounders) {
    c.out(Format(Tr("  immersion du sondeur {0} : {1} m"), {sd.key, m2(sd.transducerDepthM)}));
    if (sd.offsetM[0] != 0 || sd.offsetM[1] != 0 || sd.offsetM[2] != 0)
      c.out(Format(Tr("  position du sondeur {0} par rapport au GNSS : avant {1} m, tribord {2} m, dessous {3} m"),
                   {sd.key, m2(sd.offsetM[0]), m2(sd.offsetM[1]), m2(sd.offsetM[2])}));
  }
  if (s.configKnown) {
    const auto mode = [](bool on) { return on ? Tr("automatique") : Tr("ne pas corriger"); };
    c.out(Format(Tr("  cap : {0} ; assiette : {1} ; pilonnement : {2}"),
                 {mode(s.config.useHeading), mode(s.config.useAttitude), mode(s.config.useHeave)}));
    for (const auto& kv : s.config.pashrVariant)
      c.out(Format(Tr("  variante de $PASHR de {0} : {1}"), {kv.first, kv.second}));
  }
  c.out(Format(Tr("  repères d'horloge : {0}"), {std::to_string(sc.clockMarks)}));
  const process::RecipeClock k = RawClock(s, sc);
  c.out(Format(Tr("  horloge : {0}"), {ClockText(k, s.sources)}));
  const std::string lat = LatencyText(s.recipe);
  if (!lat.empty()) c.out(Format(Tr("  latences : {0}"), {lat}));
  PrintGnss(c, g);
  c.out(Format(Tr("  événements : {0}"), {std::to_string(sc.events.size())}));
  constexpr size_t kMaxEvents = 30;
  size_t shown = 0;
  for (const auto& e : sc.events) {
    if (e.type == "next_file" || e.type == "previous_file") continue;
    if (shown++ == kMaxEvents) {
      c.out(Tr("    … (--json : tous les événements)"));
      break;
    }
    c.out("    " + TextUtcNs(e.tNs) + "  " + EventText(e));
  }
}

void JsonRaw(JsonWriter& w, const RawSessionInfo& s, const RawScan& sc, const process::RecipeGnssSummary& g) {
  w.beginObject().key("kind").value("raw").key("session").value(s.sessionId).key("simulated").value(s.simulated);
  w.key("hb_version").value(s.hbVersion).key("host_id").value(s.hostId);
  w.key("hydrosim_session");
  if (s.hydrosimSession.empty()) w.null(); else w.value(s.hydrosimSession);
  w.key("first_ns").value(sc.firstNs).key("last_ns").value(sc.lastNs).key("files").beginArray();
  for (const auto& f : sc.files)
    w.beginObject().key("path").value(f.path).key("index").value(static_cast<int64_t>(f.index)).key("size").value(f.size)
        .key("complete").value(f.complete).key("problems").value(f.problems).endObject();
  w.endArray().key("connections").beginArray();
  for (const auto& ch : sc.channels)
  {
    w.beginObject().key("name").value(ch.topic.substr(5)).key("transport").value(ch.transport).key("encoding")
        .value(ch.encoding).key("messages").value(ch.messages).key("first_ns").value(ch.firstNs).key("last_ns")
        .value(ch.lastNs);
    if (ch.ping) {  // T19c : sonar au protocole Ping
      const auto& f = ch.pingStats.framer;
      const auto& d = ch.pingStats.decoder;
      w.key("ping").beginObject().key("device").value(ch.omniscan ? "omniscan450" : "ping1d");
      w.key("frames").value(f.frames).key("bad_checksum").value(f.badChecksum).key("lost_bytes").value(f.lostBytes);
      w.key("resyncs").value(f.resyncs).key("cut").value(f.cutFrames).key("unknown").value(d.unknown);
      w.key("unreadable").value(d.unreadable).key("echo_pings").value(d.echoPings).key("side_pings").value(d.sidePings);
      w.key("side_incomplete").value(d.sideIncomplete).key("simulated").value(d.simulated).key("text").value(d.text);
      w.endObject();
    }
    if (ch.n2k) {
      w.key("n2k").beginObject().key("messages").value(ch.n2kMessages).key("incomplete").value(ch.n2kIncomplete)
          .key("unreadable").value(ch.n2kUnreadable).key("devices").beginArray();
      for (const auto& d : ch.devices) {
        w.beginObject().key("address").value(static_cast<int64_t>(d.first)).key("model");
        if (d.second.empty()) w.null(); else w.value(d.second);
        w.endObject();
      }
      w.endArray().endObject();
    }
    w.endObject();
  }
  w.endArray().key("transducer_depth_m").beginObject();
  for (const auto& sd : s.config.sounders) w.key(sd.key).value(sd.transducerDepthM);
  w.endObject().key("offset_m").beginObject();
  for (const auto& sd : s.config.sounders)
    w.key(sd.key).beginArray().value(sd.offsetM[0]).value(sd.offsetM[1]).value(sd.offsetM[2]).endArray();
  w.endObject().key("attitude");
  if (!s.configKnown) {
    w.null();
  } else {
    w.beginObject().key("heading").value(s.config.useHeading ? "auto" : "none");
    w.key("attitude").value(s.config.useAttitude ? "auto" : "none");
    w.key("heave").value(s.config.useHeave ? "auto" : "none").key("pashr").beginObject();
    for (const auto& kv : s.config.pashrVariant) w.key(kv.first).value(kv.second);
    w.endObject().endObject();
  }
  w.key("clock_marks").value(sc.clockMarks);
  JsonClock(w, RawClock(s, sc), s.sources);
  JsonGnss(w, g);
  w.key("latency_s").beginObject().key("sounders").beginObject();
  for (const auto& kv : s.recipe.sounderLatencyNs) w.key(kv.first).value(double(kv.second) * 1e-9);
  w.endObject().key("connections").beginObject();
  for (const auto& kv : s.recipe.connectionLatencyNs) w.key(kv.first).value(double(kv.second) * 1e-9);
  w.endObject().endObject();
  w.key("events").beginArray();
  for (const auto& e : sc.events) {
    w.beginObject().key("t_ns").value(e.tNs).key("type").value(e.type);
    if (!e.connection.empty()) w.key("connection").value(e.connection);
    if (!e.reason.empty()) w.key("reason").value(e.reason);
    if (!e.text.empty()) w.key("text").value(e.text);
    if (e.line >= 0) w.key("line").value(e.line);
    w.endObject();
  }
  w.endArray().endObject();
}

bool EndsWith(const std::string& s, const std::string& e) {
  return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}

bool HasFiles(const std::string& dir, const std::string& ext) {
  std::error_code ec;
  for (fs::directory_iterator it(bathycore::util::U8Path(dir), ec), end; !ec && it != end; it.increment(ec))
    if (it->is_regular_file(ec) && EndsWith(it->path().filename().u8string(), ext)) return true;
  return false;
}

int CmdInfo(const Parsed& p, const CliContext& c) {
  if (p.positional.size() != 1) {
    HelpInfo(c);
    return kUsage;
  }
  const std::string path = p.positional[0];
  const bool json = p.has("json");
  std::error_code ec;
  const bool isDir = fs::is_directory(bathycore::util::U8Path(path), ec);
  bool any = false;
  JsonWriter w;
  w.beginArray();
  std::string err;
  // brut : fichier .hbr.mcap, ou ceux du dossier
  if (EndsWith(path, ".hbr.mcap") || isDir) {
    std::vector<std::string> files;
    if (isDir && !HasFiles(path, ".hbr.mcap")) {
      // pas de brut dans ce dossier : journaux seulement
    } else if (!FindSessionFiles(path, files, err)) {
      c.err(err);
      return kFail;
    } else {
      RawSessionInfo s;
      RawScan sc;
      if (!OpenRawSession(files, s, err) || !ScanRawSession(files, sc, err)) {
        c.err(err);
        return kFail;
      }
      process::RecipeGnssSummary g;  // qualité GNSS : la recette de la session rejoue le brut (sans journal)
      if (!service::ReplayGnssSummary(MakeReplayFeed(s, c.stop), s.recipe, g, err)) {
        c.err(err);
        return kFail;
      }
      if (json) JsonRaw(w, s, sc, g); else PrintRaw(c, s, sc, g);
      any = true;
    }
  }
  // journaux : fichier .hbj, ou ceux du dossier et de son sous-dossier rejeu/
  if (EndsWith(path, ".hbj") || isDir) {
    std::vector<std::string> dirs{path};
    if (isDir) {
      const std::string r = (bathycore::util::U8Path(path) / "rejeu").u8string();
      if (fs::is_directory(bathycore::util::U8Path(r), ec)) dirs.push_back(r);
    }
    for (const auto& d : dirs) {
      std::vector<std::string> files;
      if (isDir && !HasFiles(d, ".hbj")) continue;
      if (!FindJournals(d, files, err)) {
        c.err(err);
        return kFail;
      }
      JournalStats st;
      if (!StatJournals(files, st, err)) {
        c.err(err);
        return kFail;
      }
      if (json) JsonJournal(w, st); else PrintJournal(c, st);
      any = true;
    }
  }
  if (!any) {
    c.err(isDir ? Format(Tr("ni brut ni journal de sondes dans {0}"), {path})
                : Format(Tr("ni brut (.hbr.mcap) ni journal de sondes (.hbj) : {0}"), {path}));
    return kFail;
  }
  w.endArray();
  if (json) c.out(w.str());
  return kOk;
}

// ---------------------------------------------------------------- export
// --debut, --fin (UTC) ; une heure sans secondes ou un jour seul : fin de la minute ou du jour pour --fin
bool ParseRange(const Parsed& p, const CliContext& c, app::ExportRange& r) {
  for (const char* k : {"debut", "fin"}) {
    if (!p.has(k)) continue;
    int64_t t = 0;
    const std::string v = p.get(k);
    if (!bathycore::util::ParseIsoUtc(v, t)) {
      c.err(Format(Tr("--{0} : heure UTC attendue (2026-12-23T14:05) : {1}"), {k, v}));
      return false;
    }
    if (std::string(k) == "debut") {
      r.fromUs = t;
    } else {
      const auto colons = std::count(v.begin(), v.end(), ':');
      r.toUs = t + (colons == 0 ? 86400LL * 1000000 - 1 : colons == 1 ? 60LL * 1000000 - 1 : 0);
    }
  }
  if (r.fromUs <= r.toUs) return true;
  c.err(Tr("intervalle invalide"));
  return false;
}

// Fichiers d'un export écrits dans `dir` ; aucun n'est écrit si l'un d'eux existe déjà (sauf --remplacer)
int WriteExports(const std::vector<app::ExportFile>& files, const std::string& dir, bool replace, const CliContext& c) {
  std::error_code ec;
  const fs::path d = bathycore::util::U8Path(dir);
  fs::create_directories(d, ec);
  if (!fs::is_directory(d, ec)) {
    c.err(Format(Tr("dossier impossible à créer : {0}"), {dir}));
    return kFail;
  }
  for (const auto& f : files) {
    const std::string path = (d / bathycore::util::U8Path(f.name)).u8string();
    if (bathycore::util::FileSize(path) >= 0 && !replace) {
      c.err(Format(Tr("le fichier existe déjà : {0} (--remplacer pour le remplacer)"), {path}));
      return kFail;
    }
  }
  for (const auto& f : files) {
    const std::string path = (d / bathycore::util::U8Path(f.name)).u8string();
    std::string err;
    if (!bathycore::util::WriteFileReplace(path, f.body, err)) {
      c.err(Format(Tr("écriture impossible de {0} : {1}"), {path, err}));
      return kFail;
    }
    c.out(Format(Tr("écrit : {0}"), {path}));
  }
  return kOk;
}

int CmdExportProduct(const Parsed& p, const CliContext& c, const app::ExportRange& range) {
  static const std::map<std::string, std::string> kProducts = {
      {"sondes-journaux", "soundings"}, {"log-soundings", "soundings"}, {"mosaiques", "mosaic"},
      {"mosaïques", "mosaic"},          {"mosaics", "mosaic"},          {"contacts-gpx", "contacts_gpx"},
      {"contacts-geojson", "contacts_geojson"}, {"classes-tif", "classes_tif"}, {"classes-csv", "classes_csv"}, {"recettes", "recipes"}, {"recipes", "recipes"}, {"csb", "csb"}};
  const auto it = kProducts.find(p.get("produit"));
  if (it == kProducts.end()) {
    c.err(Format(Tr("produit inconnu : {0}"), {p.get("produit")}));
    return kUsage;
  }
  std::error_code ec;
  std::string session = p.positional[0];
  if (!fs::is_directory(bathycore::util::U8Path(session), ec)) {
    c.err(Format(Tr("dossier de session attendu : {0}"), {session}));
    return kFail;
  }
  session = fs::absolute(bathycore::util::U8Path(session), ec).lexically_normal().u8string();  // « . », « x\\ »
  while (session.size() > 1 && (session.back() == '/' || session.back() == '\\')) session.pop_back();
  std::vector<app::ExportFile> files;
  std::string err;
  bool simulated = false;
  if (it->second == "csb") {
    if (!p.has("cc0")) {
      c.err(Tr("CSB : licence CC0 1.0 non acceptée (--cc0)"));
      return kUsage;
    }
    const std::string cfgPath = app::ResolveConfigPath(p.get("config"));
    app::AppConfig cfg;
    std::string text;
    std::vector<std::string> errors;
    if (bathycore::util::ReadWholeFile(cfgPath, text) && !app::ParseConfig(text, cfg, errors)) {
      c.err(Format(Tr("configuration refusée : {0}"), {cfgPath}));
      for (const auto& e : errors) c.err("  " + e);
      return kFail;
    }
    app::CsbCounts n;
    const std::string dir = bathycore::util::U8Path(cfgPath).parent_path().u8string();
    if (!app::BuildCsb(session, range, p.has("csv"), cfg.csb, dir, c.hbVersion, files, n, err)) {
      c.err(err);
      return kFail;
    }
    simulated = n.simulated;
    c.out(Format(Tr("CSB : {0} sondes valides ; écartées : {1} rejetées, {2} douteuses, {3} interpolées, {4} à l'estime"),
                 {std::to_string(n.written), std::to_string(n.rejected), std::to_string(n.doubtful),
                  std::to_string(n.interpolated), std::to_string(n.deadReckoning)}));
    c.out(Tr("les sondes rejetées dans BathyView y figurent quand même ; HydroBridge n'envoie rien"));
  } else {
    // un fichier par journal relu pour les mosaïques et les sondes des journaux
    bool sim = false, any = false;
    for (const app::ExportItem& x : app::ListExports(session, sim)) {
      if (x.product != it->second || (x.product == "soundings" && x.log.empty())) continue;
      any = true;
      app::ExportRequest rq;
      rq.sessionDir = session;
      rq.product = x.product;
      rq.log = x.log;
      rq.range = range;
      rq.includeRejected = p.has("rejetees");
      rq.hbVersion = c.hbVersion;
      app::ExportFile f;
      app::ExportCounts n;
      if (!x.reason.empty() || !app::BuildExport(rq, f, n, err)) {
        c.err(x.reason.empty() ? err : x.reason);
        return kFail;
      }
      simulated = simulated || n.simulated;
      files.push_back(std::move(f));
    }
    if (!any) {
      c.err(Tr("aucun journal relu avec ses sondes : hydrobridge sonar --sondes"));
      return kFail;
    }
  }
  const int code = WriteExports(files, p.has("sortie") ? p.get("sortie") : session, p.has("remplacer"), c);
  if (code == kOk && simulated) c.out(Tr("SIMULATION : données simulées (HydroSim), nom du fichier en _SIMULATION"));
  return code;
}

int CmdExport(const Parsed& p, const CliContext& c) {
  if (p.positional.size() != 1) {
    HelpExport(c);
    return kUsage;
  }
  app::ExportRange range;
  if (!ParseRange(p, c, range)) return kUsage;
  const std::string product = p.get("produit");
  if (!product.empty() && product != "sondes" && product != "soundings") return CmdExportProduct(p, c, range);
  std::vector<std::string> files;
  std::string err;
  if (!FindJournals(p.positional[0], files, err)) {
    c.err(err);
    return kFail;
  }
  service::CsvOptions o;
  o.includeRejected = p.has("rejetees");
  o.fromUs = range.fromUs;
  o.toUs = range.toUs;
  std::string output = p.get("sortie");
  if (output.empty() && !range.whole()) {  // à côté du journal, l'intervalle dans le nom
    const std::string& f = files.front();
    output = f.substr(0, f.size() - std::string(".hbj").size()) + app::RangeSuffix(range) + ".csv";
  }
  CsvResult r;
  if (!ExportCsv(files, output, o, p.has("remplacer"), r, err)) {
    c.err(err);
    return kFail;
  }
  c.out(Format(Tr("{0} sondes écrites dans {1}"), {std::to_string(r.written), r.path}));
  if (r.rejectedLeft)
    c.out(Format(Tr("{0} sondes rejetées laissées de côté (--rejetees pour les garder)"),
                 {std::to_string(r.rejectedLeft)}));
  if (r.simulated) c.out(Tr("SIMULATION : données simulées (HydroSim), nom du fichier en _SIMULATION"));
  return kOk;
}

// ---------------------------------------------------------------- rejeu
std::string SessionDirOf(const std::vector<std::string>& files) {
  std::string d = bathycore::util::U8Path(files.front()).parent_path().u8string();
  return d.empty() ? std::string(".") : d;
}

int CmdReplayOffline(const Parsed& p, const CliContext& c, const RawSessionInfo& s) {
  const std::string out =
      p.has("sortie") ? p.get("sortie") : (bathycore::util::U8Path(SessionDirOf(s.files)) / "rejeu").u8string();
  std::error_code ec;
  const fs::path od = bathycore::util::U8Path(out);
  fs::create_directories(od, ec);
  if (!fs::is_directory(od, ec)) {
    c.err(Format(Tr("dossier impossible à créer : {0}"), {out}));
    return kFail;
  }
  // journaux déjà là pour cette session : refusés sauf --remplacer (alors effacés, ceux-là seulement)
  const std::string key = "_" + s.sessionId.substr(0, 8);
  std::vector<std::string> old;
  for (fs::directory_iterator it(od, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string n = it->path().filename().u8string();
    if (it->is_regular_file(ec) && EndsWith(n, ".hbj") && n.find(key) != std::string::npos)
      old.push_back(it->path().u8string());
  }
  if (!old.empty()) {
    if (!p.has("remplacer")) {
      c.err(Format(Tr("un journal de cette session existe déjà : {0} (--remplacer pour le remplacer)"), {old.front()}));
      return kFail;
    }
    for (const auto& f : old) bathycore::util::RemoveFile(f);
  }
  service::StoreOptions so;
  so.dir = out;
  so.session = s.sessionId;
  so.hbVersion = c.hbVersion;
  so.hydrosimSession = s.hydrosimSession;
  so.simulated = s.simulated;
  so.nameUs = (s.startNs >= 0 ? s.startNs : s.firstNs) / 1000;  // même nom que le journal du direct
  const process::RecipeOptions ro = s.recipe;
  service::ReplayJournalResult r;
  std::string err;
  c.out(Format(Tr("rejeu de la session {0} ({1} fichiers bruts)…"), {s.sessionId, std::to_string(s.files.size())}));
  auto ping = std::make_shared<PingReplay>();
  if (!service::ReplayToJournal(MakeReplayFeed(s, c.stop, ping), ro, so, r, err)) {
    for (const auto& f : r.files) bathycore::util::RemoveFile(f);  // journal incomplet : pas laissé
    c.err(Format(Tr("rejeu impossible : {0}"), {err}));
    return kFail;
  }
  c.out(Format(Tr("{0} phrases relues, {1} sondes écrites"), {std::to_string(r.sentences), std::to_string(r.records)}));
  for (const auto& st : r.streams)
    c.out(Format(Tr("  flux {0} « {1} » : {2} sondes{3}"),
                 {std::to_string(st.id), SensorText(st.sensor), std::to_string(st.soundings),
                  st.active ? std::string() : Tr(" (chemin remplacé)")}));
  if (r.counters.n2kMessages || r.counters.n2kUnreadable)
    c.out(Format(Tr("  NMEA 2000 : {0} messages, {1} fast-packets incomplets, {2} illisibles"),
                 {std::to_string(r.counters.n2kMessages), std::to_string(r.counters.n2kIncomplete),
                  std::to_string(r.counters.n2kUnreadable)}));
  if (r.counters.noPosition)
    c.out(Format(Tr("  {0} sondes écartées faute de position"), {std::to_string(r.counters.noPosition)}));
  if (r.counters.noHeading)
    c.out(Format(Tr("  {0} sondes sans cap : décalage horizontal non appliqué"), {std::to_string(r.counters.noHeading)}));
  if (r.counters.noAttitude)
    c.out(Format(Tr("  {0} sondes sans assiette : correction d'assiette non appliquée"),
                 {std::to_string(r.counters.noAttitude)}));
  if (r.counters.noHeave)
    c.out(Format(Tr("  {0} sondes sans pilonnement"), {std::to_string(r.counters.noHeave)}));
  if (r.pashrVariantMissing)
    c.out(Tr("  $PASHR reçue sans variante réglée : pilonnement écarté (les phrases restent dans le brut)"));
  c.out(Format(Tr("  horloge : {0}"), {ClockText(r.clock, s.sources)}));
  const std::string lat = LatencyText(ro);
  if (!lat.empty()) c.out(Format(Tr("  latences : {0}"), {lat}));
  for (const auto& po : r.pathOffsets)  // T10b : information, jamais appliquée
    c.out(Format(Tr("  écart entre chemins : {0} en avance de {1} s sur {2} (mesuré à {3})"),
                 {po.ahead, Seconds(double(po.offsetNs) * 1e-9, false), po.behind, TextUtcNs(po.atUtcNs)}));
  PrintGnss(c, r.gnss);
  if (r.counters.systemTime)
    c.out(Format(Tr("  {0} sondes datées à l'heure de l'ordinateur (aucune heure GNSS)"),
                 {std::to_string(r.counters.systemTime)}));
  if (r.counters.clockFallback)
    c.out(Format(Tr("  {0} mesures datées à leur réception (heure GNSS en désaccord avec l'horloge)"),
                 {std::to_string(r.counters.clockFallback)}));
  if (r.counters.timeBackwards)
    c.out(Format(Tr("  {0} mesures écartées (instant antérieur à la précédente)"),
                 {std::to_string(r.counters.timeBackwards)}));
  if (r.counters.signalKStalls)  // recette 0.11 (A-VALIDER Q44 a)
    c.out(Format(Tr("  serveur Signal K : {0} arrêts, {1} valeurs redatées, {2} profondeurs douteuses"),
                 {std::to_string(r.counters.signalKStalls), std::to_string(r.counters.signalKRedated),
                  std::to_string(r.counters.signalKDoubtful)}));
  {
    std::lock_guard<std::mutex> lk(ping->m);
    for (const auto& ch : ping->channels)
      for (const auto& x : PingLines(ch.name, ch.omniscan, ch.stats, "  ")) c.out(x);
  }
  for (const auto& f : r.files) c.out(Format(Tr("journal : {0}"), {f}));
  if (r.simulated) c.out(Tr("SIMULATION : données simulées (HydroSim)"));
  return kOk;
}

int CmdReplayServe(const Parsed& p, const CliContext& c, const RawSessionInfo& s) {
  double speed = 1;
  if (p.has("vitesse")) {
    std::string v = p.get("vitesse");
    std::replace(v.begin(), v.end(), ',', '.');
    if (!bathycore::util::ParseNumber(v, '.', speed) || speed < 0.1 || speed > 100) {
      c.err(Format(Tr("vitesse invalide : {0} (0,1 à 100)"), {p.get("vitesse")}));
      return kUsage;
    }
  }
  // réseau et renvoi : ceux de la configuration (sans elle : valeurs du premier lancement) ; tout le rejeu est
  // renvoyé (les filtres de la configuration nomment ses connexions, pas celles du brut)
  app::AppConfig cfg = app::DefaultConfig(std::string(), "fr");
  const std::string cfgPath = app::ResolveConfigPath(p.get("config"));
  std::string text;
  if (!cfgPath.empty() && bathycore::util::ReadWholeFile(cfgPath, text)) {
    std::vector<std::string> errors;
    if (!app::ParseConfig(text, cfg, errors)) {
      c.err(Format(Tr("configuration refusée : {0}"), {cfgPath}));
      for (const auto& e : errors) c.err("  " + e);
      return kFail;
    }
  } else if (p.has("config")) {
    c.err(Format(Tr("introuvable : {0}"), {cfgPath}));
    return kFail;
  }
  io::ForwardConfig fwd = cfg.forward;
  fwd.filters.clear();
  std::string err;
  if (fwd.enabled && !io::CheckForwardConfig(fwd, cfg.connections, err)) {
    c.err(Format(Tr("renvoi vers OpenCPN : {0}"), {err}));
    return kFail;
  }
  const auto cleanup0 = [](const std::string& dir) {
    std::error_code e0;
    fs::remove_all(bathycore::util::U8Path(dir), e0);
  };
  const std::string tmp =
      (fs::temp_directory_path() / bathycore::util::U8Path("hydrobridge-rejeu-" +
                                                            bathycore::util::Uuid::Random().str().substr(0, 8)))
          .u8string();
  std::error_code ec;
  fs::create_directories(bathycore::util::U8Path(tmp), ec);
  if (ec) {
    c.err(Format(Tr("dossier impossible à créer : {0}"), {tmp}));
    return kFail;
  }
  // mosaïques en direct (T19b, --sonar) : navigation de HydroBridge et recalage préparés avant de servir
  std::vector<LiveSonarPrep> lives;
  if (!p.sonarLogs.empty()) {
    c.out(Format(Tr("relecture du brut de la session {0} ({1} fichiers bruts)…"),
                 {s.sessionId, std::to_string(s.files.size())}));
    service::ReplayNavigationResult rn;
    if (!service::ReplayNavigation(MakeReplayFeed(s, c.stop), s.recipe, s.simulated, kSonarNavStepNs, rn, err)) {
      c.err(Format(Tr("relecture impossible : {0}"), {err}));
      cleanup0(tmp);
      return kFail;
    }
    for (const auto& path : p.sonarLogs) {
      LiveSonarPrep lp;
      if (!PrepareLiveSonar(s, rn, path, cfgPath, lp, err)) {
        c.err(Format(Tr("journal {0} : {1}"), {path, err}));
        cleanup0(tmp);
        return kFail;
      }
      for (const auto& q : lives)
        if (q.setup.productId == lp.setup.productId) {
          c.err(Format(Tr("journal donné deux fois : {0}"), {path}));
          cleanup0(tmp);
          return kUsage;
        }
      lives.push_back(std::move(lp));
    }
  }
  auto pingReplay = std::make_shared<PingReplay>();
  auto feed = std::make_shared<service::ReplayFeed>(MakeReplayFeed(s, nullptr, pingReplay));
  feed->speed = speed;
  service::ServiceOptions so;
  so.replay = feed;
  so.raw.hbVersion = c.hbVersion;
  so.raw.simulated = s.simulated;
  so.raw.hydrosimSession = s.hydrosimSession;
  so.journalDir = tmp;
  so.recipe = s.recipe;
  so.batchNs = static_cast<int64_t>(cfg.batchS * 1e9);
  so.forward = fwd;
  so.wsAddress = cfg.netAddress;
  so.wsPort = c.servePort >= 0 ? c.servePort : cfg.netPort;
  service::Service svc;
  const auto cleanup = [&] {
    std::error_code e2;
    fs::remove_all(bathycore::util::U8Path(tmp), e2);
  };
  if (!svc.start(so)) {
    c.err(Format(Tr("rejeu servi impossible : {0}"), {svc.error()}));
    cleanup();
    return kFail;
  }
  char sp[32];
  std::snprintf(sp, sizeof sp, "%g", speed);
  c.out(Format(Tr("rejeu servi de la session {0} (×{1}) : session servie {2}"),
               {s.sessionId, std::string(sp), svc.session()}));
  c.out(Format(Tr("BathyView : HydroBridge sur cette machine, port {0}"), {std::to_string(svc.wsPort())}));
  const io::ForwardStatus fs0 = svc.forwardStatus();
  if (fwd.enabled) c.out(Format(Tr("navigation renvoyée vers OpenCPN : UDP {0}"), {fs0.destination}));
  else c.out(Tr("navigation non renvoyée vers OpenCPN (renvoi désactivé dans la configuration)"));
  // mosaïques du sonar latéral de la session (T14e : `sonar --mosaique`, dossier <session>/sonar) : tuiles servies
  // une fois la session rejouée ; sondes des journaux d'écran (T14f : `sonar --sondes`) de même. Mosaïque d'un journal
  // relu en direct (T19b) : servie après le dernier envoi de la mosaïque en direct, qu'elle remplace (rev changé)
  std::vector<std::shared_ptr<const service::ImageryProduct>> catalogNow, catalogLater, catalogAll;
  {
    service::MosaicCatalog cat;
    std::vector<std::string> notes;
    const std::string sonarDir =
        s.files.empty() ? std::string()
                        : (bathycore::util::U8Path(s.files.front()).parent_path() / "sonar").u8string();
    cat.scan(sonarDir, s.sessionId, s.simulated, &notes);
    for (const auto& n : notes) c.err(n);
    for (const auto& pr : cat.products()) {
      char mb[32];
      std::snprintf(mb, sizeof mb, "%.2f", double(pr->bytes) / (1024.0 * 1024.0));
      c.out(Format(Tr("mosaïque servie après le rejeu : {0}, {1} tuiles au niveau {2} ({3} Mio compressés)"),
                   {pr->tifName, std::to_string(pr->info.tiles), std::to_string(pr->info.level), std::string(mb)}));
      bool replaces = false;
      for (const auto& lp : lives) replaces = replaces || lp.setup.productId == pr->info.id;
      if (replaces) c.out(Tr("  elle remplacera la mosaïque en direct du même journal"));
      (replaces ? catalogLater : catalogNow).push_back(pr);
    }
    if (!catalogNow.empty()) svc.setProducts(svc.session(), catalogNow);
    // sondes des journaux d'écran (T14f : `sonar --sondes`) : servies de même, une fois la session rejouée
    for (const auto& set : cat.soundingSets())
      c.out(Format(Tr("sondes d'un journal d'écran servies après le rejeu : {0}, {1} sondes"),
                   {set->file, std::to_string(set->soundings)}));
    // contacts de la session (T19e) : servis dès la connexion, avec leur session d'origine
    if (!s.files.empty()) {
      auto set = std::make_shared<service::ContactSet>();
      std::string cerr;
      if (!service::LoadContactSet(bathycore::util::U8Path(s.files.front()).parent_path().u8string(), *set, cerr)) c.err(cerr);
      else if (!set->contacts.empty() || !set->deleted.empty()) {
        c.out(Format(Tr("contacts servis : {0}"), {std::to_string(set->contacts.size())}));
        svc.setContacts({set});
      }
    }
    if (!cat.soundingSets().empty()) svc.setSoundingSets(svc.session(), cat.soundingSets());
    catalogAll = cat.products();
  }
  // mosaïques en direct (T19b) : un fil par journal, au rythme du rejeu
  std::vector<std::unique_ptr<service::SonarLive>> runs;
  for (auto& lp : lives) {
    lp.setup.session = svc.session();
    lp.setup.rev = bathycore::util::Sha256::OfString("hydrobridge/live-mosaic/" + svc.session() + "/" +
                                                     lp.setup.productId).substr(0, 16);
    c.out(Format(Tr("mosaïque en direct du journal {0}, envoyée en tuiles pendant le rejeu"), {lp.setup.logName}));
    for (const auto& l : LiveSonarLines(lp)) c.out(l);
    auto run = std::make_unique<service::SonarLive>(svc);
    std::string lerr;
    if (!run->start(lp.setup, lerr)) {
      c.err(Format(Tr("mosaïque en direct impossible : {0}"), {lerr}));
      for (auto& r : runs) r->stop();
      svc.stop();
      cleanup();
      return kFail;
    }
    runs.push_back(std::move(run));
  }
  if (s.simulated) c.out(Tr("SIMULATION : données simulées (HydroSim)"));
  c.out(Tr("Ctrl+C pour arrêter"));
  if (c.onServing) c.onServing(svc.wsPort());
  bool interrupted = false;
  for (;;) {
    if (c.stop && c.stop->load()) {
      interrupted = true;
      break;
    }
    bool all = svc.replayFinished();
    for (const auto& r : runs) all = all && r->finished();
    if (all) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  for (auto& r : runs) r->stop();
  // mosaïques de post-traitement des journaux relus en direct : elles remplacent la mosaïque en direct (rev changé)
  if (!interrupted && !catalogLater.empty()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));  // dernier lot en direct mis en file au passage suivant
    while (svc.tilesPending() && !(c.stop && c.stop->load()))
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    svc.setProducts(svc.session(), catalogAll);
  }
  const std::string rerr = svc.replayError();
  // phrases encore en file du renvoi : envoyées avant le bilan (au plus 2 s ; sinon le compte dépendrait de la
  // charge de la machine)
  for (int i = 0; i < 200 && !interrupted && svc.forwardStatus().pending > 0; ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  // tuiles des mosaïques : envoyées aux clients connectés avant la fin de session (un client trop lent est fermé
  // par la file du WebSocket : l'attente finit)
  if (!interrupted && (!svc.products().empty() || !svc.soundingSets().empty())) {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));  // tuiles mises en file au passage suivant
    while (svc.tilesPending() && !(c.stop && c.stop->load()))
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  svc.stopRecording();
  const auto rc = svc.recipeCounters();
  const auto fw = svc.forwardStatus();
  svc.stop();
  const service::ServiceStats sst = svc.stats();
  cleanup();
  if (!rerr.empty() && !interrupted) {
    c.err(Format(Tr("rejeu impossible : {0}"), {rerr}));
    return kFail;
  }
  c.out(Format(interrupted ? Tr("rejeu servi arrêté : {0} sondes, {1} phrases renvoyées vers OpenCPN")
                           : Tr("rejeu servi terminé : {0} sondes, {1} phrases renvoyées vers OpenCPN"),
               {std::to_string(rc.produced), std::to_string(fw.sent)}));
  {
    std::lock_guard<std::mutex> lk(pingReplay->m);
    for (const auto& ch : pingReplay->channels)
      for (const auto& x : PingLines(ch.name, ch.omniscan, ch.stats, "")) c.out(x);
  }
  if (sst.tileMessages)
    c.out(Format(Tr("tuiles envoyées : {0} messages, {1} tuiles, {2} octets compressés"),
                 {std::to_string(sst.tileMessages), std::to_string(sst.tilesSent), std::to_string(sst.tileBytes)}));
  int code = kOk;
  for (size_t k = 0; k < runs.size(); ++k) {
    const service::SonarLiveStats ls = runs[k]->stats();
    char mb[32], ms[32];
    std::snprintf(mb, sizeof mb, "%.2f", double(ls.bytes) / (1024.0 * 1024.0));
    std::snprintf(ms, sizeof ms, "%.1f", ls.tiles > 0 ? 1000.0 * ls.zipS / double(ls.tiles) : 0.0);
    c.out(Format(Tr("mosaïque en direct {0} : {1} pings placés sur {2}, {3} messages, {4} tuiles ({5} Mio compressés), "
                    "compression {6} ms par tuile"),
                 {lives[k].setup.logName, std::to_string(ls.live.placed), std::to_string(ls.live.pings),
                  std::to_string(ls.messages), std::to_string(ls.tiles), std::string(mb), std::string(ms)}));
    if (ls.live.navMissing > 0)
      c.out(Format(Tr("  AVERTISSEMENT : {0}"),
                   {Format(Tr("{0} pings sans navigation de HydroBridge (hors de la piste ou dans un trou) : écartés"),
                           {std::to_string(ls.live.navMissing)})}));
    const std::string e = runs[k]->error();
    if (!e.empty() && !interrupted) {
      c.err(Format(Tr("mosaïque en direct de {0} : {1}"), {lives[k].setup.logName, e}));
      code = kFail;
    }
  }
  return code;
}

int CmdReplay(const Parsed& p, const CliContext& c) {
  if (p.positional.size() != 1) {
    HelpReplay(c);
    return kUsage;
  }
  if (p.has("servir") && (p.has("sortie") || p.has("remplacer"))) {
    c.err(Tr("--servir ne s'emploie pas avec --sortie ni --remplacer"));
    return kUsage;
  }
  if (!p.has("servir") && p.has("vitesse")) {
    c.err(Tr("--vitesse ne s'emploie qu'avec --servir"));
    return kUsage;
  }
  if (!p.has("servir") && p.has("sonar")) {
    c.err(Tr("--sonar ne s'emploie qu'avec --servir"));
    return kUsage;
  }
  std::vector<std::string> files;
  std::string err;
  RawSessionInfo s;
  if (!FindSessionFiles(p.positional[0], files, err) || !OpenRawSession(files, s, err)) {
    c.err(err);
    return kFail;
  }
  if (s.firstNs < 0) {
    c.err(Format(Tr("aucune phrase dans le brut de la session {0}"), {s.sessionId}));
    return kFail;
  }
  if (!ApplyPashrOptions(p, c, s) || !ApplyLatencyOptions(p, c, s)) return kUsage;
  return p.has("servir") ? CmdReplayServe(p, c, s) : CmdReplayOffline(p, c, s);
}

// ---------------------------------------------------------------- sonar (T14c)
int CmdSonar(const Parsed& p, const CliContext& c) {
  if (p.positional.size() < 2) {
    HelpSonar(c);
    return kUsage;
  }
  for (const char* k : {"json", "rejetees", "servir", "vitesse", "pashr", "latence", "sonar"})
    if (p.has(k)) {
      c.err(Format(Tr("--{0} ne s'emploie pas avec sonar"), {k}));
      return kUsage;
    }
  SonarCommand cmd;
  cmd.session = p.positional[0];
  cmd.logs.assign(p.positional.begin() + 1, p.positional.end());
  if (p.has("decalage")) {
    std::string v = p.get("decalage");
    std::replace(v.begin(), v.end(), ',', '.');
    if (!bathycore::util::ParseNumber(v, '.', cmd.offsetS) || !(std::fabs(cmd.offsetS) <= 1e9)) {
      c.err(Format(Tr("--decalage : nombre de secondes attendu : {0}"), {p.get("decalage")}));
      return kUsage;
    }
    cmd.forced = true;
  }
  cmd.outDir = p.get("sortie");
  cmd.replace = p.has("remplacer");
  cmd.mosaic = p.has("mosaique");
  cmd.soundings = p.has("sondes");
  if (p.has("classes")) {
    const std::string v = p.get("classes");
    if (v.size() != 1 || v[0] < '2' || v[0] > '6') {
      c.err(Format(Tr("--classes : nombre de classes attendu, de 2 à 6 : {0}"), {v}));
      return kUsage;
    }
    cmd.classes = v[0] - '0';
  }
  if (p.has("pixel") && !cmd.mosaic) {
    c.err(Format(Tr("--{0} s'emploie seulement avec --mosaique"), {"pixel"}));
    return kUsage;
  }
  if (p.has("levier")) {
    if (!ParseLever(p.get("levier"), cmd.lever)) {
      c.err(Format(Tr("--levier : trois distances en mètres attendues, « avant;tribord;bas » : {0}"), {p.get("levier")}));
      return kUsage;
    }
    cmd.leverGiven = true;
  }
  if (p.has("immersion")) {
    if (!cmd.soundings) {
      c.err(Format(Tr("--{0} s'emploie seulement avec --sondes"), {"immersion"}));
      return kUsage;
    }
    std::string v = p.get("immersion");
    std::replace(v.begin(), v.end(), ',', '.');
    if (!bathycore::util::ParseNumber(v, '.', cmd.immersionM) || !(cmd.immersionM >= 0 && cmd.immersionM <= 50)) {
      c.err(Format(Tr("--immersion : profondeur du transducteur en mètres attendue, de 0 à 50 : {0}"),
                   {p.get("immersion")}));
      return kUsage;
    }
    cmd.immersionGiven = true;
  }
  if (p.has("ecran")) {
    if (!cmd.mosaic && !cmd.soundings) {
      c.err(Format(Tr("--{0} s'emploie seulement avec --mosaique ou --sondes"), {"ecran"}));
      return kUsage;
    }
    cmd.display = p.get("ecran");
  }
  cmd.configPath = app::ResolveConfigPath(p.get("config"));
  if (p.has("pixel")) {
    std::string v = p.get("pixel");
    std::replace(v.begin(), v.end(), ',', '.');
    if (!bathycore::util::ParseNumber(v, '.', cmd.pixelM) || !(cmd.pixelM >= 0.02 && cmd.pixelM <= 10)) {
      c.err(Format(Tr("--pixel : pas en mètres attendu, de 0,02 à 10 : {0}"), {p.get("pixel")}));
      return kUsage;
    }
  }
  return RunSonar(cmd, c);
}

}  // namespace

bool IsCliCommand(const std::vector<std::string>& args) {
  if (args.size() < 2) return false;
  if (!Command(args[1]).empty()) return true;
  return args[1] == "--aide" || args[1] == "--help" || args[1] == "-h";
}

int RunCli(const std::vector<std::string>& args, const CliContext& given) {
  // sorties traduites à l'écriture (détails et erreurs des couches basses : io::Msg)
  CliContext c = given;
  if (given.out) c.out = [f = given.out](const std::string& l) { f(io::Render(l)); };
  if (given.err) c.err = [f = given.err](const std::string& l) { f(io::Render(l)); };
  const Parsed p = Parse(args);
  SetCliLanguage(p);
  if (!p.bad.empty()) {
    c.err(Format(Tr("option inconnue : {0}"), {p.bad}));
    if (p.command == "info") HelpInfo(c);
    else if (p.command == "rejeu") HelpReplay(c);
    else if (p.command == "export") HelpExport(c);
    else if (p.command == "sonar") HelpSonar(c);
    else HelpGeneral(c);
    return kUsage;
  }
  if (p.command.empty()) {
    HelpGeneral(c);
    return p.has("aide") ? kOk : kUsage;
  }
  if (p.has("aide")) {
    if (p.command == "info") HelpInfo(c);
    else if (p.command == "rejeu") HelpReplay(c);
    else if (p.command == "sonar") HelpSonar(c);
    else HelpExport(c);
    return kOk;
  }
  if (p.command == "info") return CmdInfo(p, c);
  if (p.command == "export") return CmdExport(p, c);
  if (p.command == "sonar") return CmdSonar(p, c);
  return CmdReplay(p, c);
}

}  // namespace hb::cli
