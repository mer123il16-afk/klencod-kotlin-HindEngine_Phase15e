#include "TestFramework.h"
#include "PngWriter.h"
#include "hind/render/ImageDecode.h"

using namespace hind;
using testpng::encode;

static bool dec(const std::vector<uint8_t>& b, ImageRGBA& im, std::string* e = nullptr) { std::string tmp; return decodeImage(b.data(), b.size(), im, e ? e : &tmp); }

TEST(png_rgba8_all_filters_roundtrip) {
    int w = 7, h = 11; std::vector<uint8_t> raw;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { raw.push_back(x * 30); raw.push_back(y * 20); raw.push_back((x * y) & 255); raw.push_back(255 - x * 10); }
    ImageRGBA im; std::string e;
    for (int cycle : {0, 1, 2, 3, 4, 5}) {
        CHECK(dec(encode(w, h, 8, 6, raw, 4, {}, {}, cycle), im, &e));
        CHECK_EQ(im.w, w); CHECK_EQ(im.h, h); CHECK(im.rgba == raw);
    }
}
TEST(png_rgb8_gets_opaque_alpha) {
    std::vector<uint8_t> raw = {10, 20, 30, 40, 50, 60}; ImageRGBA im;
    CHECK(dec(encode(2, 1, 8, 2, raw, 3), im));
    CHECK_EQ(im.rgba.size(), 8u); CHECK_EQ((int)im.rgba[0], 10); CHECK_EQ((int)im.rgba[3], 255); CHECK_EQ((int)im.rgba[6], 60);
}
TEST(png_gray8_and_gray_alpha) {
    ImageRGBA im; CHECK(dec(encode(2, 1, 8, 0, {100, 200}, 1), im));
    CHECK_EQ((int)im.rgba[0], 100); CHECK_EQ((int)im.rgba[1], 100); CHECK_EQ((int)im.rgba[2], 100); CHECK_EQ((int)im.rgba[7], 255);
    CHECK(dec(encode(1, 1, 8, 4, {50, 77}, 2), im)); CHECK_EQ((int)im.rgba[0], 50); CHECK_EQ((int)im.rgba[3], 77);
}
TEST(png_palette_with_trns_and_low_bit_depth) {
    // عمق 2 بت: 4 بكسلات في بايت واحد: فهارس 0,1,2,3
    std::vector<uint8_t> plte = {255, 0, 0, 0, 255, 0, 0, 0, 255, 9, 9, 9};
    ImageRGBA im; CHECK(dec(encode(4, 1, 2, 3, {0b00011011}, 1, plte, {128}), im));
    CHECK_EQ((int)im.rgba[0], 255); CHECK_EQ((int)im.rgba[3], 128);   // الفهرس 0 مع شفافية
    CHECK_EQ((int)im.rgba[4 + 1], 255); CHECK_EQ((int)im.rgba[4 + 3], 255);
    CHECK_EQ((int)im.rgba[8 + 2], 255); CHECK_EQ((int)im.rgba[12], 9);
}
TEST(png_gray_1bit) {
    ImageRGBA im; CHECK(dec(encode(8, 1, 1, 0, {0b10100000}, 1), im));
    CHECK_EQ((int)im.rgba[0], 255); CHECK_EQ((int)im.rgba[4], 0); CHECK_EQ((int)im.rgba[8], 255);
}
TEST(png_16bit_reduced_to_8) {
    ImageRGBA im; CHECK(dec(encode(1, 1, 16, 2, {0xFF, 0xFF, 0x80, 0x00, 0x00, 0x00}, 6), im));
    CHECK_EQ((int)im.rgba[0], 255); CHECK_EQ((int)im.rgba[1], 128); CHECK_EQ((int)im.rgba[2], 0);
}
TEST(png_rejects_interlaced_with_clear_message) {
    ImageRGBA im; std::string e; CHECK(!dec(encode(1, 1, 8, 6, {1, 2, 3, 4}, 4, {}, {}, 0, true), im, &e)); CHECK(!e.empty());
}
TEST(png_rejects_bad_crc_truncated_garbage_and_huge) {
    ImageRGBA im; std::string e;
    CHECK(!dec(encode(1, 1, 8, 6, {1, 2, 3, 4}, 4, {}, {}, 0, false, true), im, &e));
    auto good = encode(2, 2, 8, 6, std::vector<uint8_t>(16, 5), 4);
    for (size_t cut : {size_t(0), size_t(8), size_t(20), good.size() / 2, good.size() - 5}) {
        std::vector<uint8_t> t(good.begin(), good.begin() + cut); CHECK(!dec(t, im));
    }
    std::vector<uint8_t> junk(200, 0x41); CHECK(!dec(junk, im));
    // أبعاد هائلة في IHDR مع بيانات قليلة: يجب الرفض دون تخصيص ذاكرة ضخمة
    std::vector<uint8_t> o = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A}, ihdr;
    testpng::be32(ihdr, 60000); testpng::be32(ihdr, 60000); for (uint8_t b : {8, 6, 0, 0, 0}) ihdr.push_back(b);
    testpng::chunk(o, "IHDR", ihdr); testpng::chunk(o, "IEND", {});
    CHECK(!dec(o, im, &e)); CHECK(!e.empty());
}
TEST(png_bad_filter_type_rejected) {
    auto png = encode(1, 1, 8, 6, {1, 2, 3, 4}, 4, {}, {}, 0);
    // استبدال بيانات IDAT بتيار يحتوي مرشّحاً = 9
    std::vector<uint8_t> filt = {9, 1, 2, 3, 4}; uLongf cl = compressBound(5); std::vector<uint8_t> comp(cl); compress(comp.data(), &cl, filt.data(), 5); comp.resize(cl);
    std::vector<uint8_t> o = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A}, ihdr; testpng::be32(ihdr, 1); testpng::be32(ihdr, 1);
    for (uint8_t b : {8, 6, 0, 0, 0}) ihdr.push_back(b);
    testpng::chunk(o, "IHDR", ihdr); testpng::chunk(o, "IDAT", comp); testpng::chunk(o, "IEND", {});
    ImageRGBA im; CHECK(!dec(o, im)); (void)png;
}
TEST(tga_uncompressed_bgr_and_rle_and_origin) {
    // 2x1 غير مضغوط 24 بت، أصل أسفل-يسار
    std::vector<uint8_t> t(18, 0); t[2] = 2; t[12] = 2; t[14] = 1; t[16] = 24; t[17] = 0;
    for (uint8_t b : {1, 2, 3, 4, 5, 6}) t.push_back(b);   // BGR
    ImageRGBA im; CHECK(dec(t, im)); CHECK_EQ(im.w, 2); CHECK_EQ((int)im.rgba[0], 3); CHECK_EQ((int)im.rgba[2], 1); CHECK_EQ((int)im.rgba[4], 6);
    // 2x2 RLE 32 بت بحزمة تكرار 4 بكسلات
    std::vector<uint8_t> r(18, 0); r[2] = 10; r[12] = 2; r[14] = 2; r[16] = 32; r[17] = 0x28;  // أعلى-يسار + 8 بت ألفا
    r.push_back(0x80 | 3); for (uint8_t b : {10, 20, 30, 200}) r.push_back(b);
    CHECK(dec(r, im)); CHECK_EQ((int)im.rgba[0], 30); CHECK_EQ((int)im.rgba[1], 20); CHECK_EQ((int)im.rgba[2], 10); CHECK_EQ((int)im.rgba[15], 200);
    // RLE مقطوع
    std::vector<uint8_t> bad = r; bad.pop_back(); CHECK(!dec(bad, im));
}
TEST(bmp_24bit_bottom_up_with_padding_and_32bit) {
    // 1x2، 24 بت: الصف = 3 بايت + 1 حشو
    std::vector<uint8_t> b(54, 0); b[0] = 'B'; b[1] = 'M'; b[10] = 54; b[14] = 40; b[18] = 1; b[22] = 2; b[26] = 1; b[28] = 24;
    for (uint8_t v : {1, 2, 3, 0, 4, 5, 6, 0}) b.push_back(v);   // الصف السفلي أولاً: BGR (1,2,3) ثم العلوي (4,5,6)
    ImageRGBA im; CHECK(dec(b, im)); CHECK_EQ(im.w, 1); CHECK_EQ(im.h, 2);
    CHECK_EQ((int)im.rgba[0], 6); CHECK_EQ((int)im.rgba[4], 3);   // الصف العلوي أولاً في الناتج
    std::vector<uint8_t> c(54, 0); c[0] = 'B'; c[1] = 'M'; c[10] = 54; c[14] = 40; c[18] = 1; c[22] = 1; c[26] = 1; c[28] = 32;
    for (uint8_t v : {10, 20, 30, 128}) c.push_back(v);
    CHECK(dec(c, im)); CHECK_EQ((int)im.rgba[0], 30); CHECK_EQ((int)im.rgba[3], 128);
    std::vector<uint8_t> t(c.begin(), c.end() - 2); CHECK(!dec(t, im));
}
TEST(decode_unknown_format_message) {
    ImageRGBA im; std::string e; std::vector<uint8_t> jpg = {0xFF, 0xD8, 0xFF, 0xE0, 0, 0};
    CHECK(!dec(jpg, im, &e)); CHECK(e.find("JPEG") != std::string::npos);
}
