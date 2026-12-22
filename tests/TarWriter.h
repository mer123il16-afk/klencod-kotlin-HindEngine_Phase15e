#pragma once
// كاتب tar.gz للاختبارات فقط (يمكنه صنع حزم Unity سليمة وخبيثة).
#include <zlib.h>

#include <cstdio>
#include <filesystem>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

struct TTEntry { std::string name, data; char type = '0'; int64_t declaredSize = -1; };

class TestTar {
public:
    std::vector<TTEntry> entries;
    void add(const std::string& n, const std::string& d, char type = '0') { entries.push_back({n, d, type, -1}); }
    // يضيف مجلد أصل Unity كما يفعل المحرر
    void unityAsset(const std::string& guid, const std::string& pathname, const std::string& data, bool pathnameFirst = false) {
        if (pathnameFirst) add(guid + "/pathname", pathname);
        add(guid + "/asset", data);
        add(guid + "/asset.meta", "fileFormatVersion: 2\nguid: " + guid + "\n");
        if (!pathnameFirst) add(guid + "/pathname", pathname);
    }
    std::string tar() const {
        std::string out;
        for (auto& e : entries) {
            char h[512]; std::memset(h, 0, 512);
            std::snprintf(h, 100, "%s", e.name.c_str());
            std::snprintf(h + 100, 8, "%07o", 0644);
            std::snprintf(h + 124, 12, "%011llo", (unsigned long long)(e.declaredSize >= 0 ? e.declaredSize : (int64_t)e.data.size()));
            h[156] = e.type; std::memcpy(h + 257, "ustar", 5); h[262] = '0'; h[263] = '0';
            std::memset(h + 148, ' ', 8);
            unsigned sum = 0; for (int i = 0; i < 512; ++i) sum += (unsigned char)h[i];
            std::snprintf(h + 148, 8, "%06o", sum); h[154] = 0; h[155] = ' ';
            out.append(h, 512); out += e.data; out.append((512 - e.data.size() % 512) % 512, '\0');
        }
        out.append(1024, '\0');
        return out;
    }
    std::string gz(const std::string& raw) const {
        z_stream z{}; deflateInit2(&z, 6, Z_DEFLATED, 16 + 15, 8, Z_DEFAULT_STRATEGY);
        std::string out(deflateBound(&z, raw.size()) + 64, '\0');
        z.next_in = (Bytef*)raw.data(); z.avail_in = (uInt)raw.size(); z.next_out = (Bytef*)&out[0]; z.avail_out = (uInt)out.size();
        deflate(&z, Z_FINISH); out.resize(z.total_out); deflateEnd(&z); return out;
    }
    std::string bytes() const { return gz(tar()); }
    void save(const std::filesystem::path& p) const { std::ofstream(p, std::ios::binary) << bytes(); }
};
