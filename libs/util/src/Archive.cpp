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

#include "bathycore/util/Archive.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <system_error>

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Text.h"
#include "miniz.h"

extern "C" {
#include "7z.h"
#include "7zAlloc.h"
#include "7zCrc.h"
}

namespace fs = std::filesystem;

namespace bathycore::util {

namespace {

std::string S(const char* fr) { return Tr(fr); }

// Chemin std::filesystem depuis l'UTF-8 ; false si le nom n'est pas de l'UTF-8 valide
bool U8Path(const std::string& u8, fs::path& p) {
  try {
    p = fs::u8path(u8);
    return true;
  } catch (...) {
    return false;
  }
}

uint16_t U16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
uint32_t U32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
         static_cast<uint32_t>(p[3]) << 24;
}
uint64_t U64(const uint8_t* p) { return static_cast<uint64_t>(U32(p)) | static_cast<uint64_t>(U32(p + 4)) << 32; }

// Archive ouverte par FileOpen ; positions 64 bits
class In {
 public:
  ~In() {
    if (f_) std::fclose(f_);
  }
  bool open(const std::string& path, std::string& err) {
    path_ = path;
    f_ = OpenUtf8(path, "rb");
    if (!f_) {
      err = S("Impossible d'ouvrir ") + path;
      return false;
    }
    if (Seek64(f_, 0, SEEK_END) != 0 || (size_ = Tell64(f_)) < 0 || Seek64(f_, 0, SEEK_SET) != 0) {
      err = S("Impossible de lire ") + path;
      return false;
    }
    return true;
  }
  int64_t size() const { return size_; }
  bool seek(uint64_t off) {
    return off <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) &&
           Seek64(f_, static_cast<int64_t>(off), SEEK_SET) == 0;
  }
  bool next(void* b, size_t n) { return n == 0 || std::fread(b, 1, n, f_) == n; }
  bool read(uint64_t off, void* b, size_t n) { return seek(off) && next(b, n); }
  std::FILE* file() { return f_; }
  const std::string& path() const { return path_; }

 private:
  std::FILE* f_ = nullptr;
  int64_t size_ = -1;
  std::string path_;
};

// Fichier extrait : dossier créé au besoin ; effacé si l'écriture n'a pas abouti
class Out {
 public:
  ~Out() { abandon(); }
  bool open(const std::string& path, std::string& err) {
    path_ = path;
    fs::path p;
    if (U8Path(path, p)) {
      std::error_code ec;
      fs::create_directories(p.parent_path(), ec);
    }
    f_ = OpenUtf8(path, "wb");
    if (!f_) {
      err = S("Impossible d'écrire ") + path;
      return false;
    }
    return true;
  }
  bool write(const void* d, size_t n, std::string& err) {
    if (n == 0 || std::fwrite(d, 1, n, f_) == n) return true;
    err = S("Impossible d'écrire ") + path_;
    return false;
  }
  bool close(std::string& err) {
    std::FILE* f = f_;
    f_ = nullptr;
    if (std::fclose(f) != 0) {
      remove();
      err = S("Impossible d'écrire ") + path_;
      return false;
    }
    return true;
  }
  void abandon() {
    if (!f_) return;
    std::fclose(f_);
    f_ = nullptr;
    remove();
  }

 private:
  void remove() {
    fs::path p;
    std::error_code ec;
    if (U8Path(path_, p)) fs::remove(p, ec);
  }
  std::FILE* f_ = nullptr;
  std::string path_;
};

std::string Utf16ToUtf8(const UInt16* s) {
  std::string o;
  for (size_t i = 0; s[i]; ++i) {
    unsigned c = s[i];
    if (c >= 0xD800 && c < 0xDC00 && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) {
      c = 0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00);
      ++i;
    }
    if (c < 0x80) {
      o += static_cast<char>(c);
    } else if (c < 0x800) {
      o += static_cast<char>(0xC0 | (c >> 6));
      o += static_cast<char>(0x80 | (c & 63));
    } else if (c < 0x10000) {
      o += static_cast<char>(0xE0 | (c >> 12));
      o += static_cast<char>(0x80 | ((c >> 6) & 63));
      o += static_cast<char>(0x80 | (c & 63));
    } else {
      o += static_cast<char>(0xF0 | (c >> 18));
      o += static_cast<char>(0x80 | ((c >> 12) & 63));
      o += static_cast<char>(0x80 | ((c >> 6) & 63));
      o += static_cast<char>(0x80 | (c & 63));
    }
  }
  return o;
}

// ---------------------------------------------------------------- zip
struct ZipItem {
  ArchiveEntry e;
  uint16_t method = 0;
  uint64_t csize = 0;
  uint64_t local = 0;  // position de l'entête locale
  uint32_t crc = 0;    // CRC-32 du répertoire central (toujours juste, même avec un descripteur de données)
};

constexpr uint32_t kMax32 = 0xFFFFFFFFu;

bool ZipDirectory(In& in, std::vector<ZipItem>& out, std::string& err) {
  const std::string bad = S("Archive zip illisible");
  const uint64_t size = static_cast<uint64_t>(in.size());
  if (size < 22) {
    err = bad;
    return false;
  }
  // fin du répertoire central, cherchée depuis la fin (commentaire < 64 Kio)
  const size_t tail = static_cast<size_t>(std::min<uint64_t>(size, 22 + 65535));
  std::vector<uint8_t> t(tail);
  if (!in.read(size - tail, t.data(), tail)) {
    err = S("Impossible de lire ") + in.path();
    return false;
  }
  size_t i = tail - 22 + 1;
  bool found = false;
  while (i-- > 0)
    if (U32(&t[i]) == 0x06054b50) {
      found = true;
      break;
    }
  if (!found) {
    err = bad;
    return false;
  }
  const uint64_t eocd = size - tail + i;
  uint64_t n = U16(&t[i + 10]), cdSize = U32(&t[i + 12]), cdOff = U32(&t[i + 16]);
  if (n == 0xFFFF || cdSize == kMax32 || cdOff == kMax32) {  // ZIP64 : localisateur juste avant
    uint8_t loc[20], rec[56];
    if (eocd < 20 || !in.read(eocd - 20, loc, 20) || U32(loc) != 0x07064b50) {
      err = bad;
      return false;
    }
    const uint64_t r = U64(loc + 8);
    if (r > size || size - r < 56 || !in.read(r, rec, 56) || U32(rec) != 0x06064b50) {
      err = bad;
      return false;
    }
    n = U64(rec + 32);
    cdSize = U64(rec + 40);
    cdOff = U64(rec + 48);
  }
  if (cdOff > size || cdSize > size - cdOff || cdSize > std::numeric_limits<size_t>::max() / 2) {
    err = bad;
    return false;
  }
  std::vector<uint8_t> z(static_cast<size_t>(cdSize));
  if (!in.read(cdOff, z.data(), z.size())) {
    err = S("Impossible de lire ") + in.path();
    return false;
  }
  size_t p = 0;
  for (uint64_t k = 0; k < n; ++k) {
    if (p + 46 > z.size() || U32(&z[p]) != 0x02014b50) {
      err = bad;
      return false;
    }
    ZipItem it;
    it.method = U16(&z[p + 10]);
    it.crc = U32(&z[p + 16]);
    it.csize = U32(&z[p + 20]);
    it.e.size = U32(&z[p + 24]);
    const uint16_t nl = U16(&z[p + 28]), xl = U16(&z[p + 30]), cl = U16(&z[p + 32]);
    it.local = U32(&z[p + 42]);
    if (p + 46 + nl + xl > z.size()) {
      err = bad;
      return false;
    }
    // champ ZIP64 (0x0001) : tailles et position qui valent 0xFFFFFFFF, dans cet ordre
    for (size_t x = p + 46 + nl, xe = x + xl; x + 4 <= xe;) {
      const uint16_t id = U16(&z[x]), len = U16(&z[x + 2]);
      if (x + 4 + len > xe) break;
      if (id == 1) {
        size_t q = x + 4;
        const size_t qe = q + len;
        auto take = [&](uint64_t& v) {
          if (v != kMax32) return true;
          if (q + 8 > qe) return false;
          v = U64(&z[q]);
          q += 8;
          return true;
        };
        if (!take(it.e.size) || !take(it.csize) || !take(it.local)) {
          err = bad;
          return false;
        }
      }
      x += 4 + len;
    }
    const std::string raw(reinterpret_cast<const char*>(&z[p + 46]), nl);
    it.e.dir = !raw.empty() && (raw.back() == '/' || raw.back() == '\\');
    it.e.name = SafeEntryName(raw);
    if (!it.e.name.empty()) out.push_back(it);
    p += 46 + nl + xl + cl;
  }
  return true;
}

bool ZipExtract(In& in, const ZipItem& it, Out& o, bool checkCrc, std::string& err) {
  const uint64_t size = static_cast<uint64_t>(in.size());
  uint8_t h[30];
  if (it.local > size || size - it.local < 30 || !in.read(it.local, h, 30) || U32(h) != 0x04034b50) {
    err = S("Archive zip illisible");
    return false;
  }
  const uint64_t d = it.local + 30 + U16(h + 26) + U16(h + 28);
  if (d > size || it.csize > size - d) {
    err = S("Archive zip tronquée");
    return false;
  }
  if (!in.seek(d)) {
    err = S("Impossible de lire ") + in.path();
    return false;
  }
  std::vector<uint8_t> buf(static_cast<size_t>(std::min<uint64_t>(it.csize, 1u << 20)));
  uint64_t left = it.csize;
  uint32_t crc = 0;
  auto crcOk = [&]() {
    if (!checkCrc || crc == it.crc) return true;
    err = S("Archive zip : somme de contrôle fausse (") + it.e.name + ")";
    return false;
  };
  if (it.method == 0) {  // stockée
    while (left) {
      const size_t k = static_cast<size_t>(std::min<uint64_t>(left, buf.size()));
      if (!in.next(buf.data(), k)) {
        err = S("Impossible de lire ") + in.path();
        return false;
      }
      if (checkCrc) crc = static_cast<uint32_t>(mz_crc32(crc, buf.data(), k));
      if (!o.write(buf.data(), k, err)) return false;
      left -= k;
    }
    return crcOk();
  }
  if (it.method != 8) {
    err = S("Archive zip : méthode de compression non prise en charge (") + it.e.name + ")";
    return false;
  }
  // deflate par morceaux : dictionnaire tournant de 32 Kio, écrit au fur et à mesure
  const std::string corrupt = S("Archive zip : données compressées illisibles (") + it.e.name + ")";
  tinfl_decompressor dec;
  tinfl_init(&dec);
  std::vector<uint8_t> dict(TINFL_LZ_DICT_SIZE);
  size_t inPos = 0, inAvail = 0, dictPos = 0;
  uint64_t total = 0;
  for (;;) {
    if (inPos == inAvail && left) {
      inAvail = static_cast<size_t>(std::min<uint64_t>(left, buf.size()));
      if (!in.next(buf.data(), inAvail)) {
        err = S("Impossible de lire ") + in.path();
        return false;
      }
      left -= inAvail;
      inPos = 0;
    }
    size_t inBytes = inAvail - inPos, outBytes = dict.size() - dictPos;
    const tinfl_status st =
        tinfl_decompress(&dec, buf.data() + inPos, &inBytes, dict.data(), dict.data() + dictPos, &outBytes,
                         left ? TINFL_FLAG_HAS_MORE_INPUT : 0);
    inPos += inBytes;
    if (outBytes) {
      total += outBytes;
      if (total > it.e.size) {
        err = corrupt;
        return false;
      }
      if (checkCrc) crc = static_cast<uint32_t>(mz_crc32(crc, dict.data() + dictPos, outBytes));
      if (!o.write(dict.data() + dictPos, outBytes, err)) return false;
      dictPos = (dictPos + outBytes) & (dict.size() - 1);
    }
    if (st == TINFL_STATUS_DONE) break;
    if (st < 0) {
      err = corrupt;
      return false;
    }
  }
  if (total != it.e.size) {
    err = corrupt;
    return false;
  }
  return crcOk();
}

// ---------------------------------------------------------------- 7z
struct FileSeek {
  ISeekInStream vt;  // premier membre : le pointeur vers vt est celui de l'objet
  std::FILE* f;
};

SRes FileReadFn(ISeekInStreamPtr p, void* buf, size_t* size) {
  FileSeek* m = (FileSeek*)(void*)p;
  if (*size == 0) return SZ_OK;
  *size = std::fread(buf, 1, *size, m->f);
  return std::ferror(m->f) ? SZ_ERROR_READ : SZ_OK;
}

SRes FileSeekFn(ISeekInStreamPtr p, Int64* pos, ESzSeek origin) {
  FileSeek* m = (FileSeek*)(void*)p;
  const int w = origin == SZ_SEEK_SET ? SEEK_SET : origin == SZ_SEEK_CUR ? SEEK_CUR : SEEK_END;
  if (Seek64(m->f, static_cast<int64_t>(*pos), w) != 0) return SZ_ERROR_READ;
  const int64_t t = Tell64(m->f);
  if (t < 0) return SZ_ERROR_READ;
  *pos = static_cast<Int64>(t);
  return SZ_OK;
}

const ISzAlloc kAlloc = {SzAlloc, SzFree};
const ISzAlloc kAllocTemp = {SzAllocTemp, SzFreeTemp};

class SevenZip {
 public:
  explicit SevenZip(std::FILE* f) {
    static const bool crc = (CrcGenerateTable(), true);
    (void)crc;
    file_.vt.Read = FileReadFn;
    file_.vt.Seek = FileSeekFn;
    file_.f = f;
    LookToRead2_CreateVTable(&look_, False);
    buf_.resize(1 << 16);
    look_.buf = buf_.data();
    look_.bufSize = buf_.size();
    look_.realStream = &file_.vt;
    LookToRead2_INIT(&look_)
    SzArEx_Init(&db_);
  }
  ~SevenZip() {
    if (out_) ISzAlloc_Free(&kAlloc, out_);
    SzArEx_Free(&db_, &kAlloc);
  }
  SevenZip(const SevenZip&) = delete;
  SevenZip& operator=(const SevenZip&) = delete;
  bool open(std::string& err) {
    const SRes r = SzArEx_Open(&db_, &look_.vt, &kAlloc, &kAllocTemp);
    if (r != SZ_OK) {
      err = Error(r);
      return false;
    }
    return true;
  }
  UInt32 count() const { return db_.NumFiles; }
  ArchiveEntry entry(UInt32 i) const {
    ArchiveEntry e;
    const size_t len = SzArEx_GetFileNameUtf16(&db_, i, nullptr);
    std::vector<UInt16> n(len + 1, 0);
    SzArEx_GetFileNameUtf16(&db_, i, n.data());
    e.name = SafeEntryName(Utf16ToUtf8(n.data()));
    e.dir = SzArEx_IsDir(&db_, i);
    e.size = e.dir ? 0 : SzArEx_GetFileSize(&db_, i);
    return e;
  }
  bool extract(UInt32 i, const uint8_t*& d, size_t& n, std::string& err) {
    size_t off = 0, sz = 0;
    const SRes r =
        SzArEx_Extract(&db_, &look_.vt, i, &block_, &out_, &outSize_, &off, &sz, &kAlloc, &kAllocTemp);
    if (r != SZ_OK) {
      err = Error(r);
      return false;
    }
    d = out_ + off;
    n = sz;
    return true;
  }
  static std::string Error(SRes r) {
    switch (r) {
      case SZ_ERROR_UNSUPPORTED: return S("Archive 7z : méthode de compression non prise en charge");
      case SZ_ERROR_MEM: return S("Archive 7z : mémoire insuffisante");
      case SZ_ERROR_CRC: return S("Archive 7z : somme de contrôle fausse (fichier abîmé)");
      default: return S("Archive 7z illisible") + " (" + std::to_string(r) + ")";
    }
  }

 private:
  FileSeek file_;
  CLookToRead2 look_;
  std::vector<Byte> buf_;
  CSzArEx db_;
  UInt32 block_ = 0xFFFFFFFF;
  Byte* out_ = nullptr;
  size_t outSize_ = 0;
};

std::string Target(const std::string& dest, const std::string& name, bool flatten) {
  std::string rel = name;
  if (flatten) {
    const size_t s = rel.find_last_of('/');
    if (s != std::string::npos) rel = rel.substr(s + 1);
  }
  fs::path d, r;
  if (!U8Path(dest, d) || !U8Path(rel, r)) return dest + "/" + rel;
  return (d / r).u8string();
}

bool NotArchive(ArchiveKind k, const std::string& path, std::string& err) {
  if (k != ArchiveKind::None) return false;
  err = S("Ce fichier n'est pas une archive .zip ou .7z : ") + path;
  return true;
}

}  // namespace

std::string SafeEntryName(const std::string& name) {
  std::string out, part;
  auto flush = [&]() -> bool {
    if (part.empty() || part == ".") {
      part.clear();
      return true;
    }
    if (part == ".." || part.find(':') != std::string::npos) return false;
    if (!out.empty()) out += '/';
    out += part;
    part.clear();
    return true;
  };
  for (char c : name) {
    if (c == '/' || c == '\\') {
      if (!flush()) return std::string();
    } else if (static_cast<unsigned char>(c) < 32) {
      return std::string();
    } else {
      part += c;
    }
  }
  if (!flush()) return std::string();
  return out;
}

ArchiveKind DetectArchive(const std::string& path) {
  std::FILE* f = OpenUtf8(path, "rb");
  if (!f) return ArchiveKind::None;
  uint8_t h[6] = {0};
  const size_t n = std::fread(h, 1, 6, f);
  std::fclose(f);
  if (n >= 4 && h[0] == 'P' && h[1] == 'K' && h[2] == 3 && h[3] == 4) return ArchiveKind::Zip;
  static const uint8_t k7z[6] = {'7', 'z', 0xBC, 0xAF, 0x27, 0x1C};
  if (n == 6 && std::memcmp(h, k7z, 6) == 0) return ArchiveKind::SevenZip;
  return ArchiveKind::None;
}

bool ListArchive(const std::string& path, std::vector<ArchiveEntry>& out, std::string& err) {
  out.clear();
  const ArchiveKind k = DetectArchive(path);
  if (NotArchive(k, path, err)) return false;
  In in;
  if (!in.open(path, err)) return false;
  if (k == ArchiveKind::Zip) {
    std::vector<ZipItem> items;
    if (!ZipDirectory(in, items, err)) return false;
    for (const auto& it : items) out.push_back(it.e);
    return true;
  }
  SevenZip z(in.file());
  if (!z.open(err)) return false;
  for (UInt32 i = 0; i < z.count(); ++i) {
    ArchiveEntry e = z.entry(i);
    if (!e.name.empty()) out.push_back(e);
  }
  return true;
}

bool ExtractArchive(const std::string& path, const std::string& destDir,
                    const std::function<bool(const std::string&)>& want, bool flatten,
                    std::vector<std::string>& written, std::string& err, bool checkCrc) {
  written.clear();
  const ArchiveKind k = DetectArchive(path);
  if (NotArchive(k, path, err)) return false;
  In in;
  if (!in.open(path, err)) return false;
  if (k == ArchiveKind::Zip) {
    std::vector<ZipItem> items;
    if (!ZipDirectory(in, items, err)) return false;
    for (const auto& it : items) {
      if (it.e.dir || (want && !want(it.e.name))) continue;
      const std::string t = Target(destDir, it.e.name, flatten);
      Out o;
      if (!o.open(t, err) || !ZipExtract(in, it, o, checkCrc, err) || !o.close(err)) return false;
      written.push_back(t);
    }
    return true;
  }
  SevenZip z(in.file());
  if (!z.open(err)) return false;
  for (UInt32 i = 0; i < z.count(); ++i) {
    const ArchiveEntry e = z.entry(i);
    if (e.name.empty() || e.dir || (want && !want(e.name))) continue;
    const uint8_t* p = nullptr;
    size_t n = 0;
    if (!z.extract(i, p, n, err)) return false;
    const std::string t = Target(destDir, e.name, flatten);
    Out o;
    if (!o.open(t, err) || !o.write(p, n, err) || !o.close(err)) return false;
    written.push_back(t);
  }
  return true;
}

}  // namespace bathycore::util
