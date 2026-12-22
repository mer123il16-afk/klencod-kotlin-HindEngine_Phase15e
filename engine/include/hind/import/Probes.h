#pragma once
#include <string>

#include "hind/FileSystem.h"

namespace hind {

// معلومات وسائط مقروءة من الترويسة فقط (بلا فك ترميز كامل). durationSec < 0 تعني "غير معروفة".
struct MediaInfo {
    std::string format;
    int width = 0, height = 0;
    int channels = 0, sampleRate = 0;
    double durationSec = -1;
};

static constexpr int kMaxImageDim = 16384;

Result probeImage(const std::filesystem::path& p, MediaInfo& out);  // png jpg bmp tga webp
Result probeAudio(const std::filesystem::path& p, MediaInfo& out);  // wav flac ogg mp3

}  // namespace hind
