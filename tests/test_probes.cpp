#include <cstring>
#include <fstream>

#include "TestFramework.h"
#include "hind/import/Probes.h"

using namespace hind;
namespace stdfs = std::filesystem;

static void put(const stdfs::path& p, const std::string& data) {
    stdfs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << data;
}
static void be32(std::string& s, uint32_t v) { for (int i = 3; i >= 0; --i) s.push_back(char((v >> (8 * i)) & 255)); }
static void le32(std::string& s, uint32_t v) { for (int i = 0; i < 4; ++i) s.push_back(char((v >> (8 * i)) & 255)); }
static void le16(std::string& s, uint16_t v) { s.push_back(char(v & 255)); s.push_back(char(v >> 8)); }

static std::string pngHeader(uint32_t w, uint32_t h) {
    std::string s("\x89PNG\r\n\x1a\n", 8);
    be32(s, 13); s += "IHDR"; be32(s, w); be32(s, h);
    s += std::string("\x08\x06\x00\x00\x00", 5); be32(s, 0);
    return s;
}

TEST(probe_png_dimensions) {
    TempDir d; put(d.path / "a.png", pngHeader(256, 128));
    MediaInfo m; CHECK(probeImage(d.path / "a.png", m).ok);
    CHECK_EQ(m.width, 256); CHECK_EQ(m.height, 128); CHECK_EQ(m.format, std::string("png"));
}
TEST(probe_png_rejects_huge_dimensions) {
    TempDir d; put(d.path / "a.png", pngHeader(100000, 100000));
    MediaInfo m; CHECK(!probeImage(d.path / "a.png", m).ok);
}
TEST(probe_png_rejects_zero_and_truncated) {
    TempDir d; put(d.path / "z.png", pngHeader(0, 5)); put(d.path / "t.png", pngHeader(5, 5).substr(0, 14));
    MediaInfo m; CHECK(!probeImage(d.path / "z.png", m).ok); CHECK(!probeImage(d.path / "t.png", m).ok);
}
TEST(probe_bmp_dimensions) {
    std::string s = "BM"; le32(s, 0); le32(s, 0); le32(s, 54); le32(s, 40); le32(s, 64); le32(s, 32);
    TempDir d; put(d.path / "a.bmp", s);
    MediaInfo m; CHECK(probeImage(d.path / "a.bmp", m).ok); CHECK_EQ(m.width, 64); CHECK_EQ(m.height, 32);
}
TEST(probe_jpeg_dimensions) {
    std::string s("\xFF\xD8", 2);
    s += std::string("\xFF\xE0\x00\x04\x00\x00", 6);  // APP0 len 4
    s += std::string("\xFF\xC0\x00\x0B\x08", 5); s.push_back(0); s.push_back(50); s.push_back(0); s.push_back(80);
    s += std::string("\x01\x01\x11\x00", 4);
    TempDir d; put(d.path / "a.jpg", s);
    MediaInfo m; CHECK(probeImage(d.path / "a.jpg", m).ok); CHECK_EQ(m.width, 80); CHECK_EQ(m.height, 50);
}
TEST(probe_tga_dimensions) {
    std::string s(18, '\0'); s[2] = 2; s[12] = 32; s[14] = 16; s[16] = 24;
    TempDir d; put(d.path / "a.tga", s);
    MediaInfo m; CHECK(probeImage(d.path / "a.tga", m).ok); CHECK_EQ(m.width, 32); CHECK_EQ(m.height, 16);
}
TEST(probe_webp_vp8x_dimensions) {
    std::string s = "RIFF"; le32(s, 30); s += "WEBPVP8X"; le32(s, 10);
    s += std::string("\0\0\0\0", 4); s += std::string("\x63\x00\x00", 3); s += std::string("\x31\x00\x00", 3);  // 100x50
    TempDir d; put(d.path / "a.webp", s);
    MediaInfo m; CHECK(probeImage(d.path / "a.webp", m).ok); CHECK_EQ(m.width, 100); CHECK_EQ(m.height, 50);
}
TEST(probe_image_garbage_fails) {
    TempDir d; put(d.path / "a.png", "not an image at all, just text");
    MediaInfo m; CHECK(!probeImage(d.path / "a.png", m).ok);
}
static std::string wav(uint32_t rate, uint16_t ch, uint16_t bits, uint32_t dataBytes) {
    std::string s = "RIFF"; le32(s, 36 + dataBytes); s += "WAVEfmt "; le32(s, 16);
    le16(s, 1); le16(s, ch); le32(s, rate); le32(s, rate * ch * bits / 8); le16(s, ch * bits / 8); le16(s, bits);
    s += "data"; le32(s, dataBytes); s += std::string(dataBytes, '\0'); return s;
}
TEST(probe_wav_duration) {
    TempDir d; put(d.path / "a.wav", wav(8000, 1, 16, 16000));
    MediaInfo m; CHECK(probeAudio(d.path / "a.wav", m).ok);
    CHECK_EQ(m.sampleRate, 8000); CHECK_EQ(m.channels, 1); CHECK_NEAR(m.durationSec, 1.0, 1e-6);
}
TEST(probe_wav_zero_rate_fails) {
    TempDir d; put(d.path / "a.wav", wav(0, 1, 16, 100));
    MediaInfo m; CHECK(!probeAudio(d.path / "a.wav", m).ok);
}
TEST(probe_flac_streaminfo) {
    std::string s = "fLaC"; s.push_back(char(0x80)); s += std::string("\x00\x00\x22", 3);
    s += std::string(10, '\0');
    // 20 bits rate=44100, 3 bits ch-1=1, 5 bits bps-1=15, 36 bits samples=88200
    uint64_t v = (uint64_t(44100) << 44) | (uint64_t(1) << 41) | (uint64_t(15) << 36) | 88200ull;
    for (int i = 7; i >= 0; --i) s.push_back(char((v >> (8 * i)) & 255));
    s += std::string(16, '\0');
    TempDir d; put(d.path / "a.flac", s);
    MediaInfo m; CHECK(probeAudio(d.path / "a.flac", m).ok);
    CHECK_EQ(m.sampleRate, 44100); CHECK_EQ(m.channels, 2); CHECK_NEAR(m.durationSec, 2.0, 1e-6);
}
TEST(probe_ogg_and_mp3_detected_without_fake_duration) {
    TempDir d; put(d.path / "a.ogg", std::string("OggS\0\x02", 6) + std::string(100, '\0'));
    put(d.path / "a.mp3", std::string("ID3\x03\x00\x00\x00\x00\x00\x00", 10) + std::string(100, '\0'));
    MediaInfo o, p; CHECK(probeAudio(d.path / "a.ogg", o).ok); CHECK_EQ(o.format, std::string("ogg")); CHECK(o.durationSec < 0);
    CHECK(probeAudio(d.path / "a.mp3", p).ok); CHECK_EQ(p.format, std::string("mp3"));
}
TEST(probe_audio_garbage_fails) {
    TempDir d; put(d.path / "a.wav", "hello world, not audio");
    MediaInfo m; CHECK(!probeAudio(d.path / "a.wav", m).ok);
}
