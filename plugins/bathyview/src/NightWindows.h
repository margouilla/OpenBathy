// OpenBathy - BathyView : fenêtres au crépuscule et la nuit (A-VALIDER Q76 f et g)
// Copyright (C) 2026 Marcaurelio Franzetti
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Fond gris d'OpenCPN (DimeWindow), puis textes remis à un contraste lisible. Là où OpenCPN ne touche pas aux fenêtres
// (macOS, système déjà en couleurs sombres), leur fond n'est pas changé non plus.
#pragma once
#include <wx/dialog.h>

#include <cstdint>
#include <functional>

// Fenêtre suivie : couleurs mises à chaque ouverture et à chaque changement de mode ; `changed` : couleurs propres de la
// fenêtre à refaire. À appeler dès le début du constructeur.
void FollowScheme(wxDialog* d, std::function<void()> changed = {});
void RefreshWindowsScheme();  // le mode vient de changer (core/NightColors)

// Textes de couleur et étiquettes à fond de couleur : couleur de jour donnée, adaptée au fond au crépuscule et la nuit
void SetTone(wxWindow* w, const wxColour& day);
void SetBack(wxWindow* w, const wxColour& day);
wxColour ToneOn(const wxColour& day, const wxWindow* w);  // la même adaptation, pour une ligne de liste
// Case de tableau : fond de couche assombri et texte lisible dessus
wxColour CellBack(const wxColour& day);
wxColour CellText(const wxColour& day, const wxColour& back);

// Courbes (marée, niveau d'eau)
wxColour ChartBack();                     // blanc de jour, gris très foncé ensuite
wxColour ChartInk(const wxColour& day);   // textes : lisibles sur le fond
wxColour ChartGrid(const wxColour& day);  // quadrillage : de jour gris clair, ensuite gris foncé
wxColour ChartLine(const wxColour& day);  // courbes et repères
