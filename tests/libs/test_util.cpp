// bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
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

// Essais de bathycore::util :
//  1. chemins UTF-8 (dossier « Données été », nom accentué) : écriture, relecture, taille, absent ;
//  2. nombres (indépendants de la locale), JSON (lecture, écriture relue), UUID, SHA-256 (vecteurs FIPS 180-4, fichier accentué) ;
//  3. zlib (aller-retour, adler32, flux abîmés, flux sans fin refusé), CRC-32, traduction des messages ;
//  4. archives .zip et .7z d'essai (tests/data/archives, simulées) copiées sous un chemin accentué : liste,
//     extraction comparée à attendu.txt, sans sous-dossiers, filtre, noms dangereux, archive tronquée ;
//  5. --gros : fichier de 4 Gio + 64 Mio, repères relus au-delà de 2 et de 4 Gio (positions 64 bits,
//     y compris sur les plateformes 32 bits) ; archives zip (ZIP64) et 7z de plus de 4 Gio, entrées au-delà de
//     4 Gio extraites.
// Usage : test_util [--dir <dossier temporaire>] [--gros]
// Fichiers temporaires effacés à la fin si tout a réussi, gardés sinon.

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Number.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Archive.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Time.h"
#include "bathycore/util/Uuid.h"
#include "bathycore/util/Zlib.h"

#include <algorithm>
#include <chrono>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

namespace fs = std::filesystem;
using namespace bathycore::util;

namespace {

std::error_code& ec_ignore() {
  static thread_local std::error_code ec;
  return ec;
}

fs::path P(const std::string& u8) { return fs::u8path(u8); }
std::string U8(const fs::path& p) { return p.u8string(); }

int TestAccents(const fs::path& dir) {
  const fs::path sub = dir / P(u8"Données été");
  std::error_code ec;
  fs::create_directories(sub, ec);
  CHECK(!ec);
  const std::string text = u8"Données été — crème brûlée";
  const std::string f = U8(sub / P(u8"crème brûlée.txt"));
  std::FILE* w = OpenUtf8(f, "wb");
  CHECK(w != nullptr);
  CHECK(std::fwrite(text.data(), 1, text.size(), w) == text.size());
  CHECK(std::fclose(w) == 0);
  CHECK(fs::file_size(sub / P(u8"crème brûlée.txt")) == text.size());

  std::FILE* r = OpenUtf8(f, "rb");
  CHECK(r != nullptr);
  CHECK(Seek64(r, 0, SEEK_END) == 0);
  CHECK(Tell64(r) == static_cast<int64_t>(text.size()));
  CHECK(Seek64(r, 9, SEEK_SET) == 0);  // après « Données » (8 octets en UTF-8) et l'espace
  char buf[64] = {};
  CHECK(std::fread(buf, 1, 3, r) == 3);
  CHECK(std::string(buf, 3) == u8"ét");  // « ét »
  CHECK(Tell64(r) == 12);
  CHECK(std::fclose(r) == 0);

  CHECK(OpenUtf8(U8(sub / P(u8"absent é.txt")), "rb") == nullptr);

  // taille, date, effacement, flux C++ sur le même chemin accentué
  const std::string u8f = U8(sub / P(u8"crème brûlée.txt"));
  CHECK(FileSize(u8f) == static_cast<int64_t>(text.size()));
  CHECK(FileMTime(u8f) > 1700000000);  // après 2023
  CHECK(FileSize(U8(sub / P(u8"absent é.txt"))) == -1 && FileMTime(U8(sub / P(u8"absent é.txt"))) == 0);
  {
    std::ifstream in;
    OpenIn(in, u8f, std::ios::in | std::ios::binary);
    CHECK(in.is_open());
    std::string back((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(back == text);
  }
  const std::string u8o = U8(sub / P(u8"écrit été.txt"));
  {
    std::ofstream out;
    OpenOut(out, u8o, std::ios::out | std::ios::binary);
    CHECK(out.is_open());
    out << "abc";
  }
  CHECK(FileSize(u8o) == 3 && U8Path(u8o) == sub / P(u8"écrit été.txt"));
  RemoveFile(u8o);
  CHECK(FileSize(u8o) == -1);
  RemoveFile(u8o);  // absent : sans effet
  // fichier lu en entier, remplacé d'un coup (jamais à moitié écrit)
  const std::string u8r = U8(sub / P(u8"réglages é.json"));
  std::string content, err;
  CHECK(!ReadWholeFile(u8r, content));
  CHECK(WriteFileReplace(u8r, u8"{\"a\":\"é\"}", err));
  CHECK(WriteFileReplace(u8r, "{}", err));
  CHECK(ReadWholeFile(u8r, content) && content == "{}");
  CHECK(FileSize(u8r + ".tmp") == -1);
  CHECK(!WriteFileReplace(U8(sub / P(u8"absent é") / P("x.json")), "x", err) && !err.empty());
  CHECK(ReadWholeFile(u8r, content) && content == "{}");
  RemoveFile(u8r);
  // texte à trous ({0}, {1}… ; « {{ »)
  CHECK(Format(u8"{1} et {0} — {{0} {2}", {u8"été", "b"}) == u8"b et été — {0} {2}");
  CHECK(Format("", {"x"}).empty() && Format(nullptr, {}).empty());
  std::printf("chemin accentué (%s) : OK\n", U8(sub.filename()).c_str());
  return 0;
}

int TestNumber() {
  double v = 0;
  CHECK(ParseNumber("12.5", '.', v) && v == 12.5);
  CHECK(ParseNumber("-3e2", '.', v) && v == -300);
  CHECK(ParseNumber("  +0.125 ", '.', v) && v == 0.125);
  CHECK(ParseNumber("1,5", ',', v) && v == 1.5);
  CHECK(ParseNumber("48.3904567", '.', v) && v == 48.3904567);
  CHECK(!ParseNumber("", '.', v) && !ParseNumber("abc", '.', v) && !ParseNumber("1.5x", '.', v));
  CHECK(!ParseNumber("1,5", '.', v));  // « 1 » puis « 5 » : refusé
  CHECK(!ParseNumber("1e999", '.', v));  // non fini
  {  // lecture en flux : plusieurs nombres, fin de ligne, nombre collé à un autre caractère
    const std::string s = " 1.5;-2e1\t3\n4x";
    const char* p = s.c_str();
    const char* e = p + s.size();
    double a = 0, b = 0, c = 0;
    CHECK(ParseNumberAt(p, e, a) && ParseNumberAt(p, e, b) && ParseNumberAt(p, e, c));
    CHECK(a == 1.5 && b == -20 && c == 3 && *p == '\n');
    CHECK(!ParseNumberAt(p, e, a));  // fin de ligne
    ++p;
    CHECK(!ParseNumberAt(p, e, a));  // « 4x »
    CHECK(IsNumberSep(';') && IsNumberSep('\r') && !IsNumberSep('\n') && !IsNumberSep('x'));
  }
  // locale à virgule décimale (si le système la fournit) : le résultat ne change pas
  const char* loc = std::setlocale(LC_NUMERIC, "fr_FR.UTF-8");
  if (!loc) loc = std::setlocale(LC_NUMERIC, "French_France.1252");
  CHECK(ParseNumber("2.25", '.', v) && v == 2.25);
  std::setlocale(LC_NUMERIC, "C");
  std::printf("nombres : OK%s\n", loc ? " (locale française comprise)" : "");
  return 0;
}

int TestJson() {
  Json j;
  std::string err;
  CHECK(Json::Parse("\xEF\xBB\xBF{\"a\":[1,2.5,-3e2],\"b\":{\"c\":\"\\u00e9\\n\",\"d\":true,\"e\":null},"
                    "\"n\":\"42\",\"s\":\"\\ud83c\\udf0a\"}", j, err));
  CHECK(j.isObject() && j["a"].isArray() && j["a"].size() == 3 && j["a"][1].num() == 2.5);
  CHECK(j["a"][2].integer() == -300 && j["a"][7].isNull());
  CHECK(j["b"]["c"].str() == u8"é\n" && j["b"]["d"].boolean() && j["b"]["e"].isNull());
  CHECK(j["n"].num() == 42 && j["n"].str() == "42" && j["a"][size_t(0)].str() == "1" && j["a"][1].str() == "2.5");
  CHECK(j["s"].str() == "\xF0\x9F\x8C\x8A");  // paire de substitution -> U+1F30A
  CHECK(!j.has("x") && j["x"]["y"].isNull() && j["x"].num(7) == 7 && j.members().size() == 4);
  CHECK(!Json::Parse("{\"a\":}", j, err) && !err.empty());
  CHECK(!Json::Parse("[1,2", j, err) && !Json::Parse("{} x", j, err) && !Json::Parse("\"abc", j, err));
  CHECK(!Json::Parse("[1.2.3]", j, err) && !Json::Parse("\"\\q\"", j, err));
  CHECK(!Json::Parse(std::string(66, '[') + std::string(66, ']'), j, err));  // plus de 65 niveaux
  CHECK(Json::Parse(std::string(65, '[') + std::string(65, ']'), j, err));
  std::printf("JSON : OK\n");
  return 0;
}

int TestJsonWriter() {
  JsonWriter w;
  w.beginObject()
      .key("type").value("note")
      .key("text").value(u8"Guillemet \" barre \\ é\n\t\x01 fin")
      .key("n").value(int64_t{-9007199254740993})
      .key("u").value(uint64_t{18446744073709551615ull})
      .key("ok").value(true)
      .key("x").value(0.1)
      .key("y").value(-1.5e-300)
      .key("inf").value(HUGE_VAL)
      .key("nan").value(std::nan(""))
      .key("vide").null()
      .key("a").beginArray().value(1).value("b").beginObject().endObject().beginArray().endArray().endArray()
      .endObject();
  CHECK(w.ok());
  Json j;
  std::string err;
  CHECK(Json::Parse(w.str(), j, err));
  CHECK(j["type"].str() == "note" && j["text"].str() == u8"Guillemet \" barre \\ é\n\t\x01 fin");
  CHECK(w.str().find("\\u0001") != std::string::npos && w.str().find("barre \\\\ ") != std::string::npos);
  CHECK(w.str().find("\"n\":-9007199254740993,") != std::string::npos);
  CHECK(w.str().find("\"u\":18446744073709551615,") != std::string::npos);
  CHECK(j["ok"].boolean() && j["x"].num() == 0.1 && j["y"].num() == -1.5e-300);
  CHECK(w.str().find("\"x\":0.1,") != std::string::npos);
  CHECK(j["inf"].isNull() && j["nan"].isNull() && j["vide"].isNull() && j["a"].size() == 4 && j["a"][1].str() == "b");
  CHECK(j["a"][2].isObject() && j["a"][3].isArray());
  // indépendant de la locale (virgule décimale)
  const char* old = std::setlocale(LC_NUMERIC, nullptr);
  const std::string saved = old ? old : "C";
  if (std::setlocale(LC_NUMERIC, "fr_FR.UTF-8") || std::setlocale(LC_NUMERIC, "French_France.1252") ||
      std::setlocale(LC_NUMERIC, "de_DE.UTF-8")) {
    JsonWriter l;
    l.beginArray().value(2.5).endArray();
    std::setlocale(LC_NUMERIC, saved.c_str());
    CHECK(l.str() == "[2.5]");
  }
  std::setlocale(LC_NUMERIC, saved.c_str());
  // erreurs d'emploi
  JsonWriter b1;
  b1.beginObject().value(1).endObject();
  CHECK(!b1.ok());
  JsonWriter b2;
  b2.beginArray().key("k");
  CHECK(!b2.ok());
  JsonWriter b3;
  b3.beginObject().key("k");
  CHECK(!b3.ok());
  JsonWriter b4;
  CHECK(!b4.ok());
  std::printf("JSON (écriture) : OK\n");
  return 0;
}

int TestUuid() {
  const Uuid a = Uuid::Random();
  const Uuid b = Uuid::Random();
  CHECK(a != b && !a.isNil() && Uuid().isNil());
  const std::string s = a.str();
  CHECK(s.size() == 36 && s[8] == '-' && s[13] == '-' && s[14] == '4' && s[18] == '-' && s[23] == '-');
  CHECK(s[19] == '8' || s[19] == '9' || s[19] == 'a' || s[19] == 'b');
  Uuid c;
  CHECK(Uuid::Parse(s, c) && c == a);
  CHECK(Uuid::Parse("3F2A0000-0000-4000-8000-0000000000FF", c) &&
        c.str() == "3f2a0000-0000-4000-8000-0000000000ff");
  CHECK(!Uuid::Parse("3f2a0000-0000-4000-8000-0000000000f", c));
  CHECK(!Uuid::Parse("3f2a0000x0000-4000-8000-0000000000ff", c));
  CHECK(!Uuid::Parse("3f2a0000-0000-4000-8000-0000000000fg", c));
  std::map<std::string, int> seen;
  for (int i = 0; i < 10000; ++i) seen[Uuid::Random().str()]++;
  CHECK(seen.size() == 10000);
  std::printf("UUID : OK\n");
  return 0;
}

int TestSha(const fs::path& dir) {
  CHECK(Sha256::OfString("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(Sha256::OfString("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(Sha256::OfString(std::string(1000, 'a')) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
  CHECK(Sha256::OfString("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  // par morceaux de tailles variées = d'un coup (1 000 000 « a », vecteur FIPS)
  Sha256 h;
  const std::string a(1000, 'a');
  for (int i = 0; i < 1000; ++i) h.update(a.data(), a.size());
  CHECK(h.hex() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  const std::string f = U8(dir / P(u8"empreinte é.bin"));
  std::FILE* w = OpenUtf8(f, "wb");
  CHECK(w != nullptr);
  for (int i = 0; i < 1000; ++i) CHECK(std::fwrite(a.data(), 1, a.size(), w) == a.size());
  CHECK(std::fclose(w) == 0);
  CHECK(Sha256::OfFile(f) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  CHECK(Sha256::OfFile(U8(dir / P(u8"absent é.bin"))).empty());
  std::printf("SHA-256 : OK\n");
  return 0;
}

std::vector<uint8_t> Pattern(size_t n, uint32_t seed) {
  std::vector<uint8_t> v(n);
  uint32_t x = seed;
  for (size_t i = 0; i < n; ++i) {
    x = x * 1103515245u + 12345u;
    v[i] = static_cast<uint8_t>((i % 7 < 3) ? (x >> 24) & 3 : 'a' + (i / 64) % 26);  // en partie compressible
  }
  return v;
}

const char* FakeTr(const char* fr) {
  static const std::map<std::string, std::string> t = {{"Archive zip illisible", "Unreadable zip archive"},
                                                       {"Impossible d'ouvrir ", "Cannot open "}};
  auto it = t.find(fr);
  return it == t.end() ? nullptr : it->second.c_str();
}

int TestZlib() {
  const std::vector<uint8_t> d = Pattern(300000, 7);
  std::vector<uint8_t> z, back;
  for (int lvl = 0; lvl <= 10; ++lvl) {
    CHECK(ZlibCompress(d.data(), d.size(), lvl, z));
    CHECK(ZlibInflate(z.data(), z.size(), back) && back == d);
    CHECK(ZlibInflate(z.data(), z.size(), back, d.size(), true) && back == d);
    std::vector<uint8_t> exact(d.size());
    CHECK(ZlibUncompress(z.data(), z.size(), exact.data(), exact.size()) && exact == d);
    CHECK(!ZlibUncompress(z.data(), z.size(), exact.data(), exact.size() - 1));
  }
  CHECK(ZlibCompress(nullptr, 0, 6, z) && ZlibInflate(z.data(), z.size(), back) && back.empty());
  // adler32 faux : refusé par défaut (v0.2.0), accepté avec l'option sans contrôle (ancien comportement)
  CHECK(ZlibCompress(d.data(), d.size(), 6, z));
  std::vector<uint8_t> y = z;
  y.back() ^= 1;
  CHECK(!ZlibInflate(y.data(), y.size(), back) && back.empty());
  CHECK(ZlibInflate(y.data(), y.size(), back, 0, false) && back == d);
  CHECK(ZlibInflate(z.data(), z.size(), back, 0, false) && back == d);
  // données après la fin du flux : ignorées
  y = z;
  y.insert(y.end(), {'f', 'i', 'n'});
  CHECK(ZlibInflate(y.data(), y.size(), back, 0, true) && back == d);
  // en-têtes refusés : méthode, somme de l'en-tête, dictionnaire, trop court
  for (int k = 0; k < 3; ++k) {
    y = z;
    if (k == 0) y[0] = 0x79;
    if (k == 1) y[1] ^= 1;
    if (k == 2) y[1] |= 0x20;
    CHECK(!ZlibInflate(y.data(), y.size(), back));
  }
  CHECK(!ZlibInflate(z.data(), 5, back));
  // flux tronqué : refusé, jamais complété par des zéros
  for (size_t cut : {z.size() / 3, z.size() / 2, z.size() - 5}) {
    CHECK(!ZlibInflate(z.data(), cut, back));
    CHECK(!ZlibInflate(z.data(), cut, back, 0, false));
  }
  // table de Huffman dégénérée : tinfl produirait sans fin ; refusée au plafond (1032 octets par octet)
  const uint8_t bomb[] = {0x48, 0x0d, 0x8d, 0x01, 0x00, 0x00, 0xff, 0xff, 0x00, 0x00, 0x00, 0x01};
  CHECK(!ZlibInflate(bomb, sizeof bomb, back) && back.empty());
  CHECK(!ZlibInflate(bomb, sizeof bomb, back, 0, false) && back.empty());
  // deflate brut et CRC-32
  std::vector<uint8_t> raw(z.begin() + 2, z.end() - 4);
  CHECK(RawInflate(raw.data(), raw.size(), back) && back == d);
  CHECK(Crc32(0, "123456789", 9) == 0xCBF43926u);
  CHECK(Crc32(Crc32(0, "1234", 4), "56789", 5) == 0xCBF43926u);
  std::printf("zlib : OK\n");
  return 0;
}

std::map<std::string, std::pair<uint64_t, std::string>> Expected(const fs::path& dir) {
  std::map<std::string, std::pair<uint64_t, std::string>> m;
  std::ifstream f(dir / "attendu.txt", std::ios::binary);
  std::string line;
  while (std::getline(f, line)) {  // « nom taille sha256 », le nom peut contenir des espaces
    const size_t b = line.rfind(' '), a = line.rfind(' ', b - 1);
    if (a == std::string::npos || b == std::string::npos) continue;
    m[line.substr(0, a)] = {std::stoull(line.substr(a + 1, b - a - 1)), line.substr(b + 1)};
  }
  return m;
}

int TestArchive(const fs::path& dir) {
  const fs::path data = P(BATHYCORE_TEST_DATA) / "archives";
  const auto expect = Expected(data);
  CHECK(expect.size() == 5);
  const fs::path in = dir / P(u8"Archives été");
  std::error_code ec;
  fs::create_directories(in, ec);
  CHECK(!ec);
  int n = 0;
  for (const char* name : {"simule_deflate.zip", "simule_stocke.zip", "simule_lzma2.7z", "simule_lzma_bcj.7z",
                           "simule_copie.7z", "simule_delta.7z"}) {
    const bool zip = std::strstr(name, ".zip") != nullptr;
    const fs::path a = in / P(std::string(u8"archive é ") + name);
    fs::copy_file(data / name, a, fs::copy_options::overwrite_existing, ec);
    CHECK(!ec);
    CHECK(DetectArchive(U8(a)) == (zip ? ArchiveKind::Zip : ArchiveKind::SevenZip));
    std::vector<ArchiveEntry> list;
    std::string err;
    CHECK(ListArchive(U8(a), list, err));
    size_t files = 0;
    for (const auto& e : list) {
      if (e.dir) continue;
      ++files;
      CHECK(expect.count(e.name) && expect.at(e.name).first == e.size);
    }
    CHECK(files == expect.size());
    // extraction complète, chemin de sortie accentué
    const fs::path out = dir / P(std::string(u8"sortie é/") + name);
    std::vector<std::string> written;
    CHECK(ExtractArchive(U8(a), U8(out), nullptr, false, written, err));
    CHECK(written.size() == expect.size());
    for (const auto& kv : expect) CHECK(Sha256::OfFile(U8(out / P(kv.first))) == kv.second.second);
    // sans sous-dossiers, et filtre
    const fs::path flat = dir / P(std::string(u8"à plat/") + name);
    CHECK(ExtractArchive(U8(a), U8(flat), [](const std::string& s) { return s.find(".txt") != std::string::npos; },
                         true, written, err));
    CHECK(written.size() == 4);
    CHECK(Sha256::OfFile(U8(flat / P(u8"données été.txt"))) == expect.at(u8"sous/dossier/données été.txt").second);
    CHECK(!fs::exists(flat / "grille.bin"));
    ++n;
  }
  // noms dangereux : jamais écrits hors de la destination
  {
    std::vector<ArchiveEntry> list;
    std::vector<std::string> written;
    std::string err;
    const fs::path out = dir / "danger" / "dest";
    CHECK(ListArchive(U8(data / "simule_noms_dangereux.zip"), list, err));
    for (const auto& e : list) CHECK(e.name.find("..") == std::string::npos && e.name.find(':') == std::string::npos);
    CHECK(ExtractArchive(U8(data / "simule_noms_dangereux.zip"), U8(out), nullptr, false, written, err));
    CHECK(!fs::exists(dir / "danger" / "dehors.txt") && !fs::exists(dir / "dehors.txt"));
    for (const auto& w : written) CHECK(U8(P(w)).rfind(U8(out), 0) == 0);
  }
  CHECK(SafeEntryName("a/./b//c.txt") == "a/b/c.txt" && SafeEntryName("a\\b") == "a/b");
  CHECK(SafeEntryName("../x").empty() && SafeEntryName("C:/x").empty() && SafeEntryName("a\nb").empty());
  // archive tronquée : erreur, aucun fichier laissé à moitié écrit
  {
    std::ifstream f(data / "simule_lzma2.7z", std::ios::binary);
    std::vector<char> b((std::istreambuf_iterator<char>(f)), {});
    for (const char* name : {"tronque.7z", "tronque.zip"}) {
      if (std::strstr(name, ".zip")) {
        std::ifstream g(data / "simule_deflate.zip", std::ios::binary);
        b.assign(std::istreambuf_iterator<char>(g), {});
        // corrompt les données de la première entrée compressée, garde le répertoire central
        for (size_t i = 200; i < 260 && i < b.size(); ++i) b[i] = static_cast<char>(b[i] ^ 0x5A);
      } else {
        b.resize(b.size() / 2);
      }
      const fs::path t = in / name;
      std::ofstream(t, std::ios::binary).write(b.data(), static_cast<std::streamsize>(b.size()));
      std::vector<std::string> written;
      std::string err;
      const fs::path out = dir / "abime" / name;
      CHECK(!ExtractArchive(U8(t), U8(out), nullptr, false, written, err) && !err.empty());
      for (const auto& w : written) CHECK(fs::exists(P(w)));  // seuls les fichiers complets restent
      size_t left = 0;
      if (fs::exists(out))
        for (const auto& e : fs::recursive_directory_iterator(out)) left += e.is_regular_file() ? 1 : 0;
      CHECK(left == written.size());
    }
  }
  // CRC-32 des entrées zip : entrée stockée abîmée (taille juste) refusée par défaut, lue avec l'option sans contrôle
  {
    std::ifstream g(data / "simule_stocke.zip", std::ios::binary);
    std::vector<char> b((std::istreambuf_iterator<char>(g)), {});
    const std::string key = "grille.bin";
    auto at = std::search(b.begin(), b.end(), key.begin(), key.end());  // nom dans l'entête locale
    CHECK(at != b.end());
    const size_t data0 = static_cast<size_t>(at - b.begin()) + key.size();  // pas de champ extra
    b[data0 + 100] = static_cast<char>(b[data0 + 100] ^ 0x01);
    const fs::path t = in / P(u8"crc faux é.zip");
    std::ofstream(t, std::ios::binary).write(b.data(), static_cast<std::streamsize>(b.size()));
    std::vector<std::string> written;
    std::string err;
    const auto onlyGrid = [](const std::string& s) { return s == "grille.bin"; };
    const fs::path out = dir / "crc";
    CHECK(!ExtractArchive(U8(t), U8(out), onlyGrid, false, written, err) && written.empty());
    CHECK(err.find(u8"somme de contrôle") != std::string::npos);
    CHECK(!fs::exists(out / "grille.bin"));
    CHECK(ExtractArchive(U8(t), U8(out), onlyGrid, false, written, err, false) && written.size() == 1);
    CHECK(Sha256::OfFile(U8(out / "grille.bin")) != expect.at("grille.bin").second);
    CHECK(fs::file_size(out / "grille.bin") == expect.at("grille.bin").first);
  }
  // ni archive ni fichier
  {
    std::vector<ArchiveEntry> list;
    std::string err;
    CHECK(DetectArchive(U8(data / "attendu.txt")) == ArchiveKind::None);
    CHECK(!ListArchive(U8(data / "attendu.txt"), list, err) && err.find(".zip ou .7z") != std::string::npos);
    CHECK(!ListArchive(U8(dir / P(u8"absente é.zip")), list, err));
  }
  // traduction des messages
  {
    std::vector<ArchiveEntry> list;
    std::string err;
    const fs::path t = in / "illisible.zip";
    std::ofstream(t, std::ios::binary) << "PK\x03\x04 rien d'autre";
    CHECK(!ListArchive(U8(t), list, err) && err == u8"Archive zip illisible");
    SetTranslator(FakeTr);
    CHECK(!ListArchive(U8(t), list, err) && err == "Unreadable zip archive");
    CHECK(std::string(Tr("Sans traduction")) == "Sans traduction");
    SetTranslator(nullptr);
    CHECK(std::string(Tr("Archive zip illisible")) == u8"Archive zip illisible");
  }
  std::printf("archives (%d, chemins accentués) : OK\n", n);
  return 0;
}

// Écrit une archive zip ZIP64 de `count` entrées stockées de `entry` octets, puis « fin.txt »
void Le(std::vector<uint8_t>& b, uint64_t v, int n) {
  for (int i = 0; i < n; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}

int TestBigZip(const fs::path& dir) {
  const auto t0 = std::chrono::steady_clock::now();
  const std::string f = U8(dir / P(u8"grosse archive é.zip"));
  constexpr uint32_t kBlock = 1u << 20;
  constexpr uint64_t kEntry = 1100ull * kBlock;  // 4 entrées de 1100 Mio : la 4e franchit 4 Gio
  constexpr int kCount = 4;
  const std::string last = u8"fin é.txt", lastText = u8"dernière entrée, après 4 Gio\n";
  std::vector<uint8_t> central;
  uint64_t pos = 0;
  std::vector<uint8_t> block(kBlock);
  {
    std::FILE* w = OpenUtf8(f, "wb");
    CHECK(w != nullptr);
    auto entry = [&](const std::string& name, uint64_t size, bool pattern, const std::string& text) -> bool {
      // CRC calculé d'avance : contenu reproductible
      uint32_t crc = 0;
      if (pattern) {
        for (uint64_t b = 0; b < size / kBlock; ++b) {
          std::memset(block.data(), 0x5A, kBlock);
          const uint64_t id = b;
          std::memcpy(block.data(), &id, sizeof id);
          crc = Crc32(crc, block.data(), kBlock);
        }
      } else {
        crc = Crc32(0, text.data(), text.size());
      }
      std::vector<uint8_t> h;
      Le(h, 0x04034b50, 4); Le(h, 45, 2); Le(h, 0x0800, 2); Le(h, 0, 2); Le(h, 0, 4); Le(h, crc, 4);
      Le(h, 0xFFFFFFFFu, 4); Le(h, 0xFFFFFFFFu, 4); Le(h, name.size(), 2); Le(h, 20, 2);
      h.insert(h.end(), name.begin(), name.end());
      Le(h, 1, 2); Le(h, 16, 2); Le(h, size, 8); Le(h, size, 8);
      if (std::fwrite(h.data(), 1, h.size(), w) != h.size()) return false;
      const uint64_t local = pos;
      pos += h.size();
      if (pattern) {
        for (uint64_t b = 0; b < size / kBlock; ++b) {
          std::memset(block.data(), 0x5A, kBlock);
          const uint64_t id = b;
          std::memcpy(block.data(), &id, sizeof id);
          if (std::fwrite(block.data(), 1, kBlock, w) != kBlock) return false;
        }
      } else if (std::fwrite(text.data(), 1, text.size(), w) != text.size()) {
        return false;
      }
      pos += size;
      Le(central, 0x02014b50, 4); Le(central, 45, 2); Le(central, 45, 2); Le(central, 0x0800, 2); Le(central, 0, 2);
      Le(central, 0, 4); Le(central, crc, 4); Le(central, 0xFFFFFFFFu, 4); Le(central, 0xFFFFFFFFu, 4);
      Le(central, name.size(), 2); Le(central, 28, 2); Le(central, 0, 2); Le(central, 0, 2); Le(central, 0, 2);
      Le(central, 0, 4); Le(central, 0xFFFFFFFFu, 4);
      central.insert(central.end(), name.begin(), name.end());
      Le(central, 1, 2); Le(central, 24, 2); Le(central, size, 8); Le(central, size, 8); Le(central, local, 8);
      return true;
    };
    for (int i = 0; i < kCount; ++i) CHECK(entry("bloc" + std::to_string(i) + ".bin", kEntry, true, ""));
    CHECK(entry(last, lastText.size(), false, lastText));
    const uint64_t cd = pos;
    std::vector<uint8_t> e = central;
    const uint64_t eocd64 = cd + central.size();
    Le(e, 0x06064b50, 4); Le(e, 44, 8); Le(e, 45, 2); Le(e, 45, 2); Le(e, 0, 4); Le(e, 0, 4);
    Le(e, kCount + 1, 8); Le(e, kCount + 1, 8); Le(e, central.size(), 8); Le(e, cd, 8);
    Le(e, 0x07064b50, 4); Le(e, 0, 4); Le(e, eocd64, 8); Le(e, 1, 4);
    Le(e, 0x06054b50, 4); Le(e, 0, 2); Le(e, 0, 2); Le(e, 0xFFFF, 2); Le(e, 0xFFFF, 2);
    Le(e, 0xFFFFFFFFu, 4); Le(e, 0xFFFFFFFFu, 4); Le(e, 0, 2);
    CHECK(std::fwrite(e.data(), 1, e.size(), w) == e.size());
    CHECK(std::fclose(w) == 0);
  }
  std::vector<ArchiveEntry> list;
  std::string err;
  CHECK(ListArchive(f, list, err));
  CHECK(list.size() == kCount + 1 && list[3].size == kEntry && list[4].name == last);
  // entrée qui commence après 4 Gio, et entrée qui franchit 4 Gio
  std::vector<std::string> written;
  const fs::path out = dir / P(u8"sortie grosse é");
  CHECK(ExtractArchive(f, U8(out), [&](const std::string& n) { return n == last || n == "bloc3.bin"; }, false,
                       written, err));
  CHECK(written.size() == 2);
  {
    std::FILE* r = OpenUtf8(U8(out / P(last)), "rb");
    CHECK(r != nullptr);
    char buf[64] = {};
    const size_t n = std::fread(buf, 1, sizeof buf, r);
    std::fclose(r);
    CHECK(std::string(buf, n) == lastText);
  }
  {
    std::FILE* r = OpenUtf8(U8(out / "bloc3.bin"), "rb");
    CHECK(r != nullptr);
    CHECK(Seek64(r, 0, SEEK_END) == 0 && Tell64(r) == static_cast<int64_t>(kEntry));
    for (uint64_t b : {0ull, 549ull, 1099ull}) {
      uint64_t got = 0;
      CHECK(Seek64(r, static_cast<int64_t>(b * kBlock), SEEK_SET) == 0 && std::fread(&got, 1, 8, r) == 8 && got == b);
    }
    std::fclose(r);
  }
  fs::remove(P(f), ec_ignore());
  fs::remove_all(out, ec_ignore());
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::printf("archive zip > 4 Gio (ZIP64) : OK (%.0f s)\n", s);
  return 0;
}

// 7z : nombre à longueur variable (format 7z, « NUMBER »)
void Num7z(std::vector<uint8_t>& b, uint64_t v) {
  uint8_t first = 0, mask = 0x80;
  int i = 0;
  for (; i < 8; ++i) {
    if (v < (uint64_t(1) << (7 * (i + 1)))) {
      first = static_cast<uint8_t>(first | (v >> (8 * i)));
      break;
    }
    first = static_cast<uint8_t>(first | mask);
    mask = static_cast<uint8_t>(mask >> 1);
  }
  b.push_back(first);
  for (; i > 0; --i) {
    b.push_back(static_cast<uint8_t>(v));
    v >>= 8;
  }
}

// UTF-8 (plan de base) -> UTF-16LE terminé par 0
void Utf16(std::vector<uint8_t>& b, const std::string& s) {
  for (size_t i = 0; i < s.size();) {
    unsigned c = static_cast<unsigned char>(s[i]);
    if (c >= 0xE0) {
      c = ((c & 15u) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 63u) << 6) | (static_cast<unsigned char>(s[i + 2]) & 63u);
      i += 3;
    } else if (c >= 0xC0) {
      c = ((c & 31u) << 6) | (static_cast<unsigned char>(s[i + 1]) & 63u);
      i += 2;
    } else {
      ++i;
    }
    Le(b, c, 2);
  }
  Le(b, 0, 2);
}

// Écrit une archive 7z de plus de 4 Gio (méthode « copie », un bloc par fichier) et relit l'entrée placée
// après 4 Gio : en-tête de l'archive à plus de 4 Gio, flux ISeekInStream sur FileOpen.
int TestBig7z(const fs::path& dir) {
  const auto t0 = std::chrono::steady_clock::now();
  const std::string f = U8(dir / P(u8"grosse archive é.7z"));
  constexpr uint32_t kBlock = 1u << 20;
  constexpr uint64_t kEntry = 1100ull * kBlock;
  constexpr int kCount = 4;
  const std::string last = u8"fin é.txt", lastText = u8"dernière entrée 7z, après 4 Gio\n";
  std::vector<std::string> names;
  std::vector<uint64_t> sizes;
  std::vector<uint32_t> crcs;
  std::vector<uint8_t> block(kBlock);
  {
    std::FILE* w = OpenUtf8(f, "wb");
    CHECK(w != nullptr);
    std::vector<uint8_t> sig(32, 0);
    CHECK(std::fwrite(sig.data(), 1, sig.size(), w) == sig.size());
    uint64_t packed = 0;
    for (int i = 0; i < kCount; ++i) {
      uint32_t crc = 0;
      for (uint64_t b = 0; b < kEntry / kBlock; ++b) {
        std::memset(block.data(), 0xA5, kBlock);
        const uint64_t id = (static_cast<uint64_t>(i) << 32) | b;
        std::memcpy(block.data(), &id, sizeof id);
        crc = Crc32(crc, block.data(), kBlock);
        CHECK(std::fwrite(block.data(), 1, kBlock, w) == kBlock);
      }
      names.push_back("bloc" + std::to_string(i) + ".bin");
      sizes.push_back(kEntry);
      crcs.push_back(crc);
      packed += kEntry;
    }
    CHECK(std::fwrite(lastText.data(), 1, lastText.size(), w) == lastText.size());
    names.push_back(last);
    sizes.push_back(lastText.size());
    crcs.push_back(Crc32(0, lastText.data(), lastText.size()));
    packed += lastText.size();
    CHECK(packed > (4ull << 30));
    // entête : flux compactés, un dossier « copie » par fichier, CRC, noms
    const uint64_t n = names.size();
    std::vector<uint8_t> h = {0x01, 0x04, 0x06};
    Num7z(h, 0);
    Num7z(h, n);
    h.push_back(0x09);
    for (uint64_t v : sizes) Num7z(h, v);
    h.push_back(0x00);
    h.push_back(0x07);
    h.push_back(0x0B);
    Num7z(h, n);
    h.push_back(0x00);
    for (uint64_t k = 0; k < n; ++k) {
      Num7z(h, 1);       // un codeur
      h.push_back(0x01);  // identifiant d'un octet, codeur simple
      h.push_back(0x00);  // « copie »
    }
    h.push_back(0x0C);
    for (uint64_t v : sizes) Num7z(h, v);
    h.push_back(0x00);
    h.push_back(0x08);
    h.push_back(0x0A);
    h.push_back(0x01);
    for (uint32_t c : crcs) Le(h, c, 4);
    h.push_back(0x00);
    h.push_back(0x00);
    h.push_back(0x05);
    Num7z(h, n);
    std::vector<uint8_t> nm;
    for (const auto& s : names) Utf16(nm, s);
    h.push_back(0x11);
    Num7z(h, nm.size() + 1);
    h.push_back(0x00);
    h.insert(h.end(), nm.begin(), nm.end());
    h.push_back(0x00);
    h.push_back(0x00);
    CHECK(std::fwrite(h.data(), 1, h.size(), w) == h.size());
    // signature : position (relative à la fin de la signature), taille et CRC de l'entête
    std::vector<uint8_t> tail;
    Le(tail, packed, 8);
    Le(tail, h.size(), 8);
    Le(tail, Crc32(0, h.data(), h.size()), 4);
    sig = {'7', 'z', 0xBC, 0xAF, 0x27, 0x1C, 0, 4};
    Le(sig, Crc32(0, tail.data(), tail.size()), 4);
    sig.insert(sig.end(), tail.begin(), tail.end());
    CHECK(Seek64(w, 0, SEEK_SET) == 0);
    CHECK(std::fwrite(sig.data(), 1, sig.size(), w) == sig.size());
    CHECK(std::fclose(w) == 0);
  }
  CHECK(DetectArchive(f) == ArchiveKind::SevenZip);
  std::vector<ArchiveEntry> list;
  std::string err;
  CHECK(ListArchive(f, list, err));
  CHECK(list.size() == names.size());
  for (size_t i = 0; i < list.size(); ++i) CHECK(list[i].name == names[i] && list[i].size == sizes[i]);
  std::vector<std::string> written;
  const fs::path out = dir / P(u8"sortie 7z é");
  CHECK(ExtractArchive(f, U8(out), [&](const std::string& s) { return s == last; }, false, written, err));
  CHECK(written.size() == 1);
  {
    std::FILE* r = OpenUtf8(U8(out / P(last)), "rb");
    CHECK(r != nullptr);
    char buf[64] = {};
    const size_t got = std::fread(buf, 1, sizeof buf, r);
    std::fclose(r);
    CHECK(std::string(buf, got) == lastText);
  }
  fs::remove(P(f), ec_ignore());
  fs::remove_all(out, ec_ignore());
  const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::printf("archive 7z > 4 Gio : OK (%.0f s)\n", sec);
  return 0;
}

int TestBig(const fs::path& dir) {
  const auto t0 = std::chrono::steady_clock::now();
  const std::string f = U8(dir / "gros.bin");
  constexpr uint32_t kBlock = 1u << 20;
  constexpr uint32_t kBlocks = 4096 + 64;  // 4 Gio + 64 Mio
  {
    std::FILE* w = OpenUtf8(f, "wb");
    CHECK(w != nullptr);
    std::vector<unsigned char> buf(kBlock, 0x5A);
    for (uint32_t b = 0; b < kBlocks; ++b) {
      std::memcpy(buf.data(), &b, sizeof b);  // numéro du bloc en tête
      CHECK(std::fwrite(buf.data(), 1, buf.size(), w) == buf.size());
    }
    CHECK(Tell64(w) == static_cast<int64_t>(kBlocks) * kBlock);
    CHECK(std::fclose(w) == 0);
  }
  std::FILE* r = OpenUtf8(f, "rb");
  CHECK(r != nullptr);
  CHECK(Seek64(r, 0, SEEK_END) == 0);
  CHECK(Tell64(r) == static_cast<int64_t>(kBlocks) * kBlock);
  // repères : juste avant / après 2 Gio et 4 Gio, et le dernier bloc
  for (uint32_t b : {2047u, 2048u, 2049u, 4095u, 4096u, 4097u, kBlocks - 1}) {
    const int64_t off = static_cast<int64_t>(b) * kBlock;
    CHECK(Seek64(r, off, SEEK_SET) == 0);
    CHECK(Tell64(r) == off);
    uint32_t got = 0;
    CHECK(std::fread(&got, 1, sizeof got, r) == sizeof got);
    CHECK(got == b);
  }
  CHECK(Seek64(r, -4, SEEK_END) == 0);  // déplacement relatif à la fin
  CHECK(Tell64(r) == static_cast<int64_t>(kBlocks) * kBlock - 4);
  CHECK(Seek64(r, -static_cast<int64_t>(kBlock) * 2048, SEEK_CUR) == 0);  // recul de 2 Gio
  CHECK(Tell64(r) == static_cast<int64_t>(kBlocks - 2048) * kBlock - 4);
  CHECK(std::fclose(r) == 0);
  std::error_code ec;
  fs::remove(P(f), ec);
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::printf("fichier > 4 Gio (%u Mio) : OK (%.0f s)\n", kBlocks, s);
  return 0;
}

// Heures UTC et nom des exports simulés (T19h)
int TestTime() {
  CHECK(IsoUtc(0) == "1970-01-01T00:00:00.000000Z" && IsoUtc(1798020000000250LL) == "2026-12-23T10:00:00.000250Z");
  CHECK(IsoUtc(1798020000123999LL, 3) == "2026-12-23T10:00:00.123Z" && IsoUtc(1798020000999999LL, 0) == "2026-12-23T10:00:00Z");
  CHECK(IsoUtc(-1) == "1969-12-31T23:59:59.999999Z" && IsoUtc(1709164800000000LL, 0) == "2024-02-29T00:00:00Z");
  CHECK(CompactUtc(1798020000000250LL) == "20261223T100000");
  int64_t t = 0;
  CHECK(ParseIsoUtc("2026-12-23T10:00:00.00025Z", t) && t == 1798020000000250LL);
  CHECK(ParseIsoUtc("2026-12-23T10:00", t) && t == 1798020000000000LL);
  for (const char* x : {"", "hier", "2026-02-30T10:00", "2026-13-01T10:00", "2026-12-23T24:01", "2026-12-23T10:00:00+01:00", "2026-12-23T10:00Zz"})
    CHECK(!ParseIsoUtc(x, t));
  CHECK(SimulationName("a/b.csv") == "a/b_SIMULATION.csv" && SimulationName("a/b_SIMULATION.csv") == "a/b_SIMULATION.csv");
  std::printf("heures UTC, nom des exports simulés : OK\n");
  return 0;
}

int Run(const std::vector<std::string>& args) {
  fs::path dir = fs::current_path() / "bc_test_util";
  bool big = false;
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--gros") big = true;
    else if (args[i] == "--dir" && i + 1 < args.size()) dir = P(args[++i]);
    else {
      std::printf("usage : test_util [--dir <dossier>] [--gros]\n");
      return 2;
    }
  }
  {  // std::mutex avec la msvcp140.dll d'OpenCPN (_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR, D10)
    std::mutex m;
    std::lock_guard<std::mutex> lock(m);
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  CHECK(!ec);
  int fail = TestAccents(dir);
  if (!fail) fail = TestNumber();
  if (!fail) fail = TestTime();
  if (!fail) fail = TestJson();
  if (!fail) fail = TestJsonWriter();
  if (!fail) fail = TestUuid();
  if (!fail) fail = TestSha(dir);
  if (!fail) fail = TestZlib();
  if (!fail) fail = TestArchive(dir);
  if (!fail && big) fail = TestBig(dir);
  if (!fail && big) fail = TestBigZip(dir);
  if (!fail && big) fail = TestBig7z(dir);
  if (fail) {
    std::printf("ÉCHEC : fichiers gardés dans %s\n", U8(dir).c_str());
    return 1;
  }
  fs::remove_all(dir, ec);
  std::printf("tous les essais util réussis%s\n", big ? " (fichier et archive > 4 Gio compris)" : "");
  return 0;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> a;
  for (int i = 0; i < argc; ++i) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string u(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &u[0], n, nullptr, nullptr);
    a.push_back(u);
  }
  return Run(a);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
