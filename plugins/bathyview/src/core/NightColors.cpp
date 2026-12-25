// OpenBathy - BathyView : couleurs de jour, de crépuscule et de nuit (A-VALIDER Q76)
// Copyright (C) 2026 Marcaurelio Franzetti
// SPDX-License-Identifier: GPL-2.0-or-later
#include "NightColors.h"

#include <algorithm>
#include <cmath>

#include "ColorRamp.h"

namespace pd {
namespace {
DisplayScheme g_scheme = DisplayScheme::Day;

// valeur selon le mode
template <class T>
T Pick(T day, T dusk, T night) {
  return g_scheme == DisplayScheme::Night ? night : g_scheme == DisplayScheme::Dusk ? dusk : day;
}

uint32_t Scale(uint32_t c, double k) {
  const auto m = [k](int v) { return std::min(255, static_cast<int>(std::lround(v * k))); };
  return RGBA(m(R_(c)), m(G_(c)), m(B_(c)), A_(c));
}
uint32_t Mix(uint32_t a, uint32_t b, double w) {
  const auto m = [w](int x, int y) { return static_cast<int>(std::lround(x + (y - x) * w)); };
  return RGBA(m(R_(a), R_(b)), m(G_(a), G_(b)), m(B_(a), B_(b)), A_(a));
}
uint32_t Grey(int v) { return RGBA(v, v, v); }

double Luminance(uint32_t c) {  // sRVB, 0 à 1
  const auto l = [](int v) {
    const double x = v / 255.0;
    return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * l(R_(c)) + 0.7152 * l(G_(c)) + 0.0722 * l(B_(c));
}
}  // namespace

DisplayScheme CurrentScheme() { return g_scheme; }
void SetCurrentScheme(DisplayScheme s) { g_scheme = s; }

float LayerDim() { return Pick(1.f, 0.5f, 0.25f); }
uint32_t DimLayer(uint32_t c) { return Scale(c, LayerDim()); }
uint32_t DimSign(uint32_t c) { return Scale(c, Pick(1.0, 0.55, 0.4)); }
uint32_t LightText() { return Grey(Pick(255, 170, 100)); }
uint32_t SignText() { return Grey(Pick(255, 200, 150)); }
uint32_t NightHalo() { return Grey(7); }  // noir des cartes ENC de nuit (S-52)

uint32_t DimClass(uint32_t c) {
  const uint32_t d = DimLayer(c);
  if (!DarkScheme() || std::max({R_(c), G_(c), B_(c)}) == 0) return d;
  const double least = Pick(0.0, 0.030, 0.017);  // violet foncé (classe 1) et bleu (classe 2) : même teinte, plus clairs
  uint32_t r = d;
  for (double k = LayerDim(); Luminance(r) < least && k < 1.0;) r = Scale(c, k += 0.01);
  return r;
}

uint32_t DimLine(uint32_t c) {
  if (!DarkScheme()) return c;
  const int top = std::max({R_(c), G_(c), B_(c)}), most = Pick(255, 220, 150);
  if (top == 0) return LightText();
  // même teinte, à une luminosité perçue fixe (le bleu et le rouge paraissent plus sombres que le vert) ; bleu ou
  // rouge purs : un peu de blanc quand la couleur seule n'y suffit pas
  const double least = Pick(1.0, 0.20, 0.07);
  uint32_t r = c;
  for (int v = 1; v <= most; ++v)
    if (Luminance(r = Scale(c, static_cast<double>(v) / top)) >= least) return r;
  const uint32_t pure = r, grey = Grey(most);
  for (int k = 1; k <= 20 && Luminance(r) < least; ++k) r = Mix(pure, grey, k / 20.0);
  return r;
}

double Contrast(uint32_t a, uint32_t b) {
  const double x = Luminance(a) + 0.05, y = Luminance(b) + 0.05;
  return std::max(x, y) / std::min(x, y);
}

uint32_t ReadableOn(uint32_t c, uint32_t bg) {
  constexpr double kLeast = 3.5;
  const uint32_t to = Contrast(Grey(255), bg) >= Contrast(Grey(0), bg) ? Grey(255) : Grey(0);
  uint32_t r = c;
  for (int k = 1; k <= 20 && Contrast(r, bg) < kLeast; ++k) r = Mix(c, to, k / 20.0);
  return r;
}

}  // namespace pd
