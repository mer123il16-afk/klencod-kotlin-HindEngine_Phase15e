#pragma once
// كاتب PNG للاختبارات (يستخدم zlib) مع تحكم بالمرشّح وبعمق البت ونوع اللون.
#include <zlib.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace testpng {
inline void be32(std::vector<uint8_t>& o, uint32_t v) { for (int i = 3; i >= 0; --i) o.push_back((v >> (i * 8)) & 255); }
inline void chunk(std::vector<uint8_t>& o, const char* type, const std::vector<uint8_t>& data, bool badCrc = false) {
    be32(o, (uint32_t)data.size());
    std::vector<uint8_t> td(type, type + 4); td.insert(td.end(), data.begin(), data.end());
    o.insert(o.end(), td.begin(), td.end());
    uint32_t c = (uint32_t)crc32(0, td.data(), (uInt)td.size()); if (badCrc) c ^= 1;
    be32(o, c);
}
inline int paeth(int a, int b, int c) { int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c); return (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c); }
// raw: صفوف ببايتات خام (بعد التعبئة حسب العمق)؛ filterOf(row) يختار مرشّح كل صف
inline std::vector<uint8_t> encode(int w, int h, int depth, int colorType, const std::vector<uint8_t>& raw, int bpp,
                                   const std::vector<uint8_t>& plte = {}, const std::vector<uint8_t>& trns = {},
                                   int filterCycle = 5, bool interlace = false, bool badCrc = false) {
    size_t stride = raw.size() / (size_t)h;
    std::vector<uint8_t> filt;
    for (int y = 0; y < h; ++y) {
        int f = filterCycle >= 5 ? y % 5 : filterCycle;
        filt.push_back((uint8_t)f);
        for (size_t x = 0; x < stride; ++x) {
            int cur = raw[y * stride + x], a = x >= (size_t)bpp ? raw[y * stride + x - bpp] : 0, b = y ? raw[(y - 1) * stride + x] : 0,
                c = (y && x >= (size_t)bpp) ? raw[(y - 1) * stride + x - bpp] : 0, v = cur;
            if (f == 1) v = cur - a; else if (f == 2) v = cur - b; else if (f == 3) v = cur - ((a + b) >> 1); else if (f == 4) v = cur - paeth(a, b, c);
            filt.push_back((uint8_t)v);
        }
    }
    uLongf cl = compressBound((uLong)filt.size()); std::vector<uint8_t> comp(cl);
    compress(comp.data(), &cl, filt.data(), (uLong)filt.size()); comp.resize(cl);
    std::vector<uint8_t> o = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<uint8_t> ihdr; be32(ihdr, w); be32(ihdr, h);
    ihdr.push_back((uint8_t)depth); ihdr.push_back((uint8_t)colorType); ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(interlace ? 1 : 0);
    chunk(o, "IHDR", ihdr, badCrc);
    if (!plte.empty()) chunk(o, "PLTE", plte);
    if (!trns.empty()) chunk(o, "tRNS", trns);
    chunk(o, "IDAT", comp);
    chunk(o, "IEND", {});
    return o;
}
}  // namespace testpng
