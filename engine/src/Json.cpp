#include "hind/Json.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace hind {

Json::Json(float v) : type_(Type::Number) {
    char buf[64];
    auto r = std::to_chars(buf, buf + sizeof(buf), v);
    std::string tmp(buf, r.ptr);
    n_ = std::strtod(tmp.c_str(), nullptr);
}

const Json& Json::nullJson() {
    static const Json n;
    return n;
}

const Json* Json::find(const std::string& k) const {
    if (!isObject()) return nullptr;
    for (const auto& kv : o_)
        if (kv.first == k) return &kv.second;
    return nullptr;
}

void Json::set(const std::string& k, Json v) {
    if (!isObject()) return;
    for (auto& kv : o_)
        if (kv.first == k) { kv.second = std::move(v); return; }
    o_.emplace_back(k, std::move(v));
}

// ---------------------------------------------------------------- dump
static void escapeTo(std::string& out, const std::string& s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) {
                    char b[8];
                    std::snprintf(b, sizeof(b), "\\u%04x", c);
                    out += b;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
}

void Json::dumpTo(std::string& out, int indent, int level) const {
    auto nl = [&](int lv) {
        if (indent >= 0) { out.push_back('\n'); out.append(static_cast<size_t>(lv * indent), ' '); }
    };
    switch (type_) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += b_ ? "true" : "false"; break;
        case Type::Number: {
            if (!std::isfinite(n_)) { out += "null"; break; }
            char buf[64];
            auto r = std::to_chars(buf, buf + sizeof(buf), n_);
            out.append(buf, r.ptr);
            break;
        }
        case Type::String: escapeTo(out, s_); break;
        case Type::Array:
            if (a_.empty()) { out += "[]"; break; }
            out.push_back('[');
            for (size_t i = 0; i < a_.size(); ++i) {
                if (i) out.push_back(',');
                nl(level + 1);
                a_[i].dumpTo(out, indent, level + 1);
            }
            nl(level);
            out.push_back(']');
            break;
        case Type::Object:
            if (o_.empty()) { out += "{}"; break; }
            out.push_back('{');
            for (size_t i = 0; i < o_.size(); ++i) {
                if (i) out.push_back(',');
                nl(level + 1);
                escapeTo(out, o_[i].first);
                out += indent >= 0 ? ": " : ":";
                o_[i].second.dumpTo(out, indent, level + 1);
            }
            nl(level);
            out.push_back('}');
            break;
    }
}

std::string Json::dump(int indent) const {
    std::string out;
    dumpTo(out, indent, 0);
    return out;
}

// --------------------------------------------------------------- parse
namespace {

struct Parser {
    const char* begin;
    const char* p;
    const char* e;
    int maxDepth;
    std::string err;

    bool fail(const std::string& msg) {
        if (err.empty()) err = msg + " (offset " + std::to_string(p - begin) + ")";
        return false;
    }
    void ws() { while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p; }

    static void utf8(std::string& s, uint32_t cp) {
        if (cp < 0x80) s.push_back(static_cast<char>(cp));
        else if (cp < 0x800) { s.push_back(static_cast<char>(0xC0 | (cp >> 6))); s.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
        else if (cp < 0x10000) { s.push_back(static_cast<char>(0xE0 | (cp >> 12))); s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); s.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
        else { s.push_back(static_cast<char>(0xF0 | (cp >> 18))); s.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F))); s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); s.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
    }

    bool hex4(uint32_t& v) {
        if (e - p < 4) return fail("truncated \\u escape");
        v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = *p++;
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= 10 + c - 'a';
            else if (c >= 'A' && c <= 'F') v |= 10 + c - 'A';
            else return fail("bad hex digit");
        }
        return true;
    }

    bool str(std::string& out) {
        ++p;  // opening quote
        while (true) {
            if (p >= e) return fail("unterminated string");
            unsigned char c = static_cast<unsigned char>(*p++);
            if (c == '"') return true;
            if (c < 0x20) return fail("control character in string");
            if (c != '\\') { out.push_back(static_cast<char>(c)); continue; }
            if (p >= e) return fail("unterminated escape");
            char x = *p++;
            switch (x) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (e - p < 2 || p[0] != '\\' || p[1] != 'u') return fail("lone high surrogate");
                        p += 2;
                        uint32_t lo = 0;
                        if (!hex4(lo)) return false;
                        if (lo < 0xDC00 || lo > 0xDFFF) return fail("bad low surrogate");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return fail("lone low surrogate");
                    }
                    utf8(out, cp);
                    break;
                }
                default: return fail("bad escape");
            }
        }
    }

    bool num(Json& out) {
        const char* s = p;
        if (p < e && *p == '-') ++p;
        if (p >= e) return fail("bad number");
        if (*p == '0') ++p;
        else if (*p >= '1' && *p <= '9') { while (p < e && *p >= '0' && *p <= '9') ++p; }
        else return fail("bad number");
        if (p < e && *p == '.') {
            ++p;
            if (p >= e || *p < '0' || *p > '9') return fail("bad fraction");
            while (p < e && *p >= '0' && *p <= '9') ++p;
        }
        if (p < e && (*p == 'e' || *p == 'E')) {
            ++p;
            if (p < e && (*p == '+' || *p == '-')) ++p;
            if (p >= e || *p < '0' || *p > '9') return fail("bad exponent");
            while (p < e && *p >= '0' && *p <= '9') ++p;
        }
        std::string tmp(s, p);
        double v = std::strtod(tmp.c_str(), nullptr);
        if (!std::isfinite(v)) return fail("number out of range");
        out = Json(v);
        return true;
    }

    bool lit(const char* word, size_t n) {
        if (static_cast<size_t>(e - p) < n) return false;
        for (size_t i = 0; i < n; ++i) if (p[i] != word[i]) return false;
        p += n;
        return true;
    }

    bool value(Json& out, int depth) {
        if (depth > maxDepth) return fail("nesting too deep");
        ws();
        if (p >= e) return fail("unexpected end");
        char c = *p;
        if (c == '{') {
            ++p;
            out = Json::object();
            ws();
            if (p < e && *p == '}') { ++p; return true; }
            while (true) {
                ws();
                if (p >= e || *p != '"') return fail("expected string key");
                std::string k;
                if (!str(k)) return false;
                ws();
                if (p >= e || *p != ':') return fail("expected ':'");
                ++p;
                Json v;
                if (!value(v, depth + 1)) return false;
                out.set(k, std::move(v));
                ws();
                if (p >= e) return fail("unterminated object");
                if (*p == ',') { ++p; continue; }
                if (*p == '}') { ++p; return true; }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            ++p;
            out = Json::array();
            ws();
            if (p < e && *p == ']') { ++p; return true; }
            while (true) {
                Json v;
                if (!value(v, depth + 1)) return false;
                out.push(std::move(v));
                ws();
                if (p >= e) return fail("unterminated array");
                if (*p == ',') { ++p; continue; }
                if (*p == ']') { ++p; return true; }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') { std::string s; if (!str(s)) return false; out = Json(std::move(s)); return true; }
        if (c == 't') { if (lit("true", 4)) { out = Json(true); return true; } return fail("bad literal"); }
        if (c == 'f') { if (lit("false", 5)) { out = Json(false); return true; } return fail("bad literal"); }
        if (c == 'n') { if (lit("null", 4)) { out = Json(); return true; } return fail("bad literal"); }
        if (c == '-' || (c >= '0' && c <= '9')) return num(out);
        return fail("unexpected character");
    }
};

}  // namespace

bool Json::parse(std::string_view text, Json& out, std::string* err, int maxDepth) {
    Parser ps{text.data(), text.data(), text.data() + text.size(), maxDepth, {}};
    // تخطّي BOM
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF)
        ps.p += 3;
    Json result;
    bool ok = ps.value(result, 0);
    if (ok) {
        ps.ws();
        if (ps.p != ps.e) ok = ps.fail("trailing characters");
    }
    if (!ok) {
        if (err) *err = ps.err;
        return false;
    }
    out = std::move(result);
    return true;
}

}  // namespace hind
