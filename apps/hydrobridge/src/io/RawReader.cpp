// OpenBathy - HydroBridge : lecteur du brut MCAP (C1)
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

#include "io/RawReader.h"

#include "bathycore/util/Zlib.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <system_error>

namespace hb::io {

namespace {

constexpr uint64_t kMagicSize = 8;
constexpr uint64_t kFooterRecord = 1 + 8 + 8 + 8 + 4;  // opcode, longueur, summary_start, summary_offset_start, crc

uint64_t Le64(const std::byte* p) {
  uint64_t v = 0;
  for (int i = 7; i >= 0; --i) v = (v << 8) | static_cast<uint8_t>(p[i]);
  return v;
}

uint32_t Le32(const std::byte* p) {
  uint32_t v = 0;
  for (int i = 3; i >= 0; --i) v = (v << 8) | static_cast<uint8_t>(p[i]);
  return v;
}

// Vue d'un fichier limitée à ses `size` premiers octets (fichier relu sans son résumé)
class Limited final : public mcap::IReadable {
 public:
  Limited(mcap::IReadable& in, uint64_t size) : in_(in), size_(size) {}
  uint64_t size() const override { return size_; }
  uint64_t read(std::byte** output, uint64_t offset, uint64_t size) override {
    if (offset >= size_) return 0;
    if (size > size_ - offset) size = size_ - offset;
    return in_.read(output, offset, size);
  }

 private:
  mcap::IReadable& in_;
  uint64_t size_;
};

uint32_t Crc(uint32_t crc, const std::byte* p, uint64_t n) {
  while (n > 0) {
    const size_t part = static_cast<size_t>(n < (1ull << 30) ? n : (1ull << 30));
    crc = bathycore::util::Crc32(crc, p, part);
    p += part;
    n -= part;
  }
  return crc;
}

}  // namespace

RawReader::RawReader() = default;
RawReader::~RawReader() { close(); }

bool RawReader::fail(const std::string& e) {
  err_ = path_.empty() ? e : path_ + " : " + e;
  return false;
}

void RawReader::close() {
  if (open_) r_.close();
  limited_.reset();
  file_.close();
  open_ = complete_ = false;
  session_.clear();
  channels_.clear();
  problems_ = 0;
}

// Somme de contrôle du résumé (de summary_start au champ summary_crc du pied exclu). `bad` : résumé présent et
// faux ; false seulement si le fichier ne peut pas être lu.
bool RawReader::checkSummaryCrc(bool& bad) {
  bad = false;
  const uint64_t size = file_.size();
  if (size < kMagicSize * 2 + kFooterRecord) return true;
  std::byte* p = nullptr;
  const uint64_t foot = size - kMagicSize - kFooterRecord;
  if (file_.read(&p, foot, kFooterRecord) != kFooterRecord) return false;
  if (static_cast<uint8_t>(p[0]) != static_cast<uint8_t>(mcap::OpCode::Footer) || Le64(p + 1) != 20)
    return true;  // pas de pied : balayage
  const uint64_t summaryStart = Le64(p + 9);
  const uint32_t want = Le32(p + 25);
  if (summaryStart == 0 || want == 0 || summaryStart > foot) return true;
  uint32_t crc = 0;
  const uint64_t end = size - kMagicSize - 4;
  for (uint64_t off = summaryStart; off < end;) {
    const uint64_t n = std::min<uint64_t>(end - off, 1u << 20);
    if (file_.read(&p, off, n) != n) return false;
    crc = Crc(crc, p, n);
    off += n;
  }
  bad = crc != want;
  return true;
}

bool RawReader::checkChunks() {
  mcap::IReadable& src = limited_ ? *limited_ : static_cast<mcap::IReadable&>(file_);
  for (const auto& ci : r_.chunkIndexes()) {
    mcap::RecordReader rr(src, ci.chunkStartOffset, ci.chunkStartOffset + ci.chunkLength);
    const auto rec = rr.next();
    if (!rec || rec->opcode != mcap::OpCode::Chunk)
      return fail("bloc illisible à la position " + std::to_string(ci.chunkStartOffset));
    mcap::Chunk chunk;
    if (!mcap::McapReader::ParseChunk(*rec, &chunk).ok())
      return fail("bloc illisible à la position " + std::to_string(ci.chunkStartOffset));
    if (!chunk.compression.empty())
      return fail("bloc compressé (" + chunk.compression + ") : le brut v0 n'est jamais compressé");
    if (chunk.uncompressedCrc != 0 && Crc(0, chunk.records, chunk.uncompressedSize) != chunk.uncompressedCrc)
      return fail("somme de contrôle fausse dans le bloc à la position " + std::to_string(ci.chunkStartOffset));
  }
  return true;
}

bool RawReader::open(const std::string& path, bool checkCrc) {
  close();
  path_ = path;
  err_.clear();
  if (!file_.open(path)) return fail("ouverture impossible");
  bool badSummary = false;
  if (checkCrc && !checkSummaryCrc(badSummary)) return fail("lecture impossible");
  mcap::IReadable* src = &file_;
  if (badSummary) {
    // résumé abîmé : relu par balayage, comme un fichier sans pied
    ++problems_;
    std::byte* p = nullptr;
    file_.read(&p, file_.size() - kMagicSize - kFooterRecord + 9, 8);
    limited_ = std::make_unique<Limited>(file_, Le64(p));
    src = limited_.get();
  }
  const auto st = r_.open(*src);
  if (!st.ok()) return fail("pas un fichier MCAP lisible : " + st.message);
  open_ = true;
  (void)r_.readSummary(mcap::ReadSummaryMethod::AllowFallbackScan, [&](const mcap::Status&) { ++problems_; });
  complete_ = !badSummary && r_.footer().has_value();
  if (!r_.header()) return fail("entête MCAP absente");
  profile_ = r_.header()->profile;
  library_ = r_.header()->library;
  if (profile_ != "hydrobridge") return fail("profil « " + profile_ + " » : pas un brut HydroBridge");

  // métadonnée « session »
  const auto range = r_.metadataIndexes().equal_range("session");
  for (auto it = range.first; it != range.second; ++it) {
    mcap::RecordReader rr(*src, it->second.offset, it->second.offset + it->second.length);
    const auto rec = rr.next();
    mcap::Metadata m;
    if (!rec || !mcap::McapReader::ParseMetadata(*rec, &m).ok()) return fail("métadonnée « session » illisible");
    session_ = std::map<std::string, std::string>(m.metadata.begin(), m.metadata.end());
  }
  if (session_.empty()) return fail("métadonnée « session » absente");

  for (const auto& kv : r_.channels()) {
    RawChannelInfo c;
    c.id = kv.second->id;
    c.topic = kv.second->topic;
    c.encoding = kv.second->messageEncoding;
    c.metadata = std::map<std::string, std::string>(kv.second->metadata.begin(), kv.second->metadata.end());
    channels_.push_back(c);
  }
  std::sort(channels_.begin(), channels_.end(),
            [](const RawChannelInfo& a, const RawChannelInfo& b) { return a.id < b.id; });

  if (checkCrc && !checkChunks()) return false;
  return true;
}

std::string RawReader::sessionId() const {
  const auto it = session_.find("session");
  return it == session_.end() ? std::string() : it->second;
}

uint32_t RawReader::fileIndex() const {
  const auto it = session_.find("file_index");
  if (it == session_.end()) return 0;
  uint32_t v = 0;
  for (const char c : it->second) {
    if (c < '0' || c > '9' || v > 100000000u) return 0;
    v = v * 10 + static_cast<uint32_t>(c - '0');
  }
  return v;
}

bool RawReader::simulated() const {
  const auto it = session_.find("simulated");
  return it != session_.end() && it->second == "true";
}

const RawChannelInfo* RawReader::channel(const std::string& topic) const {
  for (const auto& c : channels_)
    if (c.topic == topic) return &c;
  return nullptr;
}

bool RawReader::attachments(const std::string& name, std::vector<std::string>& out) {
  out.clear();
  if (!open_) return fail("fichier non ouvert");
  mcap::IReadable& src = limited_ ? *limited_ : static_cast<mcap::IReadable&>(file_);
  std::vector<mcap::AttachmentIndex> idx;
  const auto range = r_.attachmentIndexes().equal_range(name);
  for (auto it = range.first; it != range.second; ++it) idx.push_back(it->second);
  std::sort(idx.begin(), idx.end(),
            [](const mcap::AttachmentIndex& a, const mcap::AttachmentIndex& b) { return a.offset < b.offset; });
  for (const auto& ai : idx) {
    mcap::RecordReader rr(src, ai.offset, ai.offset + ai.length);
    const auto rec = rr.next();
    mcap::Attachment a;
    if (!rec || !mcap::McapReader::ParseAttachment(*rec, &a).ok() || rec->dataSize < 4)
      return fail("pièce jointe « " + name + " » illisible");
    if (a.crc != 0 && Crc(0, rec->data, rec->dataSize - 4) != a.crc)
      return fail("somme de contrôle fausse dans la pièce jointe « " + name + " »");
    out.emplace_back(reinterpret_cast<const char*>(a.data), static_cast<size_t>(a.dataSize));
  }
  return true;
}

bool RawReader::forEach(const std::function<bool(const RawMessage&)>& f, RawOrder order,
                        const std::string& topic) {
  if (!open_) return fail("fichier non ouvert");
  std::map<uint16_t, const RawChannelInfo*> byId;
  for (const auto& c : channels_) byId[c.id] = &c;
  mcap::ReadMessageOptions opt;
  // Fichier sans résumé (arrêt brutal) : la bibliothèque refuse l'ordre du temps, car son balayage ne retrouve pas les
  // index de messages. Lu dans l'ordre du fichier, qui est le même : l'enregistreur date et écrit sous un seul verrou,
  // avec une horloge monotone.
  opt.readOrder = order == RawOrder::LogTime && complete_ ? mcap::ReadMessageOptions::ReadOrder::LogTimeOrder
                                                          : mcap::ReadMessageOptions::ReadOrder::FileOrder;
  if (!topic.empty()) opt.topicFilter = [topic](std::string_view t) { return t == topic; };
  uint64_t found = 0;
  std::string first;
  const auto onProblem = [&](const mcap::Status& s) {
    if (!found++) first = s.message;
  };
  const uint32_t index = fileIndex();
  for (const auto& mv : r_.readMessages(onProblem, opt)) {
    RawMessage m;
    const auto it = byId.find(mv.message.channelId);
    m.channel = it == byId.end() ? nullptr : it->second;
    if (!m.channel) {
      if (!found++) first = "message d'un canal inconnu";
      continue;
    }
    m.logTime = mv.message.logTime;
    m.publishTime = mv.message.publishTime;
    m.sequence = mv.message.sequence;
    m.data = mv.message.data;
    m.size = mv.message.dataSize;
    m.fileIndex = index;
    if (!f(m)) break;
  }
  problems_ += found;
  if (found && complete_) return fail("anomalie à la lecture : " + first);
  return true;
}

// ---- suite de fichiers

std::vector<std::string> RawSessionReader::FindFiles(const std::string& dir, const std::string& sessionId) {
  namespace fs = std::filesystem;
  std::vector<std::string> out;
  const std::string key = "_" + sessionId.substr(0, 8) + "_";
  const std::string ext = ".hbr.mcap";
  std::error_code ec;
  for (fs::directory_iterator it(fs::u8path(dir), ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->is_regular_file(ec)) continue;
    const std::string n = it->path().filename().u8string();
    if (n.size() > ext.size() && n.compare(n.size() - ext.size(), ext.size(), ext) == 0 &&
        n.find(key) != std::string::npos)
      out.push_back(it->path().u8string());
  }
  std::sort(out.begin(), out.end());
  return out;
}

bool RawSessionReader::open(const std::vector<std::string>& paths, bool checkCrc) {
  files_.clear();
  err_.clear();
  if (paths.empty()) {
    err_ = "aucun fichier";
    return false;
  }
  for (const auto& p : paths) {
    auto r = std::make_unique<RawReader>();
    if (!r->open(p, checkCrc)) {
      err_ = r->error();
      files_.clear();
      return false;
    }
    files_.push_back(std::move(r));
  }
  std::sort(files_.begin(), files_.end(), [](const std::unique_ptr<RawReader>& a, const std::unique_ptr<RawReader>& b) {
    return a->fileIndex() < b->fileIndex();
  });
  const std::string s = files_[0]->sessionId();
  for (size_t i = 0; i < files_.size(); ++i) {
    const RawReader& r = *files_[i];
    if (r.sessionId() != s) {
      err_ = r.path() + " : autre session (" + r.sessionId() + " au lieu de " + s + ")";
      files_.clear();
      return false;
    }
    if (r.fileIndex() == 0 || (i > 0 && r.fileIndex() != files_[i - 1]->fileIndex() + 1)) {
      err_ = r.path() + " : n° de fichier " + std::to_string(r.fileIndex()) + " inattendu (fichier manquant ou en double)";
      files_.clear();
      return false;
    }
  }
  return true;
}

bool RawSessionReader::forEach(const std::function<bool(const RawMessage&)>& f, RawOrder order,
                               const std::string& topic) {
  bool stop = false;
  for (auto& r : files_) {
    const bool ok = r->forEach(
        [&](const RawMessage& m) {
          if (!f(m)) {
            stop = true;
            return false;
          }
          return true;
        },
        order, topic);
    if (!ok) {
      err_ = r->error();
      return false;
    }
    if (stop) break;
  }
  return true;
}

}  // namespace hb::io
