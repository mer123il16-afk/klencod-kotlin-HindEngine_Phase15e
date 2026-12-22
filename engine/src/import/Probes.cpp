#include "hind/import/Probes.h"

#include <cstring>
#include <fstream>

namespace hind {
namespace {

std::string head(const std::filesystem::path& p, size_t n, uint64_t* fileSize = nullptr) {
    std::ifstream f(p, std::ios::binary);
    std::string s(n, '\0');
    f.read(&s[0], static_cast<std::streamsize>(n));
    s.resize(static_cast<size_t>(f.gcount()));
    if (fileSize) {
        std::error_code ec;
        *fileSize = std::filesystem::file_size(p, ec);
    }
    return s;
}
uint32_t rb32(const std::string& s, size_t o) {
    return (uint32_t(uint8_t(s[o])) << 24) | (uint32_t(uint8_t(s[o + 1])) << 16) | (uint32_t(uint8_t(s[o + 2])) << 8) | uint8_t(s[o + 3]);
}
uint32_t rl32(const std::string& s, size_t o) {
    return (uint32_t(uint8_t(s[o + 3])) << 24) | (uint32_t(uint8_t(s[o + 2])) << 16) | (uint32_t(uint8_t(s[o + 1])) << 8) | uint8_t(s[o]);
}
uint32_t rl16(const std::string& s, size_t o) { return uint32_t(uint8_t(s[o])) | (uint32_t(uint8_t(s[o + 1])) << 8); }

Result checkDims(int64_t w, int64_t h) {
    if (w <= 0 || h <= 0) return Result::Fail("أبعاد الصورة غير صالحة (صفر أو سالبة)");
    if (w > kMaxImageDim || h > kMaxImageDim) return Result::Fail("أبعاد الصورة أكبر من الحد المسموح (16384)");
    return Result::Ok();
}
Result finishImage(MediaInfo& out, const char* fmt, int64_t w, int64_t h) {
    Result r = checkDims(w, h);
    if (!r) return r;
    out.format = fmt; out.width = static_cast<int>(w); out.height = static_cast<int>(h);
    return r;
}

}  // namespace

Result probeImage(const std::filesystem::path& p, MediaInfo& out) {
    out = MediaInfo{};
    uint64_t size = 0;
    std::string h = head(p, 1 << 16, &size);
    if (h.size() >= 24 && std::memcmp(h.data(), "\x89PNG\r\n\x1a\n", 8) == 0 && std::memcmp(&h[12], "IHDR", 4) == 0)
        return finishImage(out, "png", rb32(h, 16), rb32(h, 20));
    if (h.size() >= 26 && h[0] == 'B' && h[1] == 'M') {
        int64_t w = static_cast<int32_t>(rl32(h, 18)), hh = static_cast<int32_t>(rl32(h, 22));
        return finishImage(out, "bmp", w, hh < 0 ? -hh : hh);
    }
    if (h.size() >= 4 && uint8_t(h[0]) == 0xFF && uint8_t(h[1]) == 0xD8) {
        size_t i = 2;
        while (i + 4 <= h.size()) {
            if (uint8_t(h[i]) != 0xFF) { ++i; continue; }
            uint8_t m = uint8_t(h[i + 1]);
            if (m == 0xFF) { ++i; continue; }
            if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) { i += 2; continue; }
            size_t len = (size_t(uint8_t(h[i + 2])) << 8) | uint8_t(h[i + 3]);
            bool sof = (m >= 0xC0 && m <= 0xCF) && m != 0xC4 && m != 0xC8 && m != 0xCC;
            if (sof) {
                if (i + 9 > h.size()) break;
                int64_t hh = (int64_t(uint8_t(h[i + 5])) << 8) | uint8_t(h[i + 6]);
                int64_t w = (int64_t(uint8_t(h[i + 7])) << 8) | uint8_t(h[i + 8]);
                return finishImage(out, "jpeg", w, hh);
            }
            if (len < 2) break;
            i += 2 + len;
        }
        return Result::Fail("ملف JPEG تالف أو مقطوع (لا توجد ترويسة أبعاد)");
    }
    if (h.size() >= 30 && std::memcmp(h.data(), "RIFF", 4) == 0 && std::memcmp(&h[8], "WEBP", 4) == 0) {
        if (std::memcmp(&h[12], "VP8X", 4) == 0) {
            int64_t w = 1 + (uint8_t(h[24]) | (uint8_t(h[25]) << 8) | (uint8_t(h[26]) << 16));
            int64_t hh = 1 + (uint8_t(h[27]) | (uint8_t(h[28]) << 8) | (uint8_t(h[29]) << 16));
            return finishImage(out, "webp", w, hh);
        }
        if (std::memcmp(&h[12], "VP8 ", 4) == 0 && h.size() >= 30)
            return finishImage(out, "webp", rl16(h, 26) & 0x3FFF, rl16(h, 28) & 0x3FFF);
        if (std::memcmp(&h[12], "VP8L", 4) == 0 && h.size() >= 25) {
            uint32_t b = rl32(h, 21);
            return finishImage(out, "webp", (b & 0x3FFF) + 1, ((b >> 14) & 0x3FFF) + 1);
        }
        return Result::Fail("نوع WebP غير معروف");
    }
    // TGA بلا توقيع: نتحقق من اتساق الترويسة
    if (h.size() >= 18 && size >= 18) {
        uint8_t cmType = uint8_t(h[1]), imgType = uint8_t(h[2]), bpp = uint8_t(h[16]);
        bool typeOk = imgType == 1 || imgType == 2 || imgType == 3 || imgType == 9 || imgType == 10 || imgType == 11;
        bool bppOk = bpp == 8 || bpp == 15 || bpp == 16 || bpp == 24 || bpp == 32;
        if (cmType <= 1 && typeOk && bppOk) return finishImage(out, "tga", rl16(h, 12), rl16(h, 14));
    }
    return Result::Fail("صيغة الصورة غير معروفة أو الملف تالف");
}

Result probeAudio(const std::filesystem::path& p, MediaInfo& out) {
    out = MediaInfo{};
    uint64_t size = 0;
    std::string h = head(p, 1 << 16, &size);
    if (h.size() >= 12 && std::memcmp(h.data(), "RIFF", 4) == 0 && std::memcmp(&h[8], "WAVE", 4) == 0) {
        size_t i = 12; uint32_t rate = 0, byteRate = 0; int ch = 0; bool haveFmt = false;
        while (i + 8 <= h.size()) {
            uint32_t len = rl32(h, i + 4);
            if (std::memcmp(&h[i], "fmt ", 4) == 0 && i + 8 + 16 <= h.size()) {
                ch = static_cast<int>(rl16(h, i + 10)); rate = rl32(h, i + 12); byteRate = rl32(h, i + 16); haveFmt = true;
            } else if (std::memcmp(&h[i], "data", 4) == 0) {
                if (!haveFmt) return Result::Fail("ملف WAV بلا مقطع fmt قبل البيانات");
                if (rate == 0 || ch <= 0 || byteRate == 0) return Result::Fail("ترويسة WAV غير صالحة (معدل أو قنوات صفر)");
                uint64_t avail = size > i + 8 ? size - (i + 8) : 0;
                uint64_t bytes = len < avail ? len : avail;
                out.format = "wav"; out.sampleRate = static_cast<int>(rate); out.channels = ch;
                out.durationSec = double(bytes) / double(byteRate);
                return Result::Ok();
            }
            i += 8 + size_t(len) + (len & 1);
        }
        return Result::Fail("ملف WAV بلا مقطع بيانات");
    }
    if (h.size() >= 42 && std::memcmp(h.data(), "fLaC", 4) == 0 && (uint8_t(h[4]) & 0x7F) == 0) {
        uint64_t v = 0;
        for (int k = 0; k < 8; ++k) v = (v << 8) | uint8_t(h[18 + k]);
        uint32_t rate = static_cast<uint32_t>(v >> 44);
        int ch = static_cast<int>((v >> 41) & 7) + 1;
        uint64_t samples = v & 0xFFFFFFFFFull;
        if (rate == 0) return Result::Fail("ترويسة FLAC غير صالحة");
        out.format = "flac"; out.sampleRate = static_cast<int>(rate); out.channels = ch;
        out.durationSec = samples ? double(samples) / rate : -1;
        return Result::Ok();
    }
    if (h.size() >= 4 && std::memcmp(h.data(), "OggS", 4) == 0) { out.format = "ogg"; return Result::Ok(); }
    if (h.size() >= 3 && std::memcmp(h.data(), "ID3", 3) == 0) { out.format = "mp3"; return Result::Ok(); }
    if (h.size() >= 2 && uint8_t(h[0]) == 0xFF && (uint8_t(h[1]) & 0xE0) == 0xE0) { out.format = "mp3"; return Result::Ok(); }
    return Result::Fail("صيغة الصوت غير معروفة أو الملف تالف");
}

}  // namespace hind
