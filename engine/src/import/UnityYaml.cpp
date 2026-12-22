#include "hind/import/UnityYaml.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>

namespace hind {
namespace {

const YNode& nullNode() { static const YNode n; return n; }

struct Ln { int indent; std::string t; int no; };

bool startsWith(const std::string& s, const char* p) { return s.compare(0, std::strlen(p), p) == 0; }
bool isDash(const std::string& t) { return t == "-" || startsWith(t, "- "); }

void appendUtf8(std::string& o, uint32_t cp) {
    if (cp < 0x80) o.push_back(static_cast<char>(cp));
    else if (cp < 0x800) { o.push_back(static_cast<char>(0xC0 | (cp >> 6))); o.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) { o.push_back(static_cast<char>(0xE0 | (cp >> 12))); o.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); o.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
    else { o.push_back(static_cast<char>(0xF0 | (cp >> 18))); o.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F))); o.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); o.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
}

// يقرأ نصاً بين اقتباسين يبدأ عند s[i] (علامة الاقتباس). يعيد false إن لم يُغلق.
bool readQuoted(const std::string& s, size_t& i, std::string& out) {
    char q = s[i++];
    out.clear();
    while (i < s.size()) {
        char c = s[i];
        if (q == '\'') {
            if (c == '\'') { if (i + 1 < s.size() && s[i + 1] == '\'') { out.push_back('\''); i += 2; continue; } ++i; return true; }
            out.push_back(c); ++i;
        } else {
            if (c == '"') { ++i; return true; }
            if (c == '\\' && i + 1 < s.size()) {
                char e = s[i + 1]; i += 2;
                switch (e) {
                    case 'n': out.push_back('\n'); break; case 't': out.push_back('\t'); break; case 'r': out.push_back('\r'); break;
                    case '0': out.push_back('\0'); break; case '"': out.push_back('"'); break; case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'u': case 'U': {
                        size_t n = e == 'u' ? 4 : 8;
                        if (i + n > s.size()) return false;
                        uint32_t cp = static_cast<uint32_t>(std::strtoul(s.substr(i, n).c_str(), nullptr, 16)); i += n;
                        if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                            uint32_t lo = static_cast<uint32_t>(std::strtoul(s.substr(i + 2, 4).c_str(), nullptr, 16));
                            if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6; }
                        }
                        appendUtf8(out, cp); break;
                    }
                    default: out.push_back(e); break;
                }
            } else { out.push_back(c); ++i; }
        }
    }
    return false;
}

// عمق/توازن الأقواس خارج الاقتباس؛ يعيد true إن كان النص متوازناً بالكامل
bool flowBalanced(const std::string& s, bool& badQuote) {
    int depth = 0; badQuote = false;
    for (size_t i = 0; i < s.size();) {
        char c = s[i];
        if (c == '"' || c == '\'') { std::string tmp; size_t j = i; if (!readQuoted(s, j, tmp)) { badQuote = true; return false; } i = j; continue; }
        if (c == '{' || c == '[') ++depth; else if (c == '}' || c == ']') --depth;
        ++i;
    }
    return depth <= 0;
}

struct P {
    std::vector<Ln> L;
    size_t pos = 0;
    std::string err;

    bool fail(const std::string& m, int line) { if (err.empty()) err = "YAML غير صالح (سطر " + std::to_string(line) + "): " + m; return false; }

    // موضع فاصل "key:" في السطر (خارج الاقتباس والأقواس) أو npos
    static size_t keySep(const std::string& t) {
        if (t.empty() || t[0] == '{' || t[0] == '[') return std::string::npos;
        size_t i = 0;
        if (t[0] == '"' || t[0] == '\'') { std::string tmp; if (!readQuoted(t, i, tmp)) return std::string::npos; }
        for (; i < t.size(); ++i) if (t[i] == ':' && (i + 1 == t.size() || t[i + 1] == ' ')) return i;
        return std::string::npos;
    }

    bool parseFlow(const std::string& s, size_t& i, int depth, YNode& out, int line) {
        if (depth > kMaxYamlDepth) return fail("تداخل أعمق من المسموح", line);
        while (i < s.size() && s[i] == ' ') ++i;
        if (i >= s.size()) return fail("قيمة ناقصة", line);
        if (s[i] == '{') {
            ++i; out.kind = YNode::Kind::Map;
            for (;;) {
                while (i < s.size() && s[i] == ' ') ++i;
                if (i >= s.size()) return fail("قوس { غير مغلق", line);
                if (s[i] == '}') { ++i; return true; }
                std::string key;
                if (s[i] == '"' || s[i] == '\'') { if (!readQuoted(s, i, key)) return fail("اقتباس غير مغلق", line); }
                else { size_t st = i; while (i < s.size() && s[i] != ':' && s[i] != ',' && s[i] != '}') ++i; key = s.substr(st, i - st); while (!key.empty() && key.back() == ' ') key.pop_back(); }
                while (i < s.size() && s[i] == ' ') ++i;
                YNode v;
                if (i < s.size() && s[i] == ':') { ++i; if (!parseFlow(s, i, depth + 1, v, line)) return false; }
                out.map.emplace_back(std::move(key), std::move(v));
                while (i < s.size() && s[i] == ' ') ++i;
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == '}') { ++i; return true; }
                return fail("قوس { غير مغلق", line);
            }
        }
        if (s[i] == '[') {
            ++i; out.kind = YNode::Kind::Seq;
            for (;;) {
                while (i < s.size() && s[i] == ' ') ++i;
                if (i >= s.size()) return fail("قوس [ غير مغلق", line);
                if (s[i] == ']') { ++i; return true; }
                YNode v; if (!parseFlow(s, i, depth + 1, v, line)) return false;
                out.seq.push_back(std::move(v));
                while (i < s.size() && s[i] == ' ') ++i;
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == ']') { ++i; return true; }
                return fail("قوس [ غير مغلق", line);
            }
        }
        out.kind = YNode::Kind::Scalar;
        if (s[i] == '"' || s[i] == '\'') { if (!readQuoted(s, i, out.s)) return fail("اقتباس غير مغلق", line); return true; }
        size_t st = i; while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']') ++i;
        out.s = s.substr(st, i - st); while (!out.s.empty() && out.s.back() == ' ') out.s.pop_back();
        return true;
    }

    // قيمة على السطر الحالي (pos عُدّل مسبقاً ليشير لما بعده). تستهلك أسطراً إضافية للاقتباس/الأقواس متعددة الأسطر.
    bool parseInline(std::string text, int line, int depth, YNode& out) {
        if (depth > kMaxYamlDepth) return fail("تداخل أعمق من المسموح", line);
        char c = text[0];
        if (c == '{' || c == '[' || c == '"' || c == '\'') {
            bool bad = false;
            for (int guard = 0; ; ++guard) {
                if (c == '{' || c == '[') { if (flowBalanced(text, bad)) break; }
                else { std::string tmp; size_t j = 0; if (readQuoted(text, j, tmp)) break; }
                if (pos >= L.size() || guard > 100000) return fail(c == '{' || c == '[' ? "قوس غير مغلق" : "اقتباس غير مغلق", line);
                text += ' '; text += L[pos++].t;
            }
            size_t i = 0;
            if (!parseFlow(text, i, depth, out, line)) return false;
            while (i < text.size() && text[i] == ' ') ++i;
            if (i < text.size()) return fail("نص زائد بعد القيمة", line);
            return true;
        }
        out.kind = YNode::Kind::Scalar; out.s = text;
        return true;
    }

    bool parseNode(int indent, int depth, YNode& out) {
        if (depth > kMaxYamlDepth) return fail("تداخل أعمق من المسموح", L[pos].no);
        const std::string& t = L[pos].t;
        if (isDash(t)) return parseSeq(indent, depth, out);
        if (keySep(t) != std::string::npos) return parseMap(indent, depth, out);
        out.kind = YNode::Kind::Scalar; out.s = t; ++pos;
        return true;
    }

    bool parseMap(int indent, int depth, YNode& out) {
        out.kind = YNode::Kind::Map;
        while (pos < L.size()) {
            if (L[pos].indent < indent) break;
            if (L[pos].indent > indent) return fail("إزاحة غير متوقعة", L[pos].no);
            if (isDash(L[pos].t)) break;
            std::string t = L[pos].t; int line = L[pos].no;
            size_t sep = keySep(t);
            if (sep == std::string::npos) return fail("سطر ليس مفتاحاً: " + t.substr(0, 40), line);
            std::string key = t.substr(0, sep);
            if (!key.empty() && (key[0] == '"' || key[0] == '\'')) { size_t i = 0; std::string k2; if (readQuoted(key, i, k2)) key = k2; }
            std::string rest = t.substr(sep + 1);
            size_t a = rest.find_first_not_of(' '); rest = a == std::string::npos ? "" : rest.substr(a);
            ++pos;
            YNode v;
            if (rest.empty()) {
                if (pos < L.size() && L[pos].indent > indent) { if (!parseNode(L[pos].indent, depth + 1, v)) return false; }
                else if (pos < L.size() && L[pos].indent == indent && isDash(L[pos].t)) { if (!parseSeq(indent, depth + 1, v)) return false; }
            } else if (!parseInline(rest, line, depth + 1, v)) return false;
            out.map.emplace_back(std::move(key), std::move(v));
        }
        return true;
    }

    bool parseSeq(int indent, int depth, YNode& out) {
        out.kind = YNode::Kind::Seq;
        while (pos < L.size() && L[pos].indent == indent && isDash(L[pos].t)) {
            std::string t = L[pos].t; int line = L[pos].no;
            size_t a = t.find_first_not_of(' ', 1);
            std::string rest = a == std::string::npos ? "" : t.substr(a);
            YNode v;
            if (rest.empty()) {
                ++pos;
                if (pos < L.size() && L[pos].indent > indent) { if (!parseNode(L[pos].indent, depth + 1, v)) return false; }
            } else if (keySep(rest) != std::string::npos && rest[0] != '"' && rest[0] != '\'') {
                int newIndent = indent + static_cast<int>(a);
                L[pos].indent = newIndent; L[pos].t = rest;
                if (!parseNode(newIndent, depth + 1, v)) return false;
            } else {
                ++pos;
                if (!parseInline(rest, line, depth + 1, v)) return false;
            }
            out.seq.push_back(std::move(v));
        }
        return true;
    }
};

}  // namespace

const YNode* YNode::find(const std::string& key) const {
    if (kind != Kind::Map) return nullptr;
    for (auto& kv : map) if (kv.first == key) return &kv.second;
    return nullptr;
}
const YNode& YNode::at(const std::string& key) const { const YNode* n = find(key); return n ? *n : nullNode(); }
const YNode& YNode::operator[](size_t i) const { return (kind == Kind::Seq && i < seq.size()) ? seq[i] : nullNode(); }
double YNode::num(double def) const {
    if (kind != Kind::Scalar || s.empty()) return def;
    char* end = nullptr; errno = 0;
    double v = std::strtod(s.c_str(), &end);
    return (end == s.c_str() || *end != '\0') ? def : v;
}
int64_t YNode::i64(int64_t def) const {
    if (kind != Kind::Scalar || s.empty()) return def;
    char* end = nullptr; errno = 0;
    long long v = std::strtoll(s.c_str(), &end, 10);
    return (end == s.c_str() || *end != '\0' || errno == ERANGE) ? def : static_cast<int64_t>(v);
}
bool YNode::boolean(bool def) const {
    if (kind != Kind::Scalar) return def;
    if (s == "1" || s == "true" || s == "True") return true;
    if (s == "0" || s == "false" || s == "False") return false;
    return def;
}

Result parseUnityYaml(const std::string& text, std::vector<UnityDoc>& docs, size_t maxDocs) {
    docs.clear();
    size_t probe = std::min<size_t>(text.size(), 1024);
    if (text.find('\0') < probe || (text.size() >= 7 && text.compare(0, 7, "UnityFS") == 0) || (text.size() >= 8 && text.compare(0, 8, "UnityWeb") == 0))
        return Result::Fail("الملف بصيغة Unity الثنائية وليس YAML نصياً. في Unity: Project Settings ← Editor ← Asset Serialization = Force Text ثم أعد التصدير.");

    // تقسيم إلى أسطر (CRLF)
    struct Chunk { UnityDoc hdr; bool hasHdr = false; std::vector<Ln> lines; };
    std::vector<Chunk> chunks;
    chunks.emplace_back();
    size_t i = 0; int lineNo = 0;
    while (i <= text.size()) {
        size_t e = text.find('\n', i);
        std::string line = text.substr(i, e == std::string::npos ? std::string::npos : e - i);
        ++lineNo;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (startsWith(line, "---")) {
            Chunk c; c.hasHdr = true;
            size_t p = line.find("!u!");
            if (p != std::string::npos) c.hdr.classId = std::atoi(line.c_str() + p + 3);
            size_t q = line.find('&');
            if (q != std::string::npos) c.hdr.fileId = std::strtoll(line.c_str() + q + 1, nullptr, 10);
            c.hdr.stripped = line.find("stripped") != std::string::npos;
            chunks.push_back(std::move(c));
        } else if (!line.empty() && line[0] != '%' && line[0] != '#') {
            size_t ind = line.find_first_not_of(' ');
            if (ind != std::string::npos && line[ind] != '#') chunks.back().lines.push_back({static_cast<int>(ind), line.substr(ind), lineNo});
        }
        if (e == std::string::npos) break;
        i = e + 1;
    }
    for (auto& c : chunks) {
        if (c.lines.empty()) continue;
        if (docs.size() >= maxDocs) return Result::Fail("عدد مستندات YAML يتجاوز الحد المسموح");
        P p; p.L = std::move(c.lines);
        YNode root;
        if (!p.parseNode(p.L[0].indent, 0, root)) return Result::Fail(p.err);
        if (p.pos < p.L.size()) return Result::Fail("YAML غير صالح (سطر " + std::to_string(p.L[p.pos].no) + "): محتوى غير متوقع");
        UnityDoc d = c.hdr;
        if (c.hasHdr) {
            if (!root.isMap() || root.map.empty()) return Result::Fail("مستند Unity بلا مفتاح أعلى");
            d.className = root.map[0].first; d.body = std::move(root.map[0].second);
        } else d.body = std::move(root);
        docs.push_back(std::move(d));
    }
    if (docs.empty()) return Result::Fail("لا توجد مستندات في ملف YAML");
    return Result::Ok();
}

}  // namespace hind
