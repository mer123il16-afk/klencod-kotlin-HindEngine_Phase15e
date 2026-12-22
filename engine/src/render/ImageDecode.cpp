#include "hind/render/ImageDecode.h"

#include <zlib.h>

#include <cstdlib>
#include <cstring>
#include <fstream>

namespace hind {
namespace {

bool fail(std::string* e, const std::string& m) { if (e) *e = m; return false; }
uint32_t rd32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
uint32_t le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
uint32_t le16(const uint8_t* p) { return p[0] | (p[1] << 8); }

bool checkDims(int64_t w, int64_t h, std::string* e) {
    if (w <= 0 || h <= 0) return fail(e, "أبعاد الصورة غير صالحة");
    if (w > kMaxImageDim || h > kMaxImageDim) return fail(e, "أبعاد الصورة أكبر من الحد المسموح (16384)");
    if ((uint64_t)w * (uint64_t)h > kMaxImagePixels) return fail(e, "عدد بكسلات الصورة أكبر من الحد المسموح");
    return true;
}

// ---------------- PNG ----------------
bool decodePng(const uint8_t* d, size_t n, ImageRGBA& out, std::string* e) {
    size_t pos = 8;
    int w = 0, h = 0, depth = 0, ctype = 0;
    bool haveIhdr = false, haveEnd = false;
    std::vector<uint8_t> plte, trns, idat;
    while (pos + 12 <= n) {
        uint32_t len = rd32(d + pos);
        if (len > n - pos - 12) return fail(e, "PNG مقطوع أو تالف (طول مقطع غير صحيح)");
        const uint8_t* type = d + pos + 4;
        const uint8_t* body = d + pos + 8;
        uint32_t crc = rd32(body + len);
        uint32_t calc = (uint32_t)crc32(crc32(0, nullptr, 0), type, 4 + len);
        if (crc != calc) return fail(e, "PNG تالف: فشل فحص CRC");
        if (!std::memcmp(type, "IHDR", 4)) {
            if (haveIhdr || len != 13) return fail(e, "ترويسة PNG غير صالحة");
            w = (int)std::min<uint32_t>(rd32(body), 0x7fffffff); h = (int)std::min<uint32_t>(rd32(body + 4), 0x7fffffff);
            depth = body[8]; ctype = body[9];
            if (body[10] != 0 || body[11] != 0) return fail(e, "PNG: طريقة ضغط/ترشيح غير معروفة");
            if (body[12] != 0) return fail(e, "PNG المتشابك (Adam7) غير مدعوم بعد؛ احفظه بدون interlace");
            if (!checkDims(w, h, e)) return false;
            bool okc = (ctype == 0 && (depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16)) ||
                       ((ctype == 2 || ctype == 4 || ctype == 6) && (depth == 8 || depth == 16)) ||
                       (ctype == 3 && (depth == 1 || depth == 2 || depth == 4 || depth == 8));
            if (!okc) return fail(e, "PNG: توليفة نوع اللون وعمق البت غير صالحة");
            haveIhdr = true;
        } else if (!haveIhdr) {
            return fail(e, "PNG: المقطع الأول ليس IHDR");
        } else if (!std::memcmp(type, "PLTE", 4)) {
            if (len % 3 || len == 0 || len > 768) return fail(e, "PNG: لوحة ألوان غير صالحة");
            plte.assign(body, body + len);
        } else if (!std::memcmp(type, "tRNS", 4)) {
            trns.assign(body, body + len);
        } else if (!std::memcmp(type, "IDAT", 4)) {
            if (idat.size() + len > (size_t)512 * 1024 * 1024) return fail(e, "PNG: بيانات مضغوطة كبيرة جداً");
            idat.insert(idat.end(), body, body + len);
        } else if (!std::memcmp(type, "IEND", 4)) {
            haveEnd = true; break;
        }
        pos += 12 + len;
    }
    if (!haveIhdr) return fail(e, "ملف PNG بلا ترويسة");
    if (!haveEnd) return fail(e, "PNG مقطوع (لا يوجد IEND)");
    if (idat.empty()) return fail(e, "PNG بلا بيانات صورة");
    if (ctype == 3 && plte.empty()) return fail(e, "PNG بلوحة ألوان مفقودة");

    int channels = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : 4;
    size_t bitsPP = (size_t)channels * depth, bpp = std::max<size_t>(1, bitsPP / 8);
    size_t stride = ((size_t)w * bitsPP + 7) / 8;
    size_t expected = (stride + 1) * (size_t)h;
    std::vector<uint8_t> raw(expected);
    uLongf outLen = (uLongf)expected;
    int zr = uncompress(raw.data(), &outLen, idat.data(), (uLong)idat.size());
    if (zr != Z_OK || outLen != expected) return fail(e, "PNG: فشل فك ضغط البيانات (تالفة أو بحجم غير متوقع)");

    // إزالة المرشّحات
    std::vector<uint8_t> px((size_t)h * stride);
    for (int y = 0; y < h; ++y) {
        const uint8_t* src = &raw[(size_t)y * (stride + 1)];
        int f = src[0]; ++src;
        uint8_t* cur = &px[(size_t)y * stride];
        const uint8_t* up = y ? &px[(size_t)(y - 1) * stride] : nullptr;
        if (f > 4) return fail(e, "PNG: نوع مرشّح غير صالح");
        for (size_t x = 0; x < stride; ++x) {
            int a = x >= bpp ? cur[x - bpp] : 0, b = up ? up[x] : 0, c = (up && x >= bpp) ? up[x - bpp] : 0, v = src[x];
            switch (f) {
                case 1: v += a; break;
                case 2: v += b; break;
                case 3: v += (a + b) >> 1; break;
                case 4: { int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c); v += (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c); break; }
                default: break;
            }
            cur[x] = (uint8_t)v;
        }
    }
    // التحويل إلى RGBA8
    out.w = w; out.h = h; out.rgba.assign((size_t)w * h * 4, 255);
    auto sample = [&](const uint8_t* row, int idx) -> int {  // عينة بعمق < 8 أو = 8
        if (depth == 8) return row[idx];
        int perByte = 8 / depth, shift = 8 - depth * (idx % perByte + 1);
        return (row[idx / perByte] >> shift) & ((1 << depth) - 1);
    };
    int maxv = (1 << std::min(depth, 8)) - 1;
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = &px[(size_t)y * stride];
        uint8_t* o = &out.rgba[(size_t)y * w * 4];
        for (int x = 0; x < w; ++x, o += 4) {
            if (ctype == 3) {
                int i = sample(row, x);
                if ((size_t)(i * 3 + 2) >= plte.size()) i = 0;
                o[0] = plte[i * 3]; o[1] = plte[i * 3 + 1]; o[2] = plte[i * 3 + 2];
                o[3] = (size_t)i < trns.size() ? trns[i] : 255;
            } else if (ctype == 0) {
                int v = depth == 16 ? row[x * 2] : sample(row, x) * 255 / maxv;
                o[0] = o[1] = o[2] = (uint8_t)v;
            } else if (ctype == 4) {
                int s = depth == 16 ? 2 : 1;
                o[0] = o[1] = o[2] = row[x * 2 * s]; o[3] = row[(x * 2 + 1) * s];
            } else {
                int s = depth == 16 ? 2 : 1;
                for (int k = 0; k < 3; ++k) o[k] = row[(x * channels + k) * s];
                if (ctype == 6) o[3] = row[(x * channels + 3) * s];
            }
        }
    }
    return true;
}

// ---------------- BMP ----------------
bool decodeBmp(const uint8_t* d, size_t n, ImageRGBA& out, std::string* e) {
    if (n < 54) return fail(e, "BMP مقطوع");
    uint32_t off = le32(d + 10), hs = le32(d + 14);
    if (hs < 40) return fail(e, "BMP: ترويسة قديمة غير مدعومة");
    int64_t w = (int32_t)le32(d + 18), h = (int32_t)le32(d + 22);
    int bpp = (int)le16(d + 28); uint32_t comp = le32(d + 30);
    bool topDown = h < 0; if (topDown) h = -h;
    if (!checkDims(w, h, e)) return false;
    if (comp != 0) return fail(e, "BMP مضغوط غير مدعوم");
    if (bpp != 24 && bpp != 32) return fail(e, "BMP بعمق " + std::to_string(bpp) + " بت غير مدعوم (المدعوم 24 و32)");
    size_t rowBytes = (((size_t)w * bpp + 31) / 32) * 4;
    if (off > n || rowBytes * (size_t)h > n - off) return fail(e, "BMP مقطوع (بيانات البكسل ناقصة)");
    out.w = (int)w; out.h = (int)h; out.rgba.assign((size_t)w * h * 4, 255);
    bool anyAlpha = false;
    for (int y = 0; y < h; ++y) {
        const uint8_t* src = d + off + rowBytes * (size_t)(topDown ? y : h - 1 - y);
        uint8_t* o = &out.rgba[(size_t)y * w * 4];
        for (int x = 0; x < w; ++x, o += 4) {
            const uint8_t* p = src + (size_t)x * (bpp / 8);
            o[0] = p[2]; o[1] = p[1]; o[2] = p[0];
            if (bpp == 32) { o[3] = p[3]; anyAlpha |= p[3] != 0; }
        }
    }
    if (bpp == 32 && !anyAlpha) for (size_t i = 3; i < out.rgba.size(); i += 4) out.rgba[i] = 255;  // ألفا غير مستخدمة
    return true;
}

// ---------------- TGA ----------------
bool looksLikeTga(const uint8_t* d, size_t n) {
    if (n < 18) return false;
    int cm = d[1], type = d[2], bpp = d[16];
    if (cm != 0) return false;
    if (type != 2 && type != 3 && type != 10 && type != 11) return false;
    if ((type == 2 || type == 10) && bpp != 24 && bpp != 32) return false;
    if ((type == 3 || type == 11) && bpp != 8) return false;
    return le16(d + 12) > 0 && le16(d + 14) > 0;
}
bool decodeTga(const uint8_t* d, size_t n, ImageRGBA& out, std::string* e) {
    int idLen = d[0], type = d[2], bpp = d[16], desc = d[17];
    int w = (int)le16(d + 12), h = (int)le16(d + 14);
    if (!checkDims(w, h, e)) return false;
    int bytes = bpp / 8; bool rle = type >= 9, gray = type == 3 || type == 11, topOrigin = desc & 0x20;
    size_t pos = 18 + (size_t)idLen;
    out.w = w; out.h = h; out.rgba.assign((size_t)w * h * 4, 255);
    size_t total = (size_t)w * h, done = 0;
    std::vector<uint8_t> tmp((size_t)total * 4);
    auto put = [&](size_t i, const uint8_t* p) {
        uint8_t* o = &tmp[i * 4];
        if (gray) { o[0] = o[1] = o[2] = p[0]; o[3] = 255; }
        else { o[0] = p[2]; o[1] = p[1]; o[2] = p[0]; o[3] = bytes == 4 ? p[3] : 255; }
    };
    if (!rle) {
        if (pos > n || total * bytes > n - pos) return fail(e, "TGA مقطوع");
        for (; done < total; ++done) put(done, d + pos + done * bytes);
    } else {
        while (done < total) {
            if (pos >= n) return fail(e, "TGA مقطوع (RLE)");
            int hdr = d[pos++], cnt = (hdr & 0x7f) + 1;
            if ((size_t)cnt > total - done) return fail(e, "TGA: حزمة RLE تتجاوز حجم الصورة");
            if (hdr & 0x80) {
                if ((size_t)bytes > n - pos) return fail(e, "TGA مقطوع (RLE)");
                for (int k = 0; k < cnt; ++k) put(done++, d + pos);
                pos += bytes;
            } else {
                if ((size_t)cnt * bytes > n - pos) return fail(e, "TGA مقطوع (RLE)");
                for (int k = 0; k < cnt; ++k) put(done++, d + pos + (size_t)k * bytes);
                pos += (size_t)cnt * bytes;
            }
        }
    }
    for (int y = 0; y < h; ++y) {
        int sy = topOrigin ? y : h - 1 - y;
        std::memcpy(&out.rgba[(size_t)y * w * 4], &tmp[(size_t)sy * w * 4], (size_t)w * 4);
    }
    return true;
}

}  // namespace

bool decodeImage(const uint8_t* d, size_t n, ImageRGBA& out, std::string* e) {
    out = ImageRGBA();
    if (!d || n < 4) return fail(e, "ملف الصورة فارغ أو صغير جداً");
    static const uint8_t pngSig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    bool ok;
    if (n >= 8 && !std::memcmp(d, pngSig, 8)) ok = decodePng(d, n, out, e);
    else if (d[0] == 'B' && d[1] == 'M') ok = decodeBmp(d, n, out, e);
    else if (d[0] == 0xFF && d[1] == 0xD8) return fail(e, "صور JPEG غير مدعومة بعد في العارض (حوّلها إلى PNG)");
    else if (n >= 12 && !std::memcmp(d, "RIFF", 4) && !std::memcmp(d + 8, "WEBP", 4)) return fail(e, "صور WebP غير مدعومة بعد في العارض (حوّلها إلى PNG)");
    else if (looksLikeTga(d, n)) ok = decodeTga(d, n, out, e);
    else return fail(e, "صيغة الصورة غير معروفة");
    if (!ok) out = ImageRGBA();
    return ok;
}

bool decodeImageFile(const std::filesystem::path& p, ImageRGBA& out, std::string* e) {
    std::error_code ec;
    auto sz = std::filesystem::file_size(p, ec);
    if (ec) return fail(e, "تعذّرت قراءة ملف الصورة");
    if (sz > (uintmax_t)256 * 1024 * 1024) return fail(e, "ملف الصورة أكبر من 256MB");
    std::ifstream f(p, std::ios::binary);
    if (!f) return fail(e, "تعذّر فتح ملف الصورة");
    std::vector<uint8_t> buf((size_t)sz);
    f.read((char*)buf.data(), (std::streamsize)sz);
    if ((uintmax_t)f.gcount() != sz) return fail(e, "قراءة ملف الصورة ناقصة");
    return decodeImage(buf.data(), buf.size(), out, e);
}

}  // namespace hind
