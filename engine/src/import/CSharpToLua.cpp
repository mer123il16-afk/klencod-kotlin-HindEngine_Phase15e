#include <algorithm>
#include <cctype>
#include <cstring>
#include <regex>
#include <set>

#include "hind/import/UnityConvert.h"

// محوّل C# → Lua محافظ (انظر التصريح في UnityConvert.h). لا يخمّن: أي بناء غير معروف يُعلَّم كغير مدعوم.
namespace hind {
namespace {

constexpr size_t kMaxSource = 1u << 20;

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

// يحذف التعليقات مع الحفاظ على النصوص.
std::string stripComments(const std::string& s) {
    std::string o; size_t i = 0, n = s.size();
    while (i < n) {
        if (s[i] == '"' || s[i] == '\'') {
            char q = s[i]; o += s[i++];
            while (i < n && s[i] != q) { if (s[i] == '\\' && i + 1 < n) o += s[i++]; if (s[i] == '\n') break; o += s[i++]; }
            if (i < n && s[i] == q) o += s[i++];
        } else if (s[i] == '/' && i + 1 < n && s[i + 1] == '/') { while (i < n && s[i] != '\n') ++i; }
        else if (s[i] == '/' && i + 1 < n && s[i + 1] == '*') { i += 2; while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) ++i; i += 2; o += ' '; }
        else o += s[i++];
    }
    return o;
}

// موضع القوس المغلق المطابق لـ s[open] == '{' (يتجاهل النصوص). npos إن لم يوجد.
size_t matchBrace(const std::string& s, size_t open) {
    int depth = 0;
    for (size_t i = open; i < s.size(); ++i) {
        char c = s[i];
        if (c == '"' || c == '\'') { char q = c; for (++i; i < s.size() && s[i] != q; ++i) if (s[i] == '\\') ++i; continue; }
        if (c == '{') ++depth; else if (c == '}') { if (--depth == 0) return i; }
    }
    return std::string::npos;
}

// يقسم نصاً إلى جمل/رموز: "{" و"}" رموز مستقلة، والعناوين (if (...)) تسبق "{".
std::vector<std::string> splitStatements(const std::string& s) {
    std::vector<std::string> t; std::string cur; int paren = 0;
    auto flush = [&]() { std::string x = trim(cur); if (!x.empty()) t.push_back(x); cur.clear(); };
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '"' || c == '\'') {
            char q = c; cur += c;
            for (++i; i < s.size() && s[i] != q; ++i) { cur += s[i]; if (s[i] == '\\' && i + 1 < s.size()) cur += s[++i]; }
            if (i < s.size()) cur += s[i];
            continue;
        }
        if (c == '(') ++paren; else if (c == ')') --paren;
        if (paren == 0 && c == ';') flush();
        else if (paren == 0 && c == '{') { flush(); t.push_back("{"); }
        else if (paren == 0 && c == '}') { flush(); t.push_back("}"); }
        else cur += c;
    }
    flush();
    return t;
}

bool startsWithWord(const std::string& s, const char* w) {
    size_t n = std::strlen(w);
    return s.compare(0, n, w) == 0 && (s.size() == n || !(std::isalnum(static_cast<unsigned char>(s[n])) || s[n] == '_'));
}
bool isHeader(const std::string& s) {
    for (const char* w : {"if", "else", "for", "foreach", "while", "switch", "do", "try", "catch", "finally", "using", "lock"}) if (startsWithWord(s, w)) return true;
    return false;
}

// يضمن أن كل عنوان يتبعه "{" (يلفّ الجمل المفردة).
// إن كان العنوان متبوعاً بجملة في نفس السطر (if (x) stmt) يفصلها: head + rest.
bool splitInlineBody(const std::string& tok, std::string& head, std::string& rest) {
    size_t p = 0;
    if (startsWithWord(tok, "else")) {
        p = 4; while (p < tok.size() && std::isspace(static_cast<unsigned char>(tok[p]))) ++p;
        if (!startsWithWord(tok.substr(p), "if")) {
            if (p >= tok.size()) return false;
            head = "else"; rest = tok.substr(p); return true;
        }
        p += 2;
    } else if (startsWithWord(tok, "if")) p = 2;
    else if (startsWithWord(tok, "while")) p = 5;
    else if (startsWithWord(tok, "foreach")) p = 7;
    else if (startsWithWord(tok, "for")) p = 3;
    else return false;
    while (p < tok.size() && std::isspace(static_cast<unsigned char>(tok[p]))) ++p;
    if (p >= tok.size() || tok[p] != '(') return false;
    int d = 0; size_t q = p;
    for (; q < tok.size(); ++q) {
        if (tok[q] == '"') { for (++q; q < tok.size() && tok[q] != '"'; ++q) if (tok[q] == '\\') ++q; continue; }
        if (tok[q] == '(') ++d; else if (tok[q] == ')' && --d == 0) break;
    }
    if (q >= tok.size()) return false;
    head = trim(tok.substr(0, q + 1)); rest = trim(tok.substr(q + 1));
    return !rest.empty();
}

void normalize(const std::vector<std::string>& t, size_t& i, std::vector<std::string>& out) {
    const std::string tok = t[i];
    if (isHeader(tok)) {
        out.push_back(tok); ++i;
        if (i < t.size() && t[i] == "{") {
            out.push_back("{"); ++i;
            while (i < t.size() && t[i] != "}") normalize(t, i, out);
            out.push_back("}"); if (i < t.size()) ++i;
        } else { out.push_back("{"); if (i < t.size() && t[i] != "}") normalize(t, i, out); out.push_back("}"); }
    } else if (tok == "{") {
        out.push_back("{"); ++i;
        while (i < t.size() && t[i] != "}") normalize(t, i, out);
        out.push_back("}"); if (i < t.size()) ++i;
    } else { out.push_back(tok); ++i; }
}

// يفصل الجمل المضمّنة بعد العناوين: "if (x) stmt" → "if (x)", "stmt".
std::vector<std::string> expandInline(const std::vector<std::string>& in) {
    std::vector<std::string> out;
    for (const auto& tok : in) {
        std::string cur = tok, head, rest;
        while (splitInlineBody(cur, head, rest)) { out.push_back(head); cur = rest; }
        out.push_back(cur);
    }
    return out;
}

std::vector<std::string> splitArgs(const std::string& s) {   // فصل على فواصل المستوى الأعلى
    std::vector<std::string> a; std::string cur; int d = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '"') { cur += c; for (++i; i < s.size() && s[i] != '"'; ++i) { cur += s[i]; if (s[i] == '\\' && i + 1 < s.size()) cur += s[++i]; } if (i < s.size()) cur += s[i]; continue; }
        if (c == '(') ++d; else if (c == ')') --d;
        if (c == ',' && d == 0) { a.push_back(trim(cur)); cur.clear(); } else cur += c;
    }
    if (!trim(cur).empty() || !a.empty()) a.push_back(trim(cur));
    return a;
}

struct Translator {
    ConvertReport& rep;
    std::set<std::string> known;          // حقول ومتغيرات محلية معروفة
    std::set<std::string> triggerParams;  // أسماء معاملات OnTrigger*
    bool divWarned = false, posWarned = false;
    std::vector<std::string> lines;

    explicit Translator(ConvertReport& r) : rep(r) {}

    void unsupported(const std::string& stmt, bool dangerous = false) {
        rep.partial = true;
        std::string shown = stmt.size() > 100 ? stmt.substr(0, 100) + "…" : stmt;
        rep.warn("سطر غير مدعوم (لم يُترجَم): " + shown);
        lines.push_back(dangerous ? "-- [غير مدعوم] (API محظورة)" : "-- [غير مدعوم] " + std::regex_replace(shown, std::regex("[\r\n]"), " "));
    }

    // تعبير C# → Lua. يعيد false إن احتوى بناءً غير مدعوم.
    bool tx(const std::string& expr, std::string& out) {
        // تقسيم إلى نصوص وشيفرة
        std::vector<std::pair<bool, std::string>> seg;   // (isString, text)
        std::string cur;
        for (size_t i = 0; i < expr.size(); ++i) {
            if (expr[i] == '"') {
                if (!cur.empty()) { seg.push_back({false, cur}); cur.clear(); }
                std::string lit = "\"";
                for (++i; i < expr.size() && expr[i] != '"'; ++i) {
                    if (expr[i] == '\\' && i + 1 < expr.size()) { lit += expr[i]; lit += expr[++i]; } else lit += expr[i];
                }
                lit += "\""; seg.push_back({true, lit});
            } else if (expr[i] == '\'') return false;   // محارف C#
            else cur += expr[i];
        }
        if (!cur.empty()) seg.push_back({false, cur});
        bool hasStr = false;
        std::string res;
        for (auto& sg : seg) {
            if (sg.first) { hasStr = true; res += sg.second; continue; }
            std::string c = sg.second;
            auto rp = [&](const char* re, const std::string& to) { c = std::regex_replace(c, std::regex(re), to); };
            rp(R"(\bTime\.(?:deltaTime|fixedDeltaTime)\b)", "hind.dt()"); rp(R"(\bTime\.time\b)", "hind.time()"); rp(R"(\bRandom\.value\b)", "hind.random()");
            rp(R"(\bMathf\.PI\b)", "math.pi"); rp(R"(\bMathf\.Deg2Rad\b)", "(math.pi/180)"); rp(R"(\bMathf\.Rad2Deg\b)", "(180/math.pi)");
            for (const char* f : {"Sin", "Cos", "Tan", "Abs", "Sqrt", "Min", "Max", "Floor", "Ceil"}) {
                std::string low = f; for (auto& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                rp((std::string(R"(\bMathf\.)") + f + R"(\()").c_str(), "math." + low + "(");
            }
            static const char* axes[] = {"x", "y", "z"};
            for (int a = 0; a < 3; ++a) {
                std::string ax = axes[a], idx = std::to_string(a + 1);
                rp((R"(\btransform\.(?:position|localPosition)\.)" + ax + R"(\b)").c_str(), "(select(" + idx + ", self:get_position()))");
                rp((R"(\btransform\.(?:eulerAngles|localEulerAngles)\.)" + ax + R"(\b)").c_str(), "(select(" + idx + ", self:get_rotation()))");
                rp((R"(\btransform\.localScale\.)" + ax + R"(\b)").c_str(), "(select(" + idx + ", self:get_scale()))");
            }
            for (auto& p : triggerParams) {
                rp(("\\b" + p + R"(\.gameObject\.name\b)").c_str(), p + ":get_name()"); rp(("\\b" + p + R"(\.name\b)").c_str(), p + ":get_name()");
            }
            rp(R"(\bgameObject\.name\b)", "self:get_name()");
            rp(R"(\bnull\b)", "nil"); rp(R"((\d+(?:\.\d+)?)[fF]\b)", "$1");
            rp(R"(&&)", " and "); rp(R"(\|\|)", " or "); rp(R"(!=)", "~="); rp(R"(!(?!=))", "not ");
            // بناءات غير مدعومة
            if (std::regex_search(c, std::regex(R"(\bnew\b|\?|=>|\+\+|--|<\s*[A-Z]\w*\s*>|\bis\b|\bas\b)"))) return false;
            { std::string t2 = c; t2 = std::regex_replace(t2, std::regex(R"(\b(?:math|hind)\.\w+)"), ""); t2 = std::regex_replace(t2, std::regex(R"(self:get_\w+\(\))"), "");
              t2 = std::regex_replace(t2, std::regex(R"(\w+:get_name\(\))"), "");
              if (std::regex_search(t2, std::regex(R"(\b[A-Za-z_]\w*\s*\.\s*[A-Za-z_])"))) return false; }
            if (!divWarned && c.find('/') != std::string::npos) { divWarned = true; rep.warn("القسمة الصحيحة في C# تُحوَّل إلى قسمة عشرية في Lua (7/2 = 3.5)"); }
            res += c;
        }
        if (hasStr) {   // + على المستوى الأعلى مع نصوص ⇒ تسلسل نصوص
            std::string o; int depth = 0;
            for (size_t i = 0; i < res.size(); ++i) {
                char ch = res[i];
                if (ch == '"') { o += ch; for (++i; i < res.size() && res[i] != '"'; ++i) { o += res[i]; if (res[i] == '\\' && i + 1 < res.size()) o += res[++i]; } if (i < res.size()) o += res[i]; continue; }
                if (ch == '(') ++depth; else if (ch == ')') --depth;
                if (ch == '+' && depth == 0) o += ".."; else o += ch;
            }
            res = o;
        }
        out = trim(res);
        return !out.empty();
    }

    bool args3(const std::string& inner, std::string o[3]) {
        auto a = splitArgs(inner);
        if (a.size() != 3) return false;
        for (int i = 0; i < 3; ++i) if (!tx(a[i], o[i])) return false;
        return true;
    }

    void simple(const std::string& s0) {
        std::string s = trim(s0); std::smatch m; std::string a, b;
        if (s.empty()) return;
        if (std::regex_match(s, m, std::regex(R"(Debug\.Log(?:Warning|Error)?\((.*)\))"))) {
            if (tx(m[1], a)) { lines.push_back("hind.log(" + a + ")"); return; }
            return unsupported(s);
        }
        if (std::regex_match(s, m, std::regex(R"(transform\.(Translate|Rotate)\((.*)\))"))) {
            std::string v[3];
            if (!args3(m[2], v)) return unsupported(s);
            if (m[1] == "Translate") lines.push_back("do local px, py, pz = self:get_position(); self:set_position(px + (" + v[0] + "), py + (" + v[1] + "), pz + (" + v[2] + ")) end");
            else lines.push_back("do local rx, ry, rz = self:get_rotation(); self:set_rotation(rx + (" + v[0] + "), ry + (" + v[1] + "), rz + (" + v[2] + ")) end");
            return;
        }
        if (std::regex_match(s, m, std::regex(R"(transform\.(position|localPosition|localScale|eulerAngles|localEulerAngles)\s*=\s*new\s+Vector3\s*\((.*)\))"))) {
            std::string v[3];
            if (!args3(m[2], v)) return unsupported(s);
            std::string kind = m[1];
            const char* fn = (kind == "localScale") ? "set_scale" : (kind.find("uler") != std::string::npos ? "set_rotation" : "set_position");
            if (!posWarned && (kind == "position")) { posWarned = true; rep.warn("transform.position يُعامل كإحداثيات محلية (HIND لا يحوّل للعالم هنا)"); }
            lines.push_back(std::string("self:") + fn + "(" + v[0] + ", " + v[1] + ", " + v[2] + ")");
            return;
        }
        if (std::regex_match(s, m, std::regex(R"(gameObject\.SetActive\((.*)\))"))) {
            if (tx(m[1], a)) { lines.push_back("self:set_active(" + a + " and true or false)"); return; }
            return unsupported(s);
        }
        if (std::regex_match(s, m, std::regex(R"((?:float|int|bool|string|double|var)\s+(\w+)\s*(?:=\s*(.+))?)"))) {
            std::string name = m[1], init = "0"; std::string ty = s.substr(0, s.find(' '));
            if (m[2].matched) { if (!tx(m[2], init)) return unsupported(s); }
            else init = ty == "bool" ? "false" : (ty == "string" ? "\"\"" : "0");
            known.insert(name); lines.push_back("local " + name + " = " + init); return;
        }
        if (std::regex_match(s, m, std::regex(R"((\w+)\s*(\+=|-=|\*=|/=)\s*(.+))")) && known.count(m[1])) {
            if (!tx(m[3], a)) return unsupported(s);
            std::string op = std::string(1, std::string(m[2])[0]);
            lines.push_back(std::string(m[1]) + " = " + std::string(m[1]) + " " + op + " (" + a + ")"); return;
        }
        if (std::regex_match(s, m, std::regex(R"((\w+)\s*(\+\+|--))")) && known.count(m[1])) {
            lines.push_back(std::string(m[1]) + " = " + std::string(m[1]) + (std::string(m[2]) == "++" ? " + 1" : " - 1")); return;
        }
        if (std::regex_match(s, m, std::regex(R"((\w+)\s*=\s*([^=].*))")) && known.count(m[1])) {
            if (!tx(m[2], a)) return unsupported(s);
            lines.push_back(std::string(m[1]) + " = " + a); return;
        }
        if (s == "break") { lines.push_back("break"); return; }
        if (s == "return") { lines.push_back("do return end"); return; }
        if (std::regex_match(s, m, std::regex(R"(return\s+(.+))"))) {
            if (tx(m[1], a)) { lines.push_back("do return " + a + " end"); return; }
        }
        unsupported(s);
    }

    // ينتج Lua لجسم دالة (قائمة رموز مُطبَّعة)
    void body(const std::vector<std::string>& t) {
        std::vector<char> closeEnd;   // لكل "{" مفتوحة: هل تُغلق بـend
        for (size_t i = 0; i < t.size(); ++i) {
            const std::string& tok = t[i]; std::smatch m;
            if (tok == "}") {
                if (closeEnd.empty()) continue;
                bool e = closeEnd.back(); closeEnd.pop_back();
                bool nextElse = i + 1 < t.size() && startsWithWord(t[i + 1], "else");
                if (e && !nextElse) lines.push_back("end");
                continue;
            }
            if (tok == "{") { lines.push_back("do"); closeEnd.push_back(1); continue; }
            if (isHeader(tok)) {
                bool hasBlock = i + 1 < t.size() && t[i + 1] == "{";
                std::string cond; bool ok = hasBlock;
                if (ok && std::regex_match(tok, m, std::regex(R"(if\s*\((.*)\))"))) {
                    if (tx(m[1], cond)) { lines.push_back("if " + cond + " then"); ++i; closeEnd.push_back(1); continue; }
                } else if (ok && std::regex_match(tok, m, std::regex(R"(else\s+if\s*\((.*)\))"))) {
                    if (tx(m[1], cond)) { lines.push_back("elseif " + cond + " then"); ++i; closeEnd.push_back(1); continue; }
                } else if (ok && tok == "else") { lines.push_back("else"); ++i; closeEnd.push_back(1); continue; }
                else if (ok && std::regex_match(tok, m, std::regex(R"(while\s*\((.*)\))"))) {
                    if (tx(m[1], cond)) { lines.push_back("while " + cond + " do"); ++i; closeEnd.push_back(1); continue; }
                } else if (ok && std::regex_match(tok, m, std::regex(R"(for\s*\(\s*(?:int|var)\s+(\w+)\s*=\s*(.+?)\s*;\s*(\w+)\s*(<|<=)\s*(.+?)\s*;\s*(\w+)\s*(\+\+|\+=\s*.+?)\s*\))")) && m[1] == m[3] && m[1] == m[6]) {
                    std::string lo, hi, step = "1", var = m[1];
                    std::string stepSrc = m[7];
                    bool good = tx(m[2], lo) && tx(m[5], hi);
                    if (good && stepSrc != "++") good = tx(stepSrc.substr(stepSrc.find('=') + 1), step);
                    if (good) {
                        known.insert(var);
                        lines.push_back("for " + var + " = " + lo + ", " + (m[4] == "<" ? "(" + hi + ") - 1" : hi) + ", " + step + " do");
                        ++i; closeEnd.push_back(1); continue;
                    }
                }
                // عنوان غير مدعوم: نتجاوز كتلته كاملة
                unsupported(tok);
                if (hasBlock) {
                    int depth = 0; size_t j = i + 1;
                    for (; j < t.size(); ++j) { if (t[j] == "{") ++depth; else if (t[j] == "}") { if (--depth == 0) break; } }
                    i = j;
                }
                continue;
            }
            simple(tok);
        }
        while (!closeEnd.empty()) { lines.push_back("end"); closeEnd.pop_back(); }
    }
};

}  // namespace

Result convertCSharpToLua(const std::string& source, std::string& outLua, ConvertReport& rep) {
    if (source.empty()) return Result::Fail("الملف فارغ");
    if (source.size() > kMaxSource) return Result::Fail("سكربت C# أكبر من الحد المسموح (1MB)");
    std::string src = stripComments(source);
    std::smatch cm;
    if (!std::regex_search(src, cm, std::regex(R"(\bclass\s+(\w+)\s*:\s*(?:\w+\s*,\s*)*MonoBehaviour\b)"))) return Result::Fail("لم يوجد صنف يرث MonoBehaviour");
    size_t open = src.find('{', static_cast<size_t>(cm.position(0) + cm.length(0)));
    if (open == std::string::npos) return Result::Fail("جسم الصنف غير موجود");
    size_t close = matchBrace(src, open);
    if (close == std::string::npos) return Result::Fail("أقواس غير متوازنة في الصنف");
    std::string cls = src.substr(open + 1, close - open - 1);

    // APIs خطرة: لا تُترجَم أبداً
    for (const char* w : {"System.IO", "System.Diagnostics", "Process.", "File.", "Directory.", "Assembly", "Reflection", "DllImport", "Socket", "WebClient", "HttpClient", "UnityWebRequest", "Application.OpenURL"})
        if (src.find(w) != std::string::npos) { rep.partial = true; rep.warn(std::string("استخدام API خطرة/ممنوعة في سكربت C# لن يُترجَم: ") + w); }

    Translator tr(rep);
    std::string header = "-- مُحوَّل آلياً من C# (جزئي: راجع الأسطر المعلَّمة [غير مدعوم])\n";
    std::string fields;
    struct Fn { std::string luaName, params; std::vector<std::string> bodies; };
    std::vector<Fn> fns;
    auto fnFor = [&](const std::string& n, const std::string& p) -> Fn& { for (auto& f : fns) if (f.luaName == n) return f; fns.push_back({n, p, {}}); return fns.back(); };
    std::vector<std::pair<std::string, std::string>> awakeBodies;   // لضمان Awake قبل Start

    // مسح الأعضاء على المستوى الأعلى للصنف
    size_t i = 0; std::string head;
    while (i < cls.size()) {
        char c = cls[i];
        if (c == '"') { head += c; for (++i; i < cls.size() && cls[i] != '"'; ++i) { head += cls[i]; if (cls[i] == '\\' && i + 1 < cls.size()) head += cls[++i]; } if (i < cls.size()) head += cls[i]; ++i; continue; }
        if (c == ';') {
            std::string h = trim(head); head.clear(); ++i;
            if (h.empty()) continue;
            std::smatch m;
            std::string hh = std::regex_replace(h, std::regex(R"(\[[^\]]*\]\s*)"), "");
            if (std::regex_match(hh, m, std::regex(R"((?:(?:public|private|protected|internal|static|readonly|const)\s+)*(float|int|bool|string|double)\s+(\w+)\s*(?:=\s*(.+))?)"))) {
                std::string ty = m[1], name = m[2], init = ty == "bool" ? "false" : (ty == "string" ? "\"\"" : "0");
                if (m[3].matched) { std::string e; if (!tr.tx(m[3], e)) { tr.rep.partial = true; rep.warn("قيمة ابتدائية غير مدعومة للحقل " + name + ": " + std::string(m[3])); } else init = e; }
                tr.known.insert(name); fields += "local " + name + " = " + init + "\n";
            } else { rep.partial = true; rep.warn("حقل غير مدعوم (تُجوهل): " + (hh.size() > 80 ? hh.substr(0, 80) : hh)); }
            continue;
        }
        if (c == '{') {
            size_t e = matchBrace(cls, i);
            if (e == std::string::npos) return Result::Fail("أقواس غير متوازنة");
            std::string h = std::regex_replace(trim(head), std::regex(R"(\[[^\]]*\]\s*)"), ""); head.clear();
            std::string bodySrc = cls.substr(i + 1, e - i - 1); i = e + 1;
            std::smatch m;
            if (!std::regex_match(h, m, std::regex(R"((?:(?:public|private|protected|internal|static|override|virtual)\s+)*([\w<>\[\]]+)\s+(\w+)\s*\(([^)]*)\))"))) {
                rep.partial = true; rep.warn("عضو غير مدعوم (تُجوهل): " + (h.size() > 80 ? h.substr(0, 80) : h)); continue;
            }
            std::string name = m[2], params = trim(m[3]), lname, lparams;
            if (name == "Awake" || name == "Start") lname = "start";
            else if (name == "Update" || name == "LateUpdate" || name == "FixedUpdate") { lname = "update"; lparams = "dt"; if (name == "FixedUpdate") rep.warn("FixedUpdate يُشغَّل كل إطار (مع update)"); }
            else if (name == "OnTriggerEnter" || name == "OnTriggerStay" || name == "OnTriggerExit") {
                lname = name == "OnTriggerEnter" ? "on_trigger_enter" : (name == "OnTriggerStay" ? "on_trigger_stay" : "on_trigger_exit");
                std::smatch pm; if (std::regex_match(params, pm, std::regex(R"(\w+\s+(\w+))"))) lparams = pm[1]; else { rep.partial = true; rep.warn(name + ": معاملات غير مدعومة"); continue; }
            } else { rep.partial = true; rep.warn("دالة غير مدعومة (لم تُترجَم): " + name); continue; }
            tr.lines.clear(); tr.triggerParams.clear(); if (lname.rfind("on_trigger", 0) == 0) tr.triggerParams.insert(lparams);
            auto known0 = tr.known;
            std::vector<std::string> raw = expandInline(splitStatements(bodySrc)), norm; size_t k = 0;
            while (k < raw.size()) normalize(raw, k, norm);
            tr.body(norm);
            tr.known = known0;   // المتغيرات المحلية لا تتسرب بين الدوال
            std::string code; for (auto& l : tr.lines) code += "    " + l + "\n";
            Fn& f = fnFor(lname, lparams);
            if (name == "Awake") f.bodies.insert(f.bodies.begin(), code); else f.bodies.push_back(code);
            continue;
        }
        head += c; ++i;
    }
    std::string out = header + fields;
    for (auto& f : fns) {
        out += "function " + f.luaName + "(" + f.params + ")\n";
        for (auto& b : f.bodies) out += "  do\n" + b + "  end\n";
        out += "end\n";
    }
    outLua = out;
    return Result::Ok();
}

}  // namespace hind
