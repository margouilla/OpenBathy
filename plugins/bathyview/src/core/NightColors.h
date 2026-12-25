// OpenBathy - BathyView : couleurs de jour, de crépuscule et de nuit (A-VALIDER Q76)
// Copyright (C) 2026 Marcaurelio Franzetti
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Seul l'affichage change : réglages, base et exports gardent les couleurs de jour. La carte et les légendes passent
// par les mêmes fonctions, donc par les mêmes couleurs. De jour, toutes ces fonctions rendent la couleur reçue.
#pragma once
#include <cstdint>

namespace pd {

enum class DisplayScheme { Day, Dusk, Night };

// Mode courant (fil de l'interface seulement)
DisplayScheme CurrentScheme();
void SetCurrentScheme(DisplayScheme s);
inline bool DarkScheme() { return CurrentScheme() != DisplayScheme::Day; }

float LayerDim();                       // facteur des couches : 1 ; 0,5 ; 0,25 (celui des couleurs propres d'OpenCPN)
uint32_t DimLayer(uint32_t c);          // couches et leurs légendes, fonds des bandeaux et des étiquettes
uint32_t DimClass(uint32_t c);          // classes de fond : comme DimLayer, mais jamais confondues avec le noir des cartes
uint32_t DimSign(uint32_t c);           // symboles et bandeaux d'avertissement : moins assombris (0,55 ; 0,4)
uint32_t LightText();                   // texte clair des bandeaux, légendes et étiquettes (blanc de jour)
uint32_t SignText();                    // texte de SIMULATION et des autres avertissements (blanc de jour)
uint32_t NightHalo();                   // bord sombre des sondes et des isobathes, au crépuscule et la nuit
uint32_t DimLine(uint32_t c);           // isobathes : de la teinte choisie, claires au crépuscule et la nuit

double Contrast(uint32_t a, uint32_t b);  // 1 (invisible) à 21
// Fenêtres : couleur rapprochée du blanc ou du noir jusqu'à être lisible sur `bg` (contraste d'au moins 3,5)
uint32_t ReadableOn(uint32_t c, uint32_t bg);

}  // namespace pd
