// OpenBathy - HydroBridge : exécutable du service autonome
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

// hydrobridge [--config <fichier>] [--version] [--nouveau-code]   (A-VALIDER Q21)
// hydrobridge info | rejeu | export …, hydrobridge --aide : ligne de commande (consigne T06, A-VALIDER Q28)
// Tourne jusqu'à Ctrl+C, Ctrl+Break, la fermeture de la console (Windows), SIGINT ou SIGTERM : l'enregistrement est
// alors fermé proprement (session_end, fichiers fermés, empreintes). Codes de sortie : 0 arrêt normal, 1 démarrage
// impossible (message par erreur), 2 option inconnue.

#include "app/App.h"
#include "app/Lang.h"
#include "cli/Cli.h"
#include "cli/Sonar.h"
#include "io/Message.h"

#include "bathycore/util/Text.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <csignal>
#endif

#ifndef HB_VERSION
#define HB_VERSION "0.0.0"
#endif

namespace {

using bathycore::util::Format;
using bathycore::util::Tr;

std::atomic<bool> g_stop{false};
std::mutex g_doneM;
std::condition_variable g_doneCv;
bool g_done = false;

std::mutex g_printM;

// Langue courante du fil, pour les messages du système (io::SetMessageLanguage)
const char* CurrentLanguageCode() {
  switch (hb::app::CurrentLanguage()) {
    case hb::app::Language::En: return "en";
    case hb::app::Language::Ru: return "ru";
    default: return "fr";
  }
}
void Print(const std::string& raw) {
  const std::string s = hb::io::Render(raw);  // langue du service
  std::lock_guard<std::mutex> lk(g_printM);
  std::fwrite(s.data(), 1, s.size(), stdout);
  std::fputc('\n', stdout);
  std::fflush(stdout);
}
void PrintErr(const std::string& raw) {
  const std::string s = hb::io::Render(raw);
  std::lock_guard<std::mutex> lk(g_printM);
  std::fwrite(s.data(), 1, s.size(), stderr);
  std::fputc('\n', stderr);
  std::fflush(stderr);
}

#if defined(_WIN32)
BOOL WINAPI OnConsole(DWORD ev) {
  g_stop = true;
  if (ev == CTRL_CLOSE_EVENT || ev == CTRL_LOGOFF_EVENT || ev == CTRL_SHUTDOWN_EVENT) {
    // le système termine le processus au retour : attendre la fin propre (il accorde environ 5 s)
    std::unique_lock<std::mutex> lk(g_doneM);
    g_doneCv.wait_for(lk, std::chrono::milliseconds(4500), [] { return g_done; });
  }
  return TRUE;
}
#else
void OnSignal(int) { g_stop = true; }
#endif

void InstallStopHandlers() {
#if defined(_WIN32)
  SetConsoleCtrlHandler(OnConsole, TRUE);
#else
  struct sigaction sa {};
  sa.sa_handler = OnSignal;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGINT, &sa, nullptr);
  sigaction(SIGTERM, &sa, nullptr);
  signal(SIGPIPE, SIG_IGN);
#endif
}

int Run(const std::vector<std::string>& args) {
  hb::app::SetLanguage(hb::app::SystemLanguage());
  bathycore::util::SetTranslator(&hb::app::Translate);
  hb::io::SetMessageLanguage(&CurrentLanguageCode);
  if (hb::cli::IsCliCommand(args)) {
    InstallStopHandlers();  // Ctrl+C : rejeu interrompu proprement
    hb::cli::CliContext c;
    c.out = Print;
    c.err = PrintErr;
    c.stop = &g_stop;
    c.hbVersion = HB_VERSION;
    const int rc = hb::cli::RunCli(args, c);
    {
      std::lock_guard<std::mutex> lk(g_doneM);
      g_done = true;
    }
    g_doneCv.notify_all();
    return rc;
  }
  std::string config;
  bool newCode = false;
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--version") {
      Print(std::string("HydroBridge ") + HB_VERSION);
      return 0;
    }
    if (args[i] == "--nouveau-code") {
      newCode = true;
    } else if (args[i] == "--config" && i + 1 < args.size()) {
      config = args[++i];
    } else {
      Print(Format(Tr("option inconnue : {0}"), {args[i]}));
      Print(Tr("usage : hydrobridge [--config <fichier>] [--version] [--nouveau-code]"));
      Print(Tr("        hydrobridge --aide : commandes info, rejeu, export, sonar"));
      return 2;
    }
  }
  if (newCode) {
    std::string code, err;
    if (!hb::app::NewPairingCode(config, code, err)) {
      Print(err);
      return 1;
    }
    Print(Format(Tr("nouveau code d'appairage : {0}"), {code}));
    return 0;
  }
  InstallStopHandlers();
  hb::app::AppOptions o;
  o.configPath = config;
  o.hbVersion = HB_VERSION;
  o.print = Print;
  o.echoNav = &hb::cli::SonarSessionTrack;  // échogramme : position du curseur par la navigation (T14g)
  hb::app::App app;
  std::vector<std::string> errors;
  if (!app.start(o, errors)) {
    Print(Tr("HydroBridge n'a pas pu démarrer :"));
    for (const auto& e : errors) Print("  " + e);
    return 1;
  }
  while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  Print(Tr("arrêt demandé : fin de l'enregistrement…"));
  app.stop();
  {
    std::lock_guard<std::mutex> lk(g_doneM);
    g_done = true;
  }
  g_doneCv.notify_all();
  return 0;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> args;
  for (int i = 0; i < argc; ++i) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string u(n > 0 ? static_cast<size_t>(n - 1) : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &u[0], n, nullptr, nullptr);
    args.push_back(u);
  }
  return Run(args);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
