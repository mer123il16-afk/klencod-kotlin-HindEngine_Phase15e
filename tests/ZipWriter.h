#pragma once
// كاتب ZIP بسيط للاختبارات فقط: يسمح بصنع أرشيفات سليمة وخبيثة (أسماء خطرة، أحجام كاذبة، CRC خاطئ...).
#include <zlib.h>

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

struct TZEntry {
    std::string name, data;
    bool deflate = false;
    int64_t declaredSize = -1;    // -1 = الحقيقي
    int64_t crcOverride = -1;     // -1 = الصحيح
    uint32_t externalAttr = 0;    // (mode<<16) لرابط رمزي: 0120000<<16
    uint16_t flags = 0;
};

class TestZip {
public:
    std::vector<TZEntry> entries;
    void add(const std::string& n, const std::string& d, bool deflate = false) { TZEntry e; e.name = n; e.data = d; e.deflate = deflate; entries.push_back(e); }

    std::string bytes() const {
        std::string out, cd;
        for (auto& e : entries) {
            std::string comp = e.data;
            uint16_t method = 0;
            if (e.deflate) {
                z_stream z{}; deflateInit2(&z, 9, Z_DEFLATED, -15, 9, Z_DEFAULT_STRATEGY);
                comp.assign(deflateBound(&z, e.data.size()) + 16, '\0');
                z.next_in = (Bytef*)e.data.data(); z.avail_in = (uInt)e.data.size();
                z.next_out = (Bytef*)&comp[0]; z.avail_out = (uInt)comp.size();
                deflate(&z, Z_FINISH); comp.resize(z.total_out); deflateEnd(&z); method = 8;
            }
            uint32_t crc = e.crcOverride >= 0 ? (uint32_t)e.crcOverride : (uint32_t)crc32(0, (const Bytef*)e.data.data(), (uInt)e.data.size());
            uint32_t usize = e.declaredSize >= 0 ? (uint32_t)e.declaredSize : (uint32_t)e.data.size();
            uint32_t off = (uint32_t)out.size();
            out += "PK\x03\x04"; w16(out, 20); w16(out, e.flags); w16(out, method); w16(out, 0); w16(out, 0);
            w32(out, crc); w32(out, (uint32_t)comp.size()); w32(out, usize); w16(out, (uint16_t)e.name.size()); w16(out, 0);
            out += e.name; out += comp;
            cd += "PK\x01\x02"; w16(cd, 0x031E); w16(cd, 20); w16(cd, e.flags); w16(cd, method); w16(cd, 0); w16(cd, 0);
            w32(cd, crc); w32(cd, (uint32_t)comp.size()); w32(cd, usize); w16(cd, (uint16_t)e.name.size());
            w16(cd, 0); w16(cd, 0); w16(cd, 0); w16(cd, 0); w32(cd, e.externalAttr); w32(cd, off); cd += e.name;
        }
        uint32_t cdOff = (uint32_t)out.size();
        out += cd;
        out += "PK\x05\x06"; w16(out, 0); w16(out, 0); w16(out, (uint16_t)entries.size()); w16(out, (uint16_t)entries.size());
        w32(out, (uint32_t)cd.size()); w32(out, cdOff); w16(out, 0);
        return out;
    }
    void save(const std::filesystem::path& p) const { std::ofstream(p, std::ios::binary) << bytes(); }

private:
    static void w16(std::string& s, uint16_t v) { s.push_back(char(v & 255)); s.push_back(char(v >> 8)); }
    static void w32(std::string& s, uint32_t v) { for (int i = 0; i < 4; ++i) s.push_back(char((v >> (8 * i)) & 255)); }
};
