// Essai MCAP pour HydroBridge (C1) : écriture du profil « hydrobridge »,
// relecture, fichier tronqué (arrêt brutal simulé).
//   hb_mcap_essai write <fichier> [secondes] [tronquer]
//   hb_mcap_essai read  <fichier>
#define MCAP_IMPLEMENTATION
#define MCAP_COMPRESSION_NO_LZ4
#define MCAP_COMPRESSION_NO_ZSTD
// Bibliothèque compilée DANS le plugin : aucun symbole MCAP exporté par la DLL
// (sans cela, MSVC exporte toutes les classes : avertissements C4251).
#define MCAP_PUBLIC
#include <mcap/reader.hpp>
#include <mcap/writer.hpp>

#if defined(_WIN32)
#include <windows.h>
#endif

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

static uint64_t T0 = 1795780800000000000ull;  // 2026-11-27 12:00:00 UTC en ns

// ---- couche fichier propre à HydroBridge (remplace FileWriter / FileReader de MCAP) :
//  - chemins UTF-8 sous Windows (_wfopen ; fopen n'accepte que la page de code ANSI :
//    « Données », « Mesures_été »… échoueraient) ;
//  - positions 64 bits partout (_fseeki64 / fseeko) : fichiers > 2 Go aussi en 32 bits.
static std::FILE* OpenU8(const std::string& path, const char* mode) {
#if defined(_WIN32)
  auto wide = [](const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    return w;
  };
  return _wfopen(wide(path).c_str(), wide(mode).c_str());
#else
  return std::fopen(path.c_str(), mode);
#endif
}
static int Seek64(std::FILE* f, uint64_t off, int whence) {
#if defined(_WIN32)
  return _fseeki64(f, (__int64)off, whence);
#else
  return fseeko(f, (off_t)off, whence);
#endif
}
static uint64_t Tell64(std::FILE* f) {
#if defined(_WIN32)
  return (uint64_t)_ftelli64(f);
#else
  return (uint64_t)ftello(f);
#endif
}

class HbFileWriter final : public mcap::IWritable {
 public:
  bool open(const std::string& path) { f_ = OpenU8(path, "wb"); return f_ != nullptr; }
  ~HbFileWriter() override { end(); }
  void handleWrite(const std::byte* data, uint64_t size) override {
    if (f_) size_ += std::fwrite(data, 1, (size_t)size, f_);
  }
  void end() override { if (f_) { std::fclose(f_); f_ = nullptr; } }
  void flush() override { if (f_) std::fflush(f_); }
  uint64_t size() const override { return size_; }
 private:
  std::FILE* f_ = nullptr;
  uint64_t size_ = 0;
};

class HbFileReader final : public mcap::IReadable {
 public:
  bool open(const std::string& path) {
    f_ = OpenU8(path, "rb");
    if (!f_) return false;
    Seek64(f_, 0, SEEK_END);
    size_ = Tell64(f_);
    Seek64(f_, 0, SEEK_SET);
    return true;
  }
  ~HbFileReader() override { if (f_) std::fclose(f_); }
  uint64_t size() const override { return size_; }
  uint64_t read(std::byte** out, uint64_t offset, uint64_t size) override {
    if (!f_ || offset >= size_) return 0;
    if (size > size_ - offset) size = size_ - offset;
    if (offset != pos_ && Seek64(f_, offset, SEEK_SET) != 0) return 0;
    if (buf_.size() < size) buf_.resize((size_t)size);
    const uint64_t n = std::fread(buf_.data(), 1, (size_t)size, f_);
    pos_ = offset + n;
    *out = buf_.data();
    return n;
  }
 private:
  std::FILE* f_ = nullptr;
  uint64_t size_ = 0, pos_ = 0;
  std::vector<std::byte> buf_;
};

static int Checksum(const std::string& body) {
  int c = 0;
  for (char ch : body) c ^= (unsigned char)ch;
  return c;
}

static std::string Nmea(const std::string& body) {
  char buf[8];
  std::snprintf(buf, sizeof buf, "*%02X\r\n", Checksum(body));
  return "$" + body + buf;
}

static int Write(const std::string& path, int seconds, bool truncate) {
  HbFileWriter out;
  if (!out.open(path)) { std::fprintf(stderr, "impossible de créer %s\n", path.c_str()); return 1; }
  mcap::McapWriter w;
  mcap::McapWriterOptions opt("hydrobridge");
  opt.library = "hydrobridge-essai/0.0.1 mcap-cpp/" MCAP_LIBRARY_VERSION;
  opt.compression = mcap::Compression::None;
  opt.chunkSize = 1 << 20;  // garde-fou ; on ferme aussi le bloc chaque seconde
  w.open(out, opt);

  mcap::Metadata meta;
  meta.name = "session";
  meta.metadata = {{"session", "3f2a0000-0000-4000-8000-000000000001"},
                   {"file_index", "1"},
                   {"hb_version", "0.0.1"},
                   {"simulated", "true"},
                   {"hydrosim_session", "essai"}};
  (void)w.write(meta);

  const std::string reg = R"({"schema":"hydrosim-set/1","devices":[{"id":"dst810","lever_arm_m":[1.2,0.0,0.9]}]})";
  mcap::Attachment att;
  att.name = "registry.json";
  att.mediaType = "application/json";
  att.logTime = T0;
  att.createTime = T0;
  att.data = reinterpret_cast<const std::byte*>(reg.data());
  att.dataSize = reg.size();
  (void)w.write(att);

  // schéma 0 = pas de schéma ; encodages propres au profil
  mcap::Channel c0183("/raw/udp10110", "nmea0183", 0,
                      {{"transport", "UDP:10110"}, {"via", "direct"}, {"simulated", "true"}});
  mcap::Channel cyd("/raw/udp1457", "n2k-ydraw", 0,
                    {{"transport", "UDP:1457"}, {"via", "direct"}, {"simulated", "true"}});
  mcap::Schema evs("hb.event", "jsonschema", std::string("{}"));
  w.addSchema(evs);
  mcap::Channel cev("/hb/events", "json", evs.id);
  mcap::Channel cclk("/hb/clock", "json", evs.id);
  w.addChannel(c0183);
  w.addChannel(cyd);
  w.addChannel(cev);
  w.addChannel(cclk);

  std::map<uint16_t, uint32_t> seq;
  auto put = [&](const mcap::Channel& c, uint64_t t, const std::string& s) {
    mcap::Message m;
    m.channelId = c.id;
    m.sequence = ++seq[c.id];
    m.logTime = t;
    m.publishTime = t;
    m.data = reinterpret_cast<const std::byte*>(s.data());
    m.dataSize = s.size();
    auto r = w.write(m);
    if (!r.ok()) std::fprintf(stderr, "write: %s\n", r.message.c_str());
  };

  put(cev, T0, R"({"type":"line_start","line":1})");
  for (int s = 0; s < seconds; ++s) {
    const uint64_t ts = T0 + (uint64_t)s * 1000000000ull;
    char body[160];
    // messages écrits dans l'ordre de leur heure de réception (contrôlé par « mcap doctor »)
    if (s % 10 == 0) {
      std::snprintf(body, sizeof body, R"({"mono_ns":%llu,"system_utc_ns":%llu})",
                    (unsigned long long)((uint64_t)s * 1000000000ull), (unsigned long long)ts);
      put(cclk, ts, body);
    }
    // une phrase à somme de contrôle fausse, gardée telle quelle
    if (s == 3) put(c0183, ts + 1000000, "$SDDPT,12.40,0.90,*00\r\n");
    for (int k = 0; k < 5; ++k) {  // sondeur à 5 Hz
      const uint64_t t = ts + (uint64_t)k * 200000000ull;
      std::snprintf(body, sizeof body, "SDDPT,%.2f,0.90,", 12.4 + 0.01 * ((s * 5 + k) % 30));
      put(c0183, t + 1500000, Nmea(body));
      // trame YD RAW : heure locale, sens, identifiant CAN, octets
      std::snprintf(body, sizeof body, "08:00:%02d.%03d R 09F80103 31 A6 F2 1C 4C D6 52 FD\r\n",
                    s % 60, k * 200);
      put(cyd, t + 2100000, body);
    }
    w.closeLastChunk();        // un bloc par seconde
    w.dataSink()->flush();     // vidé sur disque
  }
  put(cev, T0 + (uint64_t)seconds * 1000000000ull, R"({"type":"line_end","line":1})");

  if (truncate) {
    // arrêt brutal : ni résumé ni pied de fichier ; on coupe en plus au milieu d'un enregistrement
    w.closeLastChunk();
    w.dataSink()->flush();
    std::fflush(nullptr);
    std::_Exit(0);
  }
  w.close();
  return 0;
}

static int Read(const std::string& path) {
  HbFileReader in;
  if (!in.open(path)) { std::fprintf(stderr, "impossible d'ouvrir %s\n", path.c_str()); return 1; }
  mcap::McapReader r;
  auto st = r.open(in);
  if (!st.ok()) { std::fprintf(stderr, "open: %s\n", st.message.c_str()); return 1; }
  st = r.readSummary(mcap::ReadSummaryMethod::AllowFallbackScan,
                     [](const mcap::Status& p) { std::fprintf(stderr, "résumé: %s\n", p.message.c_str()); });
  std::printf("profil: %s\n", r.header() ? r.header()->profile.c_str() : "?");
  std::map<std::string, long long> n;
  long long bad = 0, total = 0;
  auto onProblem = [](const mcap::Status& p) { std::fprintf(stderr, "problème: %s\n", p.message.c_str()); };
  for (const auto& mv : r.readMessages(onProblem)) {
    ++total;
    ++n[mv.channel->topic + " (" + mv.channel->messageEncoding + ")"];
    if (mv.channel->messageEncoding == "nmea0183") {
      std::string s(reinterpret_cast<const char*>(mv.message.data), mv.message.dataSize);
      const auto star = s.find('*');
      const int want = (int)std::strtol(s.c_str() + star + 1, nullptr, 16);
      if (Checksum(s.substr(1, star - 1)) != want) ++bad;
    }
  }
  for (auto& [k, v] : n) std::printf("  %-36s %lld\n", k.c_str(), v);
  std::printf("messages: %lld ; phrases à somme fausse conservées: %lld\n", total, bad);
  r.close();
  return 0;
}

static int Run(const std::vector<std::string>& a) {
  if (a.size() < 3) { std::fprintf(stderr, "usage : write|read <fichier> [secondes] [x]\n"); return 2; }
  if (a[1] == "write") return Write(a[2], a.size() > 3 ? std::atoi(a[3].c_str()) : 60, a.size() > 4);
  return Read(a[2]);
}

#if defined(_WIN32)
// Arguments en UTF-8 (wmain) et console en UTF-8 (accents lisibles)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> a;
  for (int i = 0; i < argc; ++i) {
    int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string u(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &u[0], n, nullptr, nullptr);
    a.push_back(u);
  }
  return Run(a);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
