#include "hind/import/MeshData.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#include <tuple>
#include <unordered_map>

namespace hind {
namespace stdfs = std::filesystem;

// ----------------------------------------------------------------- MeshData
void MeshData::computeBounds(Vec3& mn, Vec3& mx) const {
    mn = {1e30f, 1e30f, 1e30f}; mx = {-1e30f, -1e30f, -1e30f};
    for (size_t i = 0; i + 2 < positions.size(); i += 3) {
        mn.x = std::min(mn.x, positions[i]); mx.x = std::max(mx.x, positions[i]);
        mn.y = std::min(mn.y, positions[i + 1]); mx.y = std::max(mx.y, positions[i + 1]);
        mn.z = std::min(mn.z, positions[i + 2]); mx.z = std::max(mx.z, positions[i + 2]);
    }
    if (positions.empty()) mn = mx = {0, 0, 0};
}

void MeshData::generateFlatNormalsIfMissing() {
    if (!normals.empty() || indices.empty()) return;
    std::vector<float> np, nu;
    std::vector<uint32_t> ni;
    bool hasUv = uvs.size() / 2 == vertexCount() && !uvs.empty();
    for (size_t t = 0; t + 2 < indices.size(); t += 3) {
        Vec3 p[3];
        for (int k = 0; k < 3; ++k) { size_t v = indices[t + k]; p[k] = {positions[v * 3], positions[v * 3 + 1], positions[v * 3 + 2]}; }
        Vec3 n = (p[1] - p[0]).cross(p[2] - p[0]).normalized();
        for (int k = 0; k < 3; ++k) {
            size_t v = indices[t + k];
            np.insert(np.end(), {p[k].x, p[k].y, p[k].z});
            normals.insert(normals.end(), {n.x, n.y, n.z});
            if (hasUv) nu.insert(nu.end(), {uvs[v * 2], uvs[v * 2 + 1]});
            ni.push_back(static_cast<uint32_t>(ni.size()));
        }
    }
    positions = std::move(np);
    if (hasUv) uvs = std::move(nu);
    indices = std::move(ni);
}

bool MeshData::validate(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (positions.size() % 3) return bad("عدد إحداثيات المواضع غير صحيح");
    size_t vc = vertexCount();
    if (vc > kMaxVertices || indices.size() > kMaxIndices) return bad("المجسم يتجاوز الحد المسموح من الرؤوس");
    if (!normals.empty() && normals.size() != positions.size()) return bad("عدد normals لا يطابق الرؤوس");
    if (!uvs.empty() && uvs.size() != vc * 2) return bad("عدد UV لا يطابق الرؤوس");
    if (indices.size() % 3) return bad("عدد الفهارس ليس من مضاعفات 3");
    for (uint32_t i : indices) if (i >= vc) return bad("فهرس رأس خارج المدى");
    for (float f : positions) if (!std::isfinite(f)) return bad("إحداثيات غير منتهية (NaN/Inf)");
    return true;
}

size_t ModelData::totalVertices() const { size_t n = 0; for (auto& m : meshes) n += m.vertexCount(); return n; }
size_t ModelData::totalTriangles() const { size_t n = 0; for (auto& m : meshes) n += m.triangleCount(); return n; }

static Json vecJ(const Vec3& v) { Json a = Json::array(); a.push(Json(v.x)); a.push(Json(v.y)); a.push(Json(v.z)); return a; }

Json ModelData::info() const {
    Json j = Json::object();
    j.set("meshes", Json(static_cast<int>(meshes.size())));
    j.set("vertices", Json(static_cast<uint64_t>(totalVertices())));
    j.set("triangles", Json(static_cast<uint64_t>(totalTriangles())));
    j.set("materials", Json(static_cast<int>(materials.size())));
    j.set("nodes", Json(nodes));
    j.set("animations", Json(animations));
    j.set("skins", Json(skins));
    j.set("partial", Json(partial));
    Vec3 mn{1e30f, 1e30f, 1e30f}, mx{-1e30f, -1e30f, -1e30f};
    for (auto& m : meshes) {
        Vec3 a, b; m.computeBounds(a, b);
        if (m.positions.empty()) continue;
        mn = {std::min(mn.x, a.x), std::min(mn.y, a.y), std::min(mn.z, a.z)};
        mx = {std::max(mx.x, b.x), std::max(mx.y, b.y), std::max(mx.z, b.z)};
    }
    if (meshes.empty()) mn = mx = {0, 0, 0};
    Json bounds = Json::object();
    bounds.set("min", vecJ(mn)); bounds.set("max", vecJ(mx));
    j.set("bounds", std::move(bounds));
    Json refs = Json::array();
    for (auto& r : externalRefs) refs.push(Json(r));
    j.set("externalRefs", std::move(refs));
    Json w = Json::array();
    for (auto& s : warnings) w.push(Json(s));
    j.set("warnings", std::move(w));
    return j;
}

namespace {

constexpr size_t kMaxModelFile = 512ull * 1024 * 1024;

bool readAll(const stdfs::path& p, std::string& out, std::string* err) { return fs::readFile(p, out, err, kMaxModelFile); }

struct Cursor {
    const char* p; const char* e;
    void skipWs() { while (p < e && (*p == ' ' || *p == '\t' || *p == '\r')) ++p; }
    bool atEnd() { skipWs(); return p >= e; }
    bool readFloat(float& v) {
        skipWs();
        if (p >= e) return false;
        char* end = nullptr;
        // strtof يتطلب نهاية C-string؛ النص مضمون بحرف '\n' أو '\0' بعد السطر لأننا نعمل على نسخة std::string
        v = std::strtof(p, &end);
        if (end == p || end > e) return false;
        p = end;
        return std::isfinite(v);
    }
};

void addRef(ModelData& m, const std::string& rel) {
    if (!fs::isSafeRelativePath(rel)) { m.warnings.push_back("مرجع بمسار غير آمن تم تجاهله: " + rel.substr(0, 80)); m.partial = true; return; }
    if (std::find(m.externalRefs.begin(), m.externalRefs.end(), rel) == m.externalRefs.end()) m.externalRefs.push_back(rel);
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

}  // namespace

// ------------------------------------------------------------------ OBJ
Result loadObj(const stdfs::path& path, ModelData& out) {
    out = ModelData();
    std::string txt, err;
    if (!readAll(path, txt, &err)) return Result::Fail(err);
    std::vector<float> v, vt, vn;
    MeshData mesh;
    mesh.name = path.stem().string();
    std::map<std::tuple<long, long, long>, uint32_t> remap;
    bool anyUv = false, anyN = false;
    std::vector<std::string> mats;
    int curMat = -1;
    size_t lineNo = 0, skippedFaces = 0;
    std::istringstream in(txt);
    std::string line;
    while (std::getline(in, line)) {
        ++lineNo;
        size_t hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        std::string t = trim(line);
        if (t.empty()) continue;
        std::string tagS = t.substr(0, t.find_first_of(" \t"));
        std::string rest = t.size() > tagS.size() ? trim(t.substr(tagS.size())) : "";
        auto fail = [&](const std::string& m) { return Result::Fail("OBJ سطر " + std::to_string(lineNo) + ": " + m); };
        if (tagS == "v" || tagS == "vn" || tagS == "vt") {
            Cursor c{rest.c_str(), rest.c_str() + rest.size()};
            float a, b = 0, d = 0;
            if (!c.readFloat(a)) return fail("رقم غير صالح");
            int need = tagS == "vt" ? 1 : 2;
            if (!c.readFloat(b) && need >= 1 && tagS != "vt") return fail("إحداثيات ناقصة");
            if (tagS != "vt") { if (!c.readFloat(d)) return fail("إحداثيات ناقصة"); }
            auto& dst = tagS == "v" ? v : (tagS == "vn" ? vn : vt);
            if (tagS == "vt") { dst.push_back(a); dst.push_back(b); }
            else { dst.push_back(a); dst.push_back(b); dst.push_back(d); }
            if (v.size() / 3 > kMaxVertices) return fail("عدد الرؤوس يتجاوز الحد المسموح");
        } else if (tagS == "f") {
            std::vector<uint32_t> face;
            std::istringstream fs(rest);
            std::string tok;
            while (fs >> tok) {
                long idx[3] = {0, 0, 0};
                int part = 0;
                size_t s = 0;
                while (part < 3) {
                    size_t sl = tok.find('/', s);
                    std::string seg = tok.substr(s, sl == std::string::npos ? std::string::npos : sl - s);
                    if (!seg.empty()) {
                        char* end = nullptr;
                        idx[part] = std::strtol(seg.c_str(), &end, 10);
                        if (*end != '\0' || idx[part] == 0) return fail("فهرس وجه غير صالح: " + tok);
                    }
                    ++part;
                    if (sl == std::string::npos) break;
                    s = sl + 1;
                }
                auto resolve = [&](long i, size_t count, const char*, long& r) -> bool {
                    if (i == 0) { r = 0; return true; }
                    long n = i > 0 ? i : static_cast<long>(count) + i + 1;
                    if (n < 1 || static_cast<size_t>(n) > count) return false;
                    r = n;
                    return true;
                };
                long pv, pt, pn;
                if (!resolve(idx[0], v.size() / 3, "v", pv) || pv == 0) return fail("فهرس رأس خارج المدى");
                if (!resolve(idx[1], vt.size() / 2, "vt", pt)) return fail("فهرس UV خارج المدى");
                if (!resolve(idx[2], vn.size() / 3, "vn", pn)) return fail("فهرس normal خارج المدى");
                auto key = std::make_tuple(pv, pt, pn);
                auto it = remap.find(key);
                if (it == remap.end()) {
                    uint32_t ni = static_cast<uint32_t>(mesh.positions.size() / 3);
                    mesh.positions.insert(mesh.positions.end(), {v[(pv - 1) * 3], v[(pv - 1) * 3 + 1], v[(pv - 1) * 3 + 2]});
                    if (pt) { anyUv = true; mesh.uvs.insert(mesh.uvs.end(), {vt[(pt - 1) * 2], vt[(pt - 1) * 2 + 1]}); }
                    else mesh.uvs.insert(mesh.uvs.end(), {0.f, 0.f});
                    if (pn) { anyN = true; mesh.normals.insert(mesh.normals.end(), {vn[(pn - 1) * 3], vn[(pn - 1) * 3 + 1], vn[(pn - 1) * 3 + 2]}); }
                    else mesh.normals.insert(mesh.normals.end(), {0.f, 0.f, 0.f});
                    it = remap.emplace(key, ni).first;
                }
                face.push_back(it->second);
            }
            if (face.size() < 3) { ++skippedFaces; continue; }
            for (size_t k = 1; k + 1 < face.size(); ++k) {  // مروحة
                mesh.indices.push_back(face[0]); mesh.indices.push_back(face[k]); mesh.indices.push_back(face[k + 1]);
            }
            if (mesh.indices.size() > kMaxIndices) return fail("عدد المثلثات يتجاوز الحد المسموح");
        } else if (tagS == "mtllib") {
            addRef(out, rest);
        } else if (tagS == "usemtl") {
            auto it = std::find(mats.begin(), mats.end(), rest);
            if (it == mats.end()) { mats.push_back(rest); curMat = static_cast<int>(mats.size()) - 1; }
            else curMat = static_cast<int>(it - mats.begin());
            mesh.material = curMat;  // مادة واحدة لكل ملف في هذه المرحلة
        }
    }
    if (mesh.indices.empty()) return Result::Fail("ملف OBJ لا يحتوي أي وجوه صالحة");
    if (!anyUv) mesh.uvs.clear();
    if (!anyN) mesh.normals.clear();
    else {  // رؤوس بلا normal تحصل على اتجاه الوجه التقريبي: نعيد توحيد الصفرية
        for (size_t i = 0; i + 2 < mesh.normals.size(); i += 3)
            if (mesh.normals[i] == 0 && mesh.normals[i + 1] == 0 && mesh.normals[i + 2] == 0) mesh.normals[i + 1] = 1;
    }
    if (skippedFaces) out.warnings.push_back("تم تجاهل " + std::to_string(skippedFaces) + " وجه غير صالح (أقل من 3 رؤوس)");
    if (mats.size() > 1) { out.warnings.push_back("OBJ يستخدم أكثر من مادة؛ تُحفظ المادة الأخيرة فقط في هذه المرحلة"); out.partial = true; }
    for (auto& m : mats) { ModelMaterial mm; mm.name = m; out.materials.push_back(mm); }
    if (mesh.normals.empty()) mesh.generateFlatNormalsIfMissing();
    if (!mesh.validate(&err)) return Result::Fail("OBJ غير صالح: " + err);
    out.meshes.push_back(std::move(mesh));
    ModelInstance inst; inst.name = path.stem().string(); inst.mesh = 0;
    out.instances.push_back(inst);
    out.nodes = 1;
    return Result::Ok();
}

// ------------------------------------------------------------------ STL
Result loadStl(const stdfs::path& path, ModelData& out) {
    out = ModelData();
    std::string data, err;
    if (!readAll(path, data, &err)) return Result::Fail(err);
    MeshData mesh;
    mesh.name = path.stem().string();
    bool binary = false;
    if (data.size() >= 84) {
        uint32_t n;
        std::memcpy(&n, data.data() + 80, 4);
        binary = static_cast<uint64_t>(84) + static_cast<uint64_t>(n) * 50 == data.size();
    }
    if (binary) {
        uint32_t n;
        std::memcpy(&n, data.data() + 80, 4);
        if (n == 0) return Result::Fail("ملف STL لا يحتوي مثلثات");
        if (static_cast<uint64_t>(n) * 3 > kMaxVertices) return Result::Fail("عدد المثلثات يتجاوز الحد المسموح");
        mesh.positions.reserve(static_cast<size_t>(n) * 9);
        for (uint32_t i = 0; i < n; ++i) {
            float f[12];
            std::memcpy(f, data.data() + 84 + static_cast<size_t>(i) * 50, 48);
            for (int k = 0; k < 3; ++k) {
                mesh.normals.insert(mesh.normals.end(), {f[0], f[1], f[2]});
                mesh.positions.insert(mesh.positions.end(), {f[3 + k * 3], f[4 + k * 3], f[5 + k * 3]});
                mesh.indices.push_back(static_cast<uint32_t>(mesh.indices.size()));
            }
        }
    } else {
        if (data.compare(0, 5, "solid") != 0 || data.find("facet") == std::string::npos)
            return Result::Fail("ملف STL تالف: ليس ثنائياً صالحاً ولا نصياً");
        std::istringstream in(data);
        std::string tok;
        float nrm[3] = {0, 0, 1};
        int vcount = 0;
        while (in >> tok) {
            if (tok == "normal") { if (!(in >> nrm[0] >> nrm[1] >> nrm[2])) return Result::Fail("STL: normal غير صالح"); }
            else if (tok == "vertex") {
                float x, y, z;
                if (!(in >> x >> y >> z) || !std::isfinite(x + y + z)) return Result::Fail("STL: رأس غير صالح");
                mesh.positions.insert(mesh.positions.end(), {x, y, z});
                mesh.normals.insert(mesh.normals.end(), {nrm[0], nrm[1], nrm[2]});
                mesh.indices.push_back(static_cast<uint32_t>(mesh.indices.size()));
                ++vcount;
                if (mesh.positions.size() / 3 > kMaxVertices) return Result::Fail("عدد الرؤوس يتجاوز الحد المسموح");
            }
        }
        if (mesh.indices.empty() || mesh.indices.size() % 3) return Result::Fail("STL: عدد الرؤوس ليس من مضاعفات 3");
    }
    if (!mesh.validate(&err)) return Result::Fail("STL غير صالح: " + err);
    out.meshes.push_back(std::move(mesh));
    ModelInstance inst; inst.name = path.stem().string(); inst.mesh = 0;
    out.instances.push_back(inst);
    out.nodes = 1;
    return Result::Ok();
}

// ------------------------------------------------------------------ PLY
namespace {
struct PlyProp { std::string name, type, countType; bool list = false; };
struct PlyElem { std::string name; size_t count = 0; std::vector<PlyProp> props; };

int plyTypeSize(const std::string& t) {
    if (t == "char" || t == "uchar" || t == "int8" || t == "uint8") return 1;
    if (t == "short" || t == "ushort" || t == "int16" || t == "uint16") return 2;
    if (t == "int" || t == "uint" || t == "float" || t == "int32" || t == "uint32" || t == "float32") return 4;
    if (t == "double" || t == "float64") return 8;
    return 0;
}
double plyDecode(const unsigned char* p, const std::string& t, bool bigEndian) {
    unsigned char b[8];
    int n = plyTypeSize(t);
    for (int i = 0; i < n; ++i) b[i] = bigEndian ? p[n - 1 - i] : p[i];
    if (t == "char" || t == "int8") { int8_t v; std::memcpy(&v, b, 1); return v; }
    if (t == "uchar" || t == "uint8") return b[0];
    if (t == "short" || t == "int16") { int16_t v; std::memcpy(&v, b, 2); return v; }
    if (t == "ushort" || t == "uint16") { uint16_t v; std::memcpy(&v, b, 2); return v; }
    if (t == "int" || t == "int32") { int32_t v; std::memcpy(&v, b, 4); return v; }
    if (t == "uint" || t == "uint32") { uint32_t v; std::memcpy(&v, b, 4); return v; }
    if (t == "float" || t == "float32") { float v; std::memcpy(&v, b, 4); return v; }
    double v; std::memcpy(&v, b, 8); return v;
}
}  // namespace

Result loadPly(const stdfs::path& path, ModelData& out) {
    out = ModelData();
    std::string data, err;
    if (!readAll(path, data, &err)) return Result::Fail(err);
    size_t hdrEnd = data.find("end_header");
    if (data.compare(0, 3, "ply") != 0 || hdrEnd == std::string::npos) return Result::Fail("ملف PLY تالف: الترويسة غير صالحة");
    size_t bodyStart = data.find('\n', hdrEnd);
    if (bodyStart == std::string::npos) return Result::Fail("ملف PLY تالف");
    ++bodyStart;
    std::istringstream hs(data.substr(0, hdrEnd));
    std::string line, format;
    std::vector<PlyElem> elems;
    while (std::getline(hs, line)) {
        std::istringstream ls(line);
        std::string k;
        ls >> k;
        if (k == "format") ls >> format;
        else if (k == "element") { PlyElem e; ls >> e.name >> e.count; elems.push_back(e); }
        else if (k == "property") {
            if (elems.empty()) return Result::Fail("PLY: خاصية قبل أي عنصر");
            PlyProp p;
            std::string a;
            ls >> a;
            if (a == "list") { p.list = true; ls >> p.countType >> p.type >> p.name; if (!plyTypeSize(p.countType) || !plyTypeSize(p.type)) return Result::Fail("PLY: نوع غير معروف"); }
            else { p.type = a; ls >> p.name; if (!plyTypeSize(p.type)) return Result::Fail("PLY: نوع غير معروف: " + a); }
            elems.back().props.push_back(p);
        }
    }
    bool ascii = format == "ascii", be = format == "binary_big_endian";
    if (!ascii && !be && format != "binary_little_endian") return Result::Fail("PLY: صيغة غير مدعومة: " + format);

    MeshData mesh;
    mesh.name = path.stem().string();
    const unsigned char* bin = reinterpret_cast<const unsigned char*>(data.data()) + bodyStart;
    size_t binLeft = data.size() - bodyStart;
    std::istringstream as(ascii ? data.substr(bodyStart) : std::string());
    bool haveV = false;
    bool hasN = false, hasUv = false;
    for (auto& e : elems) {
        if (e.count > kMaxVertices) return Result::Fail("PLY: عدد العناصر يتجاوز الحد المسموح");
        for (size_t i = 0; i < e.count; ++i) {
            double x = 0, y = 0, z = 0, nx = 0, ny = 0, nz = 0, u = 0, v = 0;
            std::vector<uint32_t> face;
            for (auto& p : e.props) {
                auto readVal = [&](const std::string& type, double& val) -> bool {
                    if (ascii) return static_cast<bool>(as >> val);
                    int n = plyTypeSize(type);
                    if (binLeft < static_cast<size_t>(n)) return false;
                    val = plyDecode(bin, type, be);
                    bin += n; binLeft -= n;
                    return true;
                };
                if (p.list) {
                    double cnt;
                    if (!readVal(p.countType, cnt) || cnt < 0 || cnt > 1024) return Result::Fail("PLY: قائمة تالفة");
                    for (int k = 0; k < static_cast<int>(cnt); ++k) {
                        double idx;
                        if (!readVal(p.type, idx)) return Result::Fail("PLY: بيانات ناقصة");
                        if (e.name == "face" && (p.name == "vertex_indices" || p.name == "vertex_index")) {
                            if (idx < 0) return Result::Fail("PLY: فهرس سالب");
                            face.push_back(static_cast<uint32_t>(idx));
                        }
                    }
                } else {
                    double val;
                    if (!readVal(p.type, val)) return Result::Fail("PLY: بيانات ناقصة");
                    if (e.name == "vertex") {
                        if (p.name == "x") x = val; else if (p.name == "y") y = val; else if (p.name == "z") z = val;
                        else if (p.name == "nx") { nx = val; hasN = true; } else if (p.name == "ny") ny = val; else if (p.name == "nz") nz = val;
                        else if (p.name == "u" || p.name == "s" || p.name == "texture_u") { u = val; hasUv = true; }
                        else if (p.name == "v" || p.name == "t" || p.name == "texture_v") v = val;
                    }
                }
            }
            if (e.name == "vertex") {
                haveV = true;
                if (!std::isfinite(x + y + z)) return Result::Fail("PLY: إحداثيات غير منتهية");
                mesh.positions.insert(mesh.positions.end(), {float(x), float(y), float(z)});
                mesh.normals.insert(mesh.normals.end(), {float(nx), float(ny), float(nz)});
                mesh.uvs.insert(mesh.uvs.end(), {float(u), float(v)});
            } else if (e.name == "face") {
                if (face.size() < 3) continue;
                for (size_t k = 1; k + 1 < face.size(); ++k) {
                    mesh.indices.push_back(face[0]); mesh.indices.push_back(face[k]); mesh.indices.push_back(face[k + 1]);
                }
                if (mesh.indices.size() > kMaxIndices) return Result::Fail("PLY: عدد المثلثات يتجاوز الحد المسموح");
            }
        }
    }
    if (!haveV) return Result::Fail("PLY لا يحتوي عنصر vertex");
    if (mesh.indices.empty()) return Result::Fail("PLY لا يحتوي وجوهاً (سحابة نقاط غير مدعومة)");
    if (!hasN) mesh.normals.clear();
    if (!hasUv) mesh.uvs.clear();
    if (!mesh.validate(&err)) return Result::Fail("PLY غير صالح: " + err);
    mesh.generateFlatNormalsIfMissing();
    out.meshes.push_back(std::move(mesh));
    ModelInstance inst; inst.name = path.stem().string(); inst.mesh = 0;
    out.instances.push_back(inst);
    out.nodes = 1;
    return Result::Ok();
}

// ------------------------------------------------------------ glTF / GLB
namespace {

bool b64decode(const std::string& in, std::string& out) {
    static int8_t T[256];
    static bool init = false;
    if (!init) {
        std::memset(T, -1, sizeof(T));
        const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i) T[static_cast<unsigned char>(a[i])] = static_cast<int8_t>(i);
        init = true;
    }
    uint32_t acc = 0; int bits = 0;
    out.clear();
    out.reserve(in.size() * 3 / 4);
    size_t pad = 0;
    for (unsigned char c : in) {
        if (c == '=') { ++pad; continue; }
        if (pad || T[c] < 0) return false;
        acc = (acc << 6) | static_cast<uint32_t>(T[c]);
        bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back(static_cast<char>((acc >> bits) & 0xFF)); }
    }
    return true;
}

struct Gltf {
    Json doc;
    std::vector<std::string> buffers;
    stdfs::path dir;
};

int compSize(int ct) {
    switch (ct) { case 5120: case 5121: return 1; case 5122: case 5123: return 2; case 5125: case 5126: return 4; default: return 0; }
}
int typeComps(const std::string& t) {
    if (t == "SCALAR") return 1;
    if (t == "VEC2") return 2;
    if (t == "VEC3") return 3;
    if (t == "VEC4") return 4;
    return 0;
}

// يقرأ accessor إلى قيم float (مع تطبيع الأعداد الصحيحة إن طُلب) أو uint32 للفهارس
bool readAccessor(const Gltf& g, int ai, std::vector<double>& vals, int& nComp, std::string& err, bool indexMode = false) {
    const Json& accs = g.doc.at("accessors");
    if (ai < 0 || static_cast<size_t>(ai) >= accs.size()) { err = "accessor غير موجود"; return false; }
    const Json& a = accs[ai];
    if (a.has("sparse")) { err = "accessor متفرق (sparse) غير مدعوم"; return false; }
    int ct = a.at("componentType").asInt(0), cs = compSize(ct);
    nComp = typeComps(a.at("type").asString());
    double countD = a.at("count").asNumber(-1);
    if (!cs || !nComp || countD < 0 || countD > static_cast<double>(kMaxIndices)) { err = "accessor غير صالح"; return false; }
    size_t count = static_cast<size_t>(countD);
    bool normalized = a.at("normalized").asBool(false);
    if (!a.has("bufferView")) { vals.assign(count * nComp, 0.0); return true; }
    int bvi = a.at("bufferView").asInt(-1);
    const Json& views = g.doc.at("bufferViews");
    if (bvi < 0 || static_cast<size_t>(bvi) >= views.size()) { err = "bufferView غير موجود"; return false; }
    const Json& bv = views[bvi];
    int bi = bv.at("buffer").asInt(-1);
    if (bi < 0 || static_cast<size_t>(bi) >= g.buffers.size()) { err = "buffer غير موجود"; return false; }
    const std::string& buf = g.buffers[bi];
    uint64_t vOff = static_cast<uint64_t>(bv.at("byteOffset").asNumber(0)), vLen = static_cast<uint64_t>(bv.at("byteLength").asNumber(0));
    if (vOff + vLen > buf.size()) { err = "bufferView يتجاوز حدود البيانات"; return false; }
    uint64_t stride = static_cast<uint64_t>(bv.at("byteStride").asNumber(0));
    uint64_t elem = static_cast<uint64_t>(cs) * nComp;
    if (stride == 0) stride = elem;
    if (stride < elem) { err = "byteStride غير صالح"; return false; }
    uint64_t aOff = static_cast<uint64_t>(a.at("byteOffset").asNumber(0));
    if (count > 0 && aOff + (count - 1) * stride + elem > vLen) { err = "accessor يتجاوز حدود bufferView"; return false; }
    vals.resize(count * nComp);
    const unsigned char* base = reinterpret_cast<const unsigned char*>(buf.data()) + vOff + aOff;
    for (size_t i = 0; i < count; ++i)
        for (int c = 0; c < nComp; ++c) {
            const unsigned char* p = base + i * stride + static_cast<size_t>(c) * cs;
            double v = 0;
            switch (ct) {
                case 5120: { int8_t x; std::memcpy(&x, p, 1); v = normalized ? std::max(x / 127.0, -1.0) : x; break; }
                case 5121: { v = normalized ? p[0] / 255.0 : p[0]; break; }
                case 5122: { int16_t x; std::memcpy(&x, p, 2); v = normalized ? std::max(x / 32767.0, -1.0) : x; break; }
                case 5123: { uint16_t x; std::memcpy(&x, p, 2); v = normalized ? x / 65535.0 : x; break; }
                case 5125: { uint32_t x; std::memcpy(&x, p, 4); v = x; break; }
                case 5126: { float x; std::memcpy(&x, p, 4); v = x; break; }
            }
            if (!std::isfinite(v)) { err = "قيمة غير منتهية في accessor"; return false; }
            vals[i * nComp + c] = v;
        }
    (void)indexMode;
    return true;
}

Mat4 nodeLocal(const Json& n) {
    if (n.has("matrix") && n.at("matrix").size() == 16) {
        Mat4 m;
        for (int i = 0; i < 16; ++i) m.m[i] = n.at("matrix")[i].asFloat();
        return m;
    }
    Vec3 t(0, 0, 0), s(1, 1, 1);
    Quat r;
    const Json& tj = n.at("translation"); const Json& sj = n.at("scale"); const Json& rj = n.at("rotation");
    if (tj.size() == 3) t = {tj[0].asFloat(), tj[1].asFloat(), tj[2].asFloat()};
    if (sj.size() == 3) s = {sj[0].asFloat(), sj[1].asFloat(), sj[2].asFloat()};
    if (rj.size() == 4) r = Quat(rj[0].asFloat(), rj[1].asFloat(), rj[2].asFloat(), rj[3].asFloat());
    return Mat4::trs(t, r, s);
}

}  // namespace

Result loadGltf(const stdfs::path& path, ModelData& out) {
    out = ModelData();
    std::string raw, err;
    if (!readAll(path, raw, &err)) return Result::Fail(err);
    Gltf g;
    g.dir = path.parent_path();
    std::string jsonText, glbBin;
    bool isGlb = raw.size() >= 4 && raw.compare(0, 4, "glTF") == 0;
    if (isGlb) {
        if (raw.size() < 20) return Result::Fail("GLB تالف: ملف صغير جداً");
        auto u32 = [&](size_t o) { uint32_t v; std::memcpy(&v, raw.data() + o, 4); return v; };
        if (u32(4) != 2) return Result::Fail("إصدار GLB غير مدعوم (المطلوب 2)");
        if (u32(8) != raw.size()) return Result::Fail("GLB تالف: الطول المعلن لا يطابق حجم الملف (ملف مقطوع؟)");
        size_t pos = 12;
        bool haveJson = false;
        while (pos + 8 <= raw.size()) {
            uint32_t len = u32(pos), type = u32(pos + 4);
            pos += 8;
            if (len > raw.size() - pos) return Result::Fail("GLB تالف: جزء يتجاوز حجم الملف");
            if (type == 0x4E4F534A && !haveJson) { jsonText.assign(raw, pos, len); haveJson = true; }
            else if (type == 0x004E4942 && glbBin.empty()) glbBin.assign(raw, pos, len);
            pos += (len + 3) & ~3u;
        }
        if (!haveJson) return Result::Fail("GLB تالف: جزء JSON مفقود");
    } else jsonText = raw;
    if (!Json::parse(jsonText, g.doc, &err)) return Result::Fail("glTF تالف (JSON): " + err);
    if (!g.doc.isObject() || g.doc.at("asset").at("version").asString().rfind("2", 0) != 0) return Result::Fail("ملف glTF غير صالح أو إصدار غير مدعوم");

    for (auto& ext : g.doc.at("extensionsRequired").items()) {
        std::string e = ext.asString();
        if (e == "KHR_draco_mesh_compression" || e == "EXT_meshopt_compression" || e == "KHR_texture_basisu")
            return Result::Fail("يتطلب امتداداً غير مدعوم حالياً: " + e + " (أعد تصدير النموذج بدون ضغط)");
        if (e != "KHR_materials_unlit" && e != "KHR_texture_transform" && e != "KHR_mesh_quantization" && e != "KHR_materials_emissive_strength") {
            out.warnings.push_back("امتداد مطلوب غير معروف سيُتجاهل: " + e);
            out.partial = true;
        }
    }

    // البيانات
    const Json& bufs = g.doc.at("buffers");
    for (size_t i = 0; i < bufs.size(); ++i) {
        const Json& b = bufs[i];
        std::string uri = b.at("uri").asString();
        size_t want = static_cast<size_t>(b.at("byteLength").asNumber(0));
        std::string data;
        if (uri.empty()) {
            if (!isGlb || i != 0) return Result::Fail("buffer بلا مصدر بيانات");
            data = glbBin;
        } else if (uri.rfind("data:", 0) == 0) {
            size_t comma = uri.find(',');
            if (comma == std::string::npos || uri.find(";base64") == std::string::npos || !b64decode(uri.substr(comma + 1), data))
                return Result::Fail("buffer مضمّن (base64) غير صالح");
        } else {
            if (!fs::isSafeRelativePath(uri)) return Result::Fail("مرجع buffer بمسار غير آمن: " + uri.substr(0, 80));
            addRef(out, uri);
            auto full = fs::resolveInside(g.dir, uri);
            if (!full || !fs::readFile(*full, data, nullptr, kMaxModelFile))
                return Result::Fail("ملف البيانات الخارجي مفقود أو غير مقروء: " + uri);
        }
        if (data.size() < want) return Result::Fail("buffer أقصر من الطول المعلن (ملف ناقص): " + uri);
        g.buffers.push_back(std::move(data));
    }

    // المواد والخامات
    const Json& images = g.doc.at("images");
    const Json& textures = g.doc.at("textures");
    for (size_t i = 0; i < images.size(); ++i) {
        std::string uri = images[i].at("uri").asString();
        if (!uri.empty() && uri.rfind("data:", 0) != 0) addRef(out, uri);
    }
    for (auto& mj : g.doc.at("materials").items()) {
        ModelMaterial mm;
        mm.name = mj.at("name").asString();
        const Json& pbr = mj.at("pbrMetallicRoughness");
        if (pbr.at("baseColorFactor").size() == 4) for (int k = 0; k < 4; ++k) mm.baseColor[k] = pbr.at("baseColorFactor")[k].asFloat(1);
        mm.metallic = pbr.at("metallicFactor").asFloat(1);
        mm.roughness = pbr.at("roughnessFactor").asFloat(1);
        int ti = pbr.at("baseColorTexture").at("index").asInt(-1);
        if (ti >= 0 && static_cast<size_t>(ti) < textures.size()) {
            int src = textures[ti].at("source").asInt(-1);
            if (src >= 0 && static_cast<size_t>(src) < images.size()) {
                std::string uri = images[src].at("uri").asString();
                if (fs::isSafeRelativePath(uri)) mm.baseColorTexture = uri;
            }
        }
        out.materials.push_back(mm);
    }

    // الشبكات
    std::vector<std::vector<int>> meshIndexMap;  // gltf mesh -> قائمة MeshData
    const Json& meshes = g.doc.at("meshes");
    for (size_t mi = 0; mi < meshes.size(); ++mi) {
        std::vector<int> mapped;
        const Json& prims = meshes[mi].at("primitives");
        for (size_t pi = 0; pi < prims.size(); ++pi) {
            const Json& pr = prims[pi];
            std::string where = "mesh " + std::to_string(mi) + " primitive " + std::to_string(pi) + ": ";
            int mode = pr.at("mode").asInt(4);
            if (mode != 4 && mode != 5 && mode != 6) {
                out.warnings.push_back(where + "نمط رسم غير مدعوم (نقاط/خطوط) تم تجاهله");
                out.partial = true;
                continue;
            }
            if (pr.at("extensions").has("KHR_draco_mesh_compression")) return Result::Fail(where + "ضغط Draco غير مدعوم");
            if (pr.has("targets")) { out.warnings.push_back(where + "morph targets غير مدعومة وتم تجاهلها"); out.partial = true; }
            const Json& at = pr.at("attributes");
            std::vector<double> pos, nor, uv, idx;
            int nc = 0;
            if (!at.has("POSITION") || !readAccessor(g, at.at("POSITION").asInt(-1), pos, nc, err) || nc != 3)
                return Result::Fail(where + (err.empty() ? "POSITION مفقود أو غير صالح" : err));
            MeshData m;
            m.name = meshes[mi].at("name").asString("mesh" + std::to_string(mi)) + (prims.size() > 1 ? "_" + std::to_string(pi) : "");
            m.positions.assign(pos.begin(), pos.end());
            if (at.has("NORMAL")) { if (!readAccessor(g, at.at("NORMAL").asInt(-1), nor, nc, err) || nc != 3 || nor.size() != pos.size()) return Result::Fail(where + (err.empty() ? "NORMAL غير متسق" : err)); m.normals.assign(nor.begin(), nor.end()); }
            if (at.has("TEXCOORD_0")) { if (!readAccessor(g, at.at("TEXCOORD_0").asInt(-1), uv, nc, err) || nc != 2 || uv.size() / 2 != pos.size() / 3) return Result::Fail(where + (err.empty() ? "TEXCOORD_0 غير متسق" : err)); m.uvs.assign(uv.begin(), uv.end()); }
            std::vector<uint32_t> raw32;
            if (pr.has("indices")) {
                if (!readAccessor(g, pr.at("indices").asInt(-1), idx, nc, err, true) || nc != 1) return Result::Fail(where + (err.empty() ? "indices غير صالح" : err));
                raw32.reserve(idx.size());
                for (double d : idx) { if (d < 0 || d >= 4294967295.0) return Result::Fail(where + "فهرس غير صالح"); raw32.push_back(static_cast<uint32_t>(d)); }
            } else {
                for (size_t i = 0; i < pos.size() / 3; ++i) raw32.push_back(static_cast<uint32_t>(i));
            }
            if (mode == 4) m.indices = raw32;
            else if (mode == 5) for (size_t i = 0; i + 2 < raw32.size(); ++i) { if (i % 2) m.indices.insert(m.indices.end(), {raw32[i + 1], raw32[i], raw32[i + 2]}); else m.indices.insert(m.indices.end(), {raw32[i], raw32[i + 1], raw32[i + 2]}); }
            else for (size_t i = 1; i + 1 < raw32.size(); ++i) m.indices.insert(m.indices.end(), {raw32[0], raw32[i], raw32[i + 1]});
            if (m.indices.size() % 3) m.indices.resize(m.indices.size() - m.indices.size() % 3);
            m.material = pr.at("material").asInt(-1);
            if (m.material >= static_cast<int>(out.materials.size())) m.material = -1;
            if (!m.validate(&err)) return Result::Fail(where + err);
            m.generateFlatNormalsIfMissing();
            mapped.push_back(static_cast<int>(out.meshes.size()));
            out.meshes.push_back(std::move(m));
        }
        meshIndexMap.push_back(std::move(mapped));
    }
    if (out.meshes.empty()) return Result::Fail("النموذج لا يحتوي أي شبكات مثلثات قابلة للاستيراد");

    // العقد: تحويلات عالمية لكل عقدة تشير لشبكة
    const Json& nodes = g.doc.at("nodes");
    out.nodes = static_cast<int>(nodes.size());
    out.animations = static_cast<int>(g.doc.at("animations").size());
    out.skins = static_cast<int>(g.doc.at("skins").size());
    std::vector<int> parent(nodes.size(), -1);
    for (size_t i = 0; i < nodes.size(); ++i)
        for (auto& c : nodes[i].at("children").items()) {
            int ci = c.asInt(-1);
            if (ci < 0 || static_cast<size_t>(ci) >= nodes.size()) return Result::Fail("glTF: عقدة ابن غير موجودة");
            if (parent[ci] != -1) return Result::Fail("glTF: عقدة لها أكثر من أب");
            parent[ci] = static_cast<int>(i);
        }
    for (size_t i = 0; i < nodes.size(); ++i) {
        std::vector<int> chain;
        for (int n = static_cast<int>(i); n != -1; n = parent[n]) {
            chain.push_back(n);
            if (chain.size() > nodes.size()) return Result::Fail("glTF: حلقة في تسلسل العقد");
        }
        int mi = nodes[i].at("mesh").asInt(-1);
        if (mi < 0) continue;
        if (static_cast<size_t>(mi) >= meshIndexMap.size()) return Result::Fail("glTF: عقدة تشير لشبكة غير موجودة");
        Mat4 w;
        for (size_t k = chain.size(); k-- > 0;) w = w * nodeLocal(nodes[chain[k]]);
        for (int mesh : meshIndexMap[mi]) {
            ModelInstance inst;
            inst.name = nodes[i].at("name").asString("node" + std::to_string(i));
            inst.mesh = mesh;
            inst.world = w;
            out.instances.push_back(inst);
        }
    }
    if (out.instances.empty())  // ملف بلا عقد: نضع كل شبكة بتحويل الهوية
        for (size_t i = 0; i < out.meshes.size(); ++i) { ModelInstance inst; inst.name = out.meshes[i].name; inst.mesh = static_cast<int>(i); out.instances.push_back(inst); }
    if (out.animations) { out.warnings.push_back("الأنيميشن (" + std::to_string(out.animations) + ") مُعرَّف لكن لم يُحوَّل بعد (المرحلة 8)"); out.partial = true; }
    if (out.skins) { out.warnings.push_back("الهياكل العظمية (" + std::to_string(out.skins) + ") لم تُحوَّل بعد (المرحلة 8)"); out.partial = true; }
    return Result::Ok();
}

// ------------------------------------------------------------------ hmesh
Result writeHmesh(const stdfs::path& p, const MeshData& m) {
    std::string err;
    if (!m.validate(&err)) return Result::Fail("لا يمكن حفظ مجسم غير صالح: " + err);
    std::string b;
    auto put32 = [&](uint32_t v) { b.append(reinterpret_cast<const char*>(&v), 4); };
    b.append("HMSH", 4);
    put32(1);
    put32(static_cast<uint32_t>(m.vertexCount()));
    put32(static_cast<uint32_t>(m.indices.size()));
    put32((m.normals.empty() ? 0 : 1) | (m.uvs.empty() ? 0 : 2));
    b.append(reinterpret_cast<const char*>(m.positions.data()), m.positions.size() * 4);
    b.append(reinterpret_cast<const char*>(m.normals.data()), m.normals.size() * 4);
    b.append(reinterpret_cast<const char*>(m.uvs.data()), m.uvs.size() * 4);
    b.append(reinterpret_cast<const char*>(m.indices.data()), m.indices.size() * 4);
    uint32_t crc = static_cast<uint32_t>(crc32(0L, reinterpret_cast<const Bytef*>(b.data()), static_cast<uInt>(b.size())));
    put32(crc);
    if (!fs::writeFileAtomic(p, b, &err)) return Result::Fail(err);
    return Result::Ok();
}

Result readHmesh(const stdfs::path& p, MeshData& out) {
    std::string b, err;
    if (!fs::readFile(p, b, &err, kMaxModelFile)) return Result::Fail(err);
    if (b.size() < 24 || b.compare(0, 4, "HMSH") != 0) return Result::Fail("ملف مجسم محوَّل تالف");
    auto get32 = [&](size_t o) { uint32_t v; std::memcpy(&v, b.data() + o, 4); return v; };
    if (get32(4) != 1) return Result::Fail("إصدار المجسم المحوَّل غير مدعوم");
    uint64_t vc = get32(8), ic = get32(12), flags = get32(16);
    if (vc > kMaxVertices || ic > kMaxIndices) return Result::Fail("ملف مجسم محوَّل تالف");
    uint64_t need = 20 + vc * 12 + ((flags & 1) ? vc * 12 : 0) + ((flags & 2) ? vc * 8 : 0) + ic * 4 + 4;
    if (need != b.size()) return Result::Fail("ملف مجسم محوَّل تالف (حجم غير متسق)");
    uint32_t crc = static_cast<uint32_t>(crc32(0L, reinterpret_cast<const Bytef*>(b.data()), static_cast<uInt>(b.size() - 4)));
    if (crc != get32(b.size() - 4)) return Result::Fail("ملف مجسم محوَّل تالف (CRC)");
    MeshData m;
    size_t o = 20;
    auto take = [&](std::vector<float>& v, size_t n) { v.resize(n); std::memcpy(v.data(), b.data() + o, n * 4); o += n * 4; };
    take(m.positions, vc * 3);
    if (flags & 1) take(m.normals, vc * 3);
    if (flags & 2) take(m.uvs, vc * 2);
    m.indices.resize(ic);
    std::memcpy(m.indices.data(), b.data() + o, ic * 4);
    if (!m.validate(&err)) return Result::Fail("ملف مجسم محوَّل غير صالح: " + err);
    out = std::move(m);
    return Result::Ok();
}

}  // namespace hind
