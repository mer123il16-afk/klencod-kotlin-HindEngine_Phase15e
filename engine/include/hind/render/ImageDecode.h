#pragma once
// فك صور PNG وTGA وBMP إلى RGBA8 (بدون مكتبات خارجية عدا zlib). JPEG/WebP غير مدعومين بعد.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace hind {

struct ImageRGBA {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;  // الصف الأول = أعلى الصورة
};

static constexpr int kMaxImageDim = 16384;
static constexpr size_t kMaxImagePixels = 64u * 1024u * 1024u;

bool decodeImage(const uint8_t* data, size_t size, ImageRGBA& out, std::string* err);
bool decodeImageFile(const std::filesystem::path& p, ImageRGBA& out, std::string* err);

}  // namespace hind
