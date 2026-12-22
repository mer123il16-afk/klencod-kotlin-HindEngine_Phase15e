#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace hind {

// معرّف ثابت 128-بت يُستخدم للأصول وكائنات المشهد.
struct Guid {
    uint64_t hi = 0, lo = 0;

    bool isNull() const { return hi == 0 && lo == 0; }
    bool operator==(const Guid& o) const { return hi == o.hi && lo == o.lo; }
    bool operator!=(const Guid& o) const { return !(*this == o); }
    bool operator<(const Guid& o) const { return hi != o.hi ? hi < o.hi : lo < o.lo; }

    std::string toString() const;                       // 32 خانة hex صغيرة
    static bool parse(std::string_view s, Guid& out);   // يقبل 32 خانة hex فقط
    static Guid generate();                             // عشوائي (غير صفري)
};

}  // namespace hind

namespace std {
template <>
struct hash<hind::Guid> {
    size_t operator()(const hind::Guid& g) const noexcept {
        return static_cast<size_t>(g.hi * 0x9E3779B97F4A7C15ull ^ (g.lo + 0x7F4A7C15ull + (g.hi << 6)));
    }
};
}  // namespace std
