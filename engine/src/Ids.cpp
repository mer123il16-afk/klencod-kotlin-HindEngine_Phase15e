#include "hind/Ids.h"

#include <mutex>
#include <random>

namespace hind {

std::string Guid::toString() const {
    static const char* d = "0123456789abcdef";
    std::string s(32, '0');
    for (int i = 0; i < 16; ++i) {
        s[i] = d[(hi >> (60 - 4 * i)) & 0xF];
        s[16 + i] = d[(lo >> (60 - 4 * i)) & 0xF];
    }
    return s;
}

bool Guid::parse(std::string_view s, Guid& out) {
    if (s.size() != 32) return false;
    uint64_t parts[2] = {0, 0};
    for (int i = 0; i < 32; ++i) {
        char c = s[i];
        uint64_t v;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = 10 + c - 'a';
        else if (c >= 'A' && c <= 'F') v = 10 + c - 'A';
        else return false;
        parts[i / 16] = (parts[i / 16] << 4) | v;
    }
    out.hi = parts[0];
    out.lo = parts[1];
    return true;
}

Guid Guid::generate() {
    static std::mutex m;
    static std::mt19937_64 rng{[] {
        std::random_device rd;
        std::seed_seq seq{rd(), rd(), rd(), rd()};
        return std::mt19937_64(seq);
    }()};
    std::lock_guard<std::mutex> lock(m);
    Guid g;
    do {
        g.hi = rng();
        g.lo = rng();
    } while (g.isNull());
    return g;
}

}  // namespace hind
