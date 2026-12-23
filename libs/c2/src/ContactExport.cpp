// OpenBathy - libs/c2 : contacts du sonar latéral écrits en GPX et en GeoJSON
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
#include "bathycore/c2/ContactExport.h"

#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Time.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>

namespace bathycore::c2 {

using util::Format;
using util::JsonWriter;
using util::Tr;

namespace {

// Texte d'un élément XML ; caractères de commande interdits en XML 1.0 retirés
std::string Xml(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;";
    else if (static_cast<unsigned char>(c) >= 0x20 || c == '\n' || c == '\t') o += c;
  }
  return o;
}

std::string Num(double v, const char* fmt) {
  char b[64];
  std::snprintf(b, sizeof b, fmt, v);
  for (char* p = b; *p; ++p)
    if (*p == ',') *p = '.';
  return b;
}

const char* KindText(const std::string& k) {
  return k == "wreck" ? Tr("épave") : k == "rock" ? Tr("roche") : k == "structure" ? Tr("structure") : Tr("autre");
}

std::string Label(const Contact& c) { return (c.simulated ? "SIMULATION " : "") + c.label; }

// Degrés à 8 décimales (1 mm)
double Deg(double v) { return std::round(v * 1e8) / 1e8; }

using LonLat = std::array<double, 2>;

// Les segments ab et cd se coupent-ils ailleurs qu'à une extrémité ?
bool Cross(const LonLat& a, const LonLat& b, const LonLat& c, const LonLat& d) {
  const auto side = [](const LonLat& p, const LonLat& q, const LonLat& r) {
    return (q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0]);
  };
  return side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0;
}

// Contour tracé à main levée : ses petits croisements (navigation, cap) feraient un polygone invalide pour un SIG. Mêmes
// sommets, parcours retourné entre deux segments qui se coupent : le périmètre diminue chaque fois, donc cela finit.
void Uncross(std::vector<LonLat>& r) {
  const size_t n = r.size();
  size_t left = 20 * n;  // garde-fou (arrondis)
  for (bool again = true; again && left > 0;) {
    again = false;
    for (size_t i = 0; i + 2 < n; ++i)
      for (size_t j = i + 2; j < n && left > 0; ++j) {
        if (!Cross(r[i], r[i + 1], r[j], r[(j + 1) % n])) continue;
        std::reverse(r.begin() + static_cast<std::ptrdiff_t>(i) + 1, r.begin() + static_cast<std::ptrdiff_t>(j) + 1);
        again = true;
        --left;
      }
  }
}

// Anneau fermé sans croisement, sens antihoraire (RFC 7946 § 3.1.6), longitudes continues autour du contact (180°) ;
// faux : moins de trois sommets distincts ou surface nulle
bool Ring(const Contact& c, std::vector<LonLat>& ring) {
  ring.clear();
  for (const auto& p : c.outline) {
    double lon = p[1];
    if (lon - c.lon > 180) lon -= 360;
    else if (lon - c.lon < -180) lon += 360;
    const LonLat v = {{Deg(lon), Deg(p[0])}};
    if (ring.empty() || v != ring.back()) ring.push_back(v);
  }
  while (ring.size() > 1 && ring.front() == ring.back()) ring.pop_back();
  if (ring.size() < 3) return false;
  Uncross(ring);
  double area = 0;  // relative au premier sommet : pas de perte de précision
  for (size_t k = 1; k + 1 < ring.size(); ++k)
    area += (ring[k][0] - ring[0][0]) * (ring[k + 1][1] - ring[0][1]) -
            (ring[k + 1][0] - ring[0][0]) * (ring[k][1] - ring[0][1]);
  if (area == 0) return false;
  if (area < 0) ring = std::vector<LonLat>(ring.rbegin(), ring.rend());
  ring.push_back(ring.front());
  return true;
}

void Properties(JsonWriter& w, const ContactToExport& x, const char* part) {
  const Contact& c = x.contact;
  w.key("properties").beginObject().key("id").value(c.id).key("part").value(part).key("kind").value(c.kind);
  w.key("label").value(Label(c)).key("note").value(c.note);
  w.key("length_m").value(c.lengthM).key("width_m").value(c.widthM).key("height_m").value(c.heightM);
  w.key("time_utc").value(util::IsoUtc(c.t, 3)).key("session").value(x.session);
  w.key("simulated").value(c.simulated).endObject();
}

}  // namespace

std::string ContactsGpx(const std::vector<ContactToExport>& contacts, const std::string& creator) {
  std::string o = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<gpx version=\"1.1\" creator=\"" + Xml(creator) +
                  "\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n";
  for (const auto& x : contacts) {
    const Contact& c = x.contact;
    std::string desc;
    const auto line = [&desc](const std::string& s) { desc += (desc.empty() ? "" : "\n") + s; };
    if (std::isfinite(c.heightM)) line(Format(Tr("hauteur ≈ {0} m"), {Num(c.heightM, "%.1f")}));
    if (std::isfinite(c.lengthM)) line(Format(Tr("longueur {0} m"), {Num(c.lengthM, "%.1f")}));
    if (std::isfinite(c.widthM)) line(Format(Tr("largeur {0} m"), {Num(c.widthM, "%.1f")}));
    if (c.outline.size() >= 3) {  // contour (T19e, suite) : sommets « lat lon » en degrés
      std::string v;
      for (const auto& p : c.outline) v += (v.empty() ? "" : " ; ") + Num(p[0], "%.7f") + " " + Num(p[1], "%.7f");
      line(Format(Tr("contour : {0}"), {v}));
    }
    if (!c.note.empty()) line(c.note);
    if (c.simulated) line("SIMULATION");
    o += "  <wpt lat=\"" + Num(c.lat, "%.8f") + "\" lon=\"" + Num(c.lon, "%.8f") + "\">\n";
    o += "    <time>" + util::IsoUtc(c.t, 3) + "</time>\n";
    o += "    <name>" + Xml(Label(c)) + "</name>\n";
    if (!desc.empty()) o += "    <desc>" + Xml(desc) + "</desc>\n";
    o += "    <type>" + Xml(KindText(c.kind)) + "</type>\n  </wpt>\n";
  }
  return o + "</gpx>\n";
}

std::string ContactsGeoJson(const std::vector<ContactToExport>& contacts, const std::string& creator) {
  bool sim = false;
  for (const auto& x : contacts) sim = sim || x.contact.simulated;
  JsonWriter w;
  w.beginObject().key("type").value("FeatureCollection").key("name").value("contacts");
  w.key("generator").value(creator).key("simulated").value(sim).key("features").beginArray();
  for (const auto& x : contacts) {
    const Contact& c = x.contact;
    w.beginObject().key("type").value("Feature").key("geometry").beginObject().key("type").value("Point");
    w.key("coordinates").beginArray().value(Deg(c.lon)).value(Deg(c.lat)).endArray().endObject();
    Properties(w, x, "point");
    w.endObject();
    std::vector<LonLat> ring;
    if (!Ring(c, ring)) continue;
    w.beginObject().key("type").value("Feature").key("geometry").beginObject().key("type").value("Polygon");
    w.key("coordinates").beginArray().beginArray();
    for (const auto& p : ring) w.beginArray().value(p[0]).value(p[1]).endArray();
    w.endArray().endArray().endObject();
    Properties(w, x, "outline");
    w.endObject();
  }
  w.endArray().endObject();
  return w.str() + "\n";
}

}  // namespace bathycore::c2
