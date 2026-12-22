#include "hind/VisualScript.h"

#include <cmath>
#include <cstdio>
#include <set>

namespace hind {
namespace {

constexpr int kMaxDepth = 16, kMaxNodes = 5000, kMaxRepeat = 1000, kMaxVars = 100;

struct Gen {
    std::set<std::string> vars;
    int nodes = 0;
    std::string err;

    bool fail(const std::string& m) { if (err.empty()) err = m; return false; }
    bool count() { if (++nodes > kMaxNodes) return fail("الرسم كبير جداً (أكثر من 5000 عقدة)"); return true; }

    static bool reserved(const std::string& n) {
        static const std::set<std::string> kw = {"and","break","do","else","elseif","end","false","for","function","goto","if","in","local","nil","not","or","repeat","return","then","true","until","while"};
        return kw.count(n) > 0;
    }
    static bool validName(const std::string& n) {
        if (n.empty() || n.size() > 32 || reserved(n)) return false;
        if (!(std::isalpha(static_cast<unsigned char>(n[0])) || n[0] == '_')) return false;
        for (unsigned char c : n) if (!(std::isalnum(c) || c == '_')) return false;
        return true;
    }
    static std::string quote(const std::string& s) {   // نص Lua مُهرَّب بالكامل
        std::string o = "\"";
        for (unsigned char c : s) {
            if (c == '"') o += "\\\""; else if (c == '\\') o += "\\\\"; else if (c == '\n') o += "\\n"; else if (c == '\r') o += "\\r";
            else if (c < 32 || c == 127) { char b[8]; std::snprintf(b, sizeof b, "\\%03d", c); o += b; }
            else o += static_cast<char>(c);
        }
        return o + "\"";
    }
    static std::string num(double v) {   // الأعداد الصحيحة تبقى صحيحة في Lua (10 وليس 10.0)
        char b[40];
        if (v == std::floor(v) && std::fabs(v) < 1e15) std::snprintf(b, sizeof b, "%lld", static_cast<long long>(v)); else std::snprintf(b, sizeof b, "%.9g", v);
        return b;
    }

    bool expr(const Json& e, std::string& out, int depth) {
        if (depth > kMaxDepth) return fail("تعبير متداخل أكثر من اللازم");
        if (!count()) return false;
        if (e.isNumber()) { if (!std::isfinite(e.asNumber())) return fail("رقم غير منتهٍ"); out = num(e.asNumber()); return true; }
        if (e.isBool()) { out = e.asBool() ? "true" : "false"; return true; }
        if (e.isString()) { if (e.asString().size() > 4096) return fail("نص طويل جداً"); out = quote(e.asString()); return true; }
        if (!e.isObject()) return fail("تعبير غير صالح");
        if (e.has("var")) {
            std::string n = e.at("var").asString();
            if (!vars.count(n)) return fail("متغير غير معرّف: " + n);
            out = "v_" + n; return true;
        }
        if (e.has("call")) {
            std::string c = e.at("call").asString();
            if (c == "dt") out = "hind.dt()"; else if (c == "time") out = "hind.time()"; else if (c == "random") out = "hind.random()";
            else return fail("دالة غير معروفة: " + c);
            return true;
        }
        if (e.has("prop")) {
            std::string p = e.at("prop").asString();
            static const char* axes[] = {"x", "y", "z"};
            for (const char* kind : {"position", "rotation", "scale"})
                for (int i = 0; i < 3; ++i)
                    if (p == std::string(kind) + "." + axes[i]) {
                        out = std::string("(select(") + std::to_string(i + 1) + ", self:get_" + kind + "()))"; return true;
                    }
            if (p == "name") { out = "self:get_name()"; return true; }
            if (p == "other.name") { out = "other:get_name()"; return true; }
            return fail("خاصية غير معروفة: " + p);
        }
        if (e.has("op")) {
            std::string op = e.at("op").asString(), a, b;
            if (op == "not") { if (!expr(e.at("a"), a, depth + 1)) return false; out = "(not " + a + ")"; return true; }
            if (!expr(e.at("a"), a, depth + 1) || !expr(e.at("b"), b, depth + 1)) return false;
            static const std::pair<const char*, const char*> bin[] = {{"add", "+"}, {"sub", "-"}, {"mul", "*"}, {"div", "/"}, {"mod", "%"},
                {"lt", "<"}, {"gt", ">"}, {"le", "<="}, {"ge", ">="}, {"eq", "=="}, {"ne", "~="}, {"and", "and"}, {"or", "or"}};
            for (auto& p : bin) if (op == p.first) { out = "(" + a + " " + p.second + " " + b + ")"; return true; }
            if (op == "min") { out = "math.min(" + a + ", " + b + ")"; return true; }
            if (op == "max") { out = "math.max(" + a + ", " + b + ")"; return true; }
            return fail("عملية غير معروفة: " + op);
        }
        return fail("تعبير غير معروف");
    }

    bool xyz(const Json& a, std::string& x, std::string& y, std::string& z, int depth) {
        for (const char* k : {"x", "y", "z"}) if (!a.has(k)) return fail(std::string("الإجراء يحتاج الحقل ") + k);
        return expr(a.at("x"), x, depth) && expr(a.at("y"), y, depth) && expr(a.at("z"), z, depth);
    }

    bool actions(const Json& list, std::string& out, int depth, const std::string& ind) {
        if (depth > kMaxDepth) return fail("تداخل كتل أعمق من الحد (16)");
        if (!list.isArray()) return fail("actions يجب أن تكون مصفوفة");
        for (auto& a : list.items()) {
            if (!count()) return false;
            if (!a.isObject()) return fail("إجراء غير صالح");
            std::string t = a.at("type").asString(), x, y, z, v;
            if (t == "translate") {
                if (!xyz(a, x, y, z, depth + 1)) return false;
                out += ind + "do local px, py, pz = self:get_position(); self:set_position(px + " + x + ", py + " + y + ", pz + " + z + ") end\n";
            } else if (t == "rotate") {
                if (!xyz(a, x, y, z, depth + 1)) return false;
                out += ind + "do local rx, ry, rz = self:get_rotation(); self:set_rotation(rx + " + x + ", ry + " + y + ", rz + " + z + ") end\n";
            } else if (t == "set_position" || t == "set_rotation" || t == "set_scale") {
                if (!xyz(a, x, y, z, depth + 1)) return false;
                out += ind + "self:" + t + "(" + x + ", " + y + ", " + z + ")\n";
            } else if (t == "set_var") {
                std::string n = a.at("name").asString();
                if (!vars.count(n)) return fail("set_var على متغير غير معرّف: " + n);
                if (!expr(a.at("value"), v, depth + 1)) return false;
                out += ind + "v_" + n + " = " + v + "\n";
            } else if (t == "log") {
                if (!expr(a.at("value"), v, depth + 1)) return false;
                out += ind + "hind.log(" + v + ")\n";
            } else if (t == "set_active") {
                if (!expr(a.at("value"), v, depth + 1)) return false;
                out += ind + "self:set_active(" + v + " and true or false)\n";
            } else if (t == "if") {
                if (!expr(a.at("cond"), v, depth + 1)) return false;
                out += ind + "if " + v + " then\n";
                if (!actions(a.at("then"), out, depth + 1, ind + "  ")) return false;
                if (a.has("else")) { out += ind + "else\n"; if (!actions(a.at("else"), out, depth + 1, ind + "  ")) return false; }
                out += ind + "end\n";
            } else if (t == "repeat") {
                double c = a.at("count").asNumber(-1);
                if (!(c >= 0 && c <= kMaxRepeat) || c != std::floor(c)) return fail("عدد التكرار يجب أن يكون صحيحاً بين 0 و1000");
                out += ind + "for _ = 1, " + std::to_string(static_cast<int>(c)) + " do\n";
                if (!actions(a.at("actions"), out, depth + 1, ind + "  ")) return false;
                out += ind + "end\n";
            } else return fail("نوع إجراء غير معروف: " + t);
        }
        return true;
    }
};

}  // namespace

Result generateLuaFromGraph(const Json& g, std::string& outLua, std::vector<std::string>& warnings) {
    (void)warnings;
    Gen gen;
    if (!g.isObject() || g.at("format").asString() != "hindvisual") return Result::Fail("ليس رسم hindvisual");
    if (!g.at("version").isNumber() || g.at("version").asInt() != 1) return Result::Fail("إصدار hindvisual غير مدعوم");
    std::string out = "-- مُولَّد من رسم hindvisual (لا تعدّله يدوياً)\n";
    if (g.at("variables").size() > static_cast<size_t>(kMaxVars)) return Result::Fail("متغيرات كثيرة جداً");
    for (auto& v : g.at("variables").items()) {
        std::string n = v.at("name").asString();
        if (!Gen::validName(n)) return Result::Fail("اسم متغير غير صالح: " + n);
        if (!gen.vars.insert(n).second) return Result::Fail("متغير مكرر: " + n);
        std::string init;
        if (!gen.expr(v.at("value"), init, 0) || v.at("value").isObject()) return Result::Fail(gen.err.empty() ? "قيمة ابتدائية يجب أن تكون ثابتة" : gen.err);
        out += "local v_" + n + " = " + init + "\n";
    }
    if (!g.at("events").isArray()) return Result::Fail("events مفقودة");
    static const std::pair<const char*, const char*> evs[] = {{"start", "start()"}, {"update", "update(dt)"}, {"trigger_enter", "on_trigger_enter(other)"},
        {"trigger_stay", "on_trigger_stay(other)"}, {"trigger_exit", "on_trigger_exit(other)"}};
    std::set<std::string> seen;
    for (auto& e : g.at("events").items()) {
        std::string name = e.at("event").asString(); const char* sig = nullptr;
        for (auto& p : evs) if (name == p.first) sig = p.second;
        if (!sig) return Result::Fail("حدث غير معروف: " + name);
        if (!seen.insert(name).second) return Result::Fail("حدث مكرر: " + name);
        out += std::string("function ") + sig + "\n";
        if (!gen.actions(e.at("actions"), out, 1, "  ")) return Result::Fail(gen.err);
        out += "end\n";
    }
    outLua = std::move(out);
    return Result::Ok();
}

}  // namespace hind
