#include "hind/Script.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include "hind/Project.h"

namespace hind {
namespace {

const char* kObjMeta = "hind.Object";

// ملاحظة: Lua مبني كـC ويستخدم longjmp؛ لذا لا نُبقي كائنات C++ ذات مُهدِّم في دوال قد تستدعي lua_error.
const char* kBootstrap = R"LUA(
local abortedFn, seed = ...
math.randomseed(seed)
local rpcall, rxpcall, rload, rgm, rcg, rerr, rresume = pcall, xpcall, load, getmetatable, collectgarbage, error, coroutine.resume
local function copy(t, skip) local r = {} for k, v in pairs(t) do if not (skip and skip[k]) then r[k] = v end end return r end
local base = {"assert","error","ipairs","next","pairs","select","tonumber","tostring","type","rawequal","rawget","rawset","rawlen","setmetatable","_VERSION"}
local function rethrow(ok, ...) if not ok and abortedFn() then rerr((...), 0) end return ok, ... end
local realString, realTable, realMath, realUtf8, realCo = string, table, math, utf8, coroutine
local realG = _G
return function(selfHandle, hindTbl)
  local env = {}
  for _, n in ipairs(base) do env[n] = realG[n] end
  env._G = env
  env.pcall = function(f, ...) return rethrow(rpcall(f, ...)) end
  env.xpcall = function(f, h, ...) return rethrow(rxpcall(f, h, ...)) end
  env.getmetatable = function(o) if type(o) == "table" then return rgm(o) end return nil end
  env.collectgarbage = function(o) if o == "count" then return rcg("count") end return 0 end
  env.load = function(src, name) if type(src) ~= "string" then return nil, "load يقبل نصاً فقط" end return rload(src, name or "=(load)", "t", env) end
  env.string = copy(realString, {dump = true}); env.table = copy(realTable); env.math = copy(realMath); env.utf8 = copy(realUtf8)
  local co = copy(realCo); co.resume = function(c, ...) return rethrow(rresume(c, ...)) end; env.coroutine = co
  env.hind = copy(hindTbl); env.print = env.hind.log; env.self = selfHandle
  return env
end
)LUA";

struct LuaObj { Guid id; };

}  // namespace

struct LuaScript {
    Guid owner;
    std::string name;
    int envRef = LUA_NOREF;
    int fnStart = LUA_NOREF, fnUpdate = LUA_NOREF, fnEnter = LUA_NOREF, fnStay = LUA_NOREF, fnExit = LUA_NOREF;
    bool started = false, disabled = false;
};

struct ScriptEngine::Impl {
    Scene& scene;
    PhysicsWorld* physics;
    ScriptLimits lim;
    lua_State* L = nullptr;
    size_t mem = 0;
    long budget = 0;
    bool aborted = false;
    int makeEnvRef = LUA_NOREF, hindRef = LUA_NOREF;
    std::vector<LuaScript> scripts;
    std::vector<std::string> logs;
    std::vector<ScriptError> errors;
    double time = 0;
    float lastDt = 0;
    unsigned rng;
    bool logFull = false;

    Impl(Scene& s, PhysicsWorld* p, ScriptLimits l, unsigned seed) : scene(s), physics(p), lim(l), rng(seed ? seed : 1u) {}
};

namespace {

ScriptEngine::Impl* impl(lua_State* L) { return *static_cast<ScriptEngine::Impl**>(lua_getextraspace(L)); }

void* allocf(void* ud, void* ptr, size_t osize, size_t nsize) {
    auto* im = static_cast<ScriptEngine::Impl*>(ud);
    if (nsize == 0) { if (ptr) im->mem -= osize; std::free(ptr); return nullptr; }
    size_t old = ptr ? osize : 0;
    if (nsize > old && im->mem + (nsize - old) > im->lim.maxMemoryBytes) return nullptr;
    void* p = std::realloc(ptr, nsize);
    if (!p) return nullptr;
    im->mem = im->mem - old + nsize;
    return p;
}

constexpr int kHookCount = 1000;
void hookf(lua_State* L, lua_Debug*) {
    auto* im = impl(L);
    im->budget -= kHookCount;
    if (im->budget < 0) { im->aborted = true; luaL_error(L, "تجاوز حد التعليمات (%d)", static_cast<int>(im->lim.maxInstructions)); }
}

int l_aborted(lua_State* L) { lua_pushboolean(L, impl(L)->aborted); return 1; }

// ---- كائنات المشهد
void pushObj(lua_State* L, const Guid& id) {
    auto* o = static_cast<LuaObj*>(lua_newuserdatauv(L, sizeof(LuaObj), 0));
    o->id = id;
    luaL_setmetatable(L, kObjMeta);
}
GameObject* checkObj(lua_State* L, int idx) {
    auto* o = static_cast<LuaObj*>(luaL_checkudata(L, idx, kObjMeta));
    GameObject* g = impl(L)->scene.findById(o->id);
    if (!g) luaL_error(L, "الكائن لم يعد موجوداً");
    return g;
}
float checkFinite(lua_State* L, int idx) {
    double v = luaL_checknumber(L, idx);
    if (!std::isfinite(v)) luaL_argerror(L, idx, "القيمة يجب أن تكون منتهية (ليست NaN/inf)");
    return static_cast<float>(v);
}
void push3(lua_State* L, const Vec3& v) { lua_pushnumber(L, v.x); lua_pushnumber(L, v.y); lua_pushnumber(L, v.z); }

int o_get_name(lua_State* L) { GameObject* g = checkObj(L, 1); lua_pushstring(L, g->name().c_str()); return 1; }
int o_get_position(lua_State* L) { push3(L, checkObj(L, 1)->transform.position); return 3; }
int o_set_position(lua_State* L) {
    GameObject* g = checkObj(L, 1); float x = checkFinite(L, 2), y = checkFinite(L, 3), z = checkFinite(L, 4);
    g->transform.position = {x, y, z}; return 0;
}
int o_get_rotation(lua_State* L) { push3(L, checkObj(L, 1)->transform.rotation.toEulerDeg()); return 3; }
int o_set_rotation(lua_State* L) {
    GameObject* g = checkObj(L, 1); float x = checkFinite(L, 2), y = checkFinite(L, 3), z = checkFinite(L, 4);
    g->transform.rotation = Quat::fromEulerDeg({x, y, z}); return 0;
}
int o_get_scale(lua_State* L) { push3(L, checkObj(L, 1)->transform.scale); return 3; }
int o_set_scale(lua_State* L) {
    GameObject* g = checkObj(L, 1); float x = checkFinite(L, 2), y = checkFinite(L, 3), z = checkFinite(L, 4);
    g->transform.scale = {x, y, z}; return 0;
}
int o_set_active(lua_State* L) { GameObject* g = checkObj(L, 1); luaL_checktype(L, 2, LUA_TBOOLEAN); g->setActive(lua_toboolean(L, 2) != 0); return 0; }
int o_is_active(lua_State* L) { lua_pushboolean(L, checkObj(L, 1)->active()); return 1; }
int o_is_valid(lua_State* L) {
    auto* o = static_cast<LuaObj*>(luaL_checkudata(L, 1, kObjMeta));
    lua_pushboolean(L, impl(L)->scene.findById(o->id) != nullptr); return 1;
}
int o_get_parent(lua_State* L) {
    GameObject* g = checkObj(L, 1);
    if (!g->parent()) { lua_pushnil(L); return 1; }
    pushObj(L, g->parent()->id()); return 1;
}
int o_find_child(lua_State* L) {
    GameObject* g = checkObj(L, 1); const char* n = luaL_checkstring(L, 2);
    for (GameObject* c : g->children()) if (c->name() == n) { pushObj(L, c->id()); return 1; }
    lua_pushnil(L); return 1;
}
int o_eq(lua_State* L) {
    auto* a = static_cast<LuaObj*>(luaL_checkudata(L, 1, kObjMeta)); auto* b = static_cast<LuaObj*>(luaL_checkudata(L, 2, kObjMeta));
    lua_pushboolean(L, a->id == b->id); return 1;
}
int o_tostring(lua_State* L) {
    auto* o = static_cast<LuaObj*>(luaL_checkudata(L, 1, kObjMeta));
    GameObject* g = impl(L)->scene.findById(o->id);
    lua_pushfstring(L, "Object(%s)", g ? g->name().c_str() : "destroyed"); return 1;
}

// ---- جدول hind
int h_log(lua_State* L) {
    auto* im = impl(L);
    int n = lua_gettop(L);
    luaL_Buffer b; luaL_buffinit(L, &b);
    for (int i = 1; i <= n; ++i) {
        if (i > 1) luaL_addchar(&b, '\t');
        luaL_tolstring(L, i, nullptr);
        luaL_addvalue(&b);
    }
    luaL_pushresult(&b);
    size_t len = 0; const char* s = lua_tolstring(L, -1, &len);
    if (im->logs.size() < im->lim.maxLogLines) {
        if (len > 2000) im->logs.emplace_back(std::string(s, 2000) + "…"); else im->logs.emplace_back(s, len);
    } else if (!im->logFull) { im->logFull = true; im->logs.emplace_back("[تجاوز حد السجل؛ تُجوهل الرسائل التالية]"); }
    return 0;
}
int h_find(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    GameObject* g = impl(L)->scene.findByName(name);
    if (!g) lua_pushnil(L); else pushObj(L, g->id());
    return 1;
}
int h_time(lua_State* L) { lua_pushnumber(L, impl(L)->time); return 1; }
int h_dt(lua_State* L) { lua_pushnumber(L, impl(L)->lastDt); return 1; }
int h_random(lua_State* L) {
    auto* im = impl(L);
    unsigned x = im->rng; x ^= x << 13; x ^= x >> 17; x ^= x << 5; im->rng = x;
    lua_pushnumber(L, (x >> 8) / 16777216.0); return 1;
}
int h_raycast(lua_State* L) {
    auto* im = impl(L);
    float v[7];
    for (int i = 0; i < 7; ++i) v[i] = checkFinite(L, i + 1);
    Vec3 o{v[0], v[1], v[2]}, d{v[3], v[4], v[5]};
    if (d.length() < 1e-9f) return luaL_error(L, "اتجاه الشعاع صفري");
    if (!(v[6] > 0)) return luaL_error(L, "المسافة القصوى يجب أن تكون موجبة");
    RaycastHit h;
    if (!im->physics || !im->physics->raycast(o, d, v[6], h)) { lua_pushnil(L); return 1; }
    lua_createtable(L, 0, 8);
    pushObj(L, h.object->id()); lua_setfield(L, -2, "object");
    lua_pushnumber(L, h.distance); lua_setfield(L, -2, "distance");
    lua_pushnumber(L, h.point.x); lua_setfield(L, -2, "px"); lua_pushnumber(L, h.point.y); lua_setfield(L, -2, "py"); lua_pushnumber(L, h.point.z); lua_setfield(L, -2, "pz");
    lua_pushnumber(L, h.normal.x); lua_setfield(L, -2, "nx"); lua_pushnumber(L, h.normal.y); lua_setfield(L, -2, "ny"); lua_pushnumber(L, h.normal.z); lua_setfield(L, -2, "nz");
    return 1;
}

const luaL_Reg kObjMethods[] = {
    {"get_name", o_get_name}, {"get_position", o_get_position}, {"set_position", o_set_position},
    {"get_rotation", o_get_rotation}, {"set_rotation", o_set_rotation}, {"get_scale", o_get_scale}, {"set_scale", o_set_scale},
    {"set_active", o_set_active}, {"is_active", o_is_active}, {"is_valid", o_is_valid}, {"get_parent", o_get_parent}, {"find_child", o_find_child},
    {nullptr, nullptr}};
const luaL_Reg kHind[] = {{"log", h_log}, {"find", h_find}, {"time", h_time}, {"dt", h_dt}, {"random", h_random}, {"raycast", h_raycast}, {nullptr, nullptr}};

// يشغّل دالة على قمة المكدس (nargs وسائط فوقها) مع تصفير الميزانية. يعيد "" عند النجاح.
std::string protectedCall(ScriptEngine::Impl* im, int nargs, int nres = 0) {
    im->budget = im->lim.maxInstructions; im->aborted = false;
    if (lua_pcall(im->L, nargs, nres, 0) != LUA_OK) {
        size_t len = 0; const char* m = lua_tolstring(im->L, -1, &len);
        std::string msg = m ? std::string(m, std::min<size_t>(len, 2000)) : "خطأ غير معروف";
        lua_pop(im->L, 1);
        return msg.empty() ? "خطأ" : msg;
    }
    return "";
}

}  // namespace

ScriptEngine::ScriptEngine(Scene& scene, PhysicsWorld* physics, ScriptLimits limits, unsigned seed)
    : impl_(new Impl(scene, physics, limits, seed)) {
    Impl* im = impl_.get();
    im->L = lua_newstate(allocf, im);
    lua_State* L = im->L;
    *static_cast<Impl**>(lua_getextraspace(L)) = im;
    lua_sethook(L, hookf, LUA_MASKCOUNT, kHookCount);
    // مكتبات آمنة فقط (لا io/os/package/debug)
    const luaL_Reg libs[] = {{LUA_GNAME, luaopen_base}, {LUA_COLIBNAME, luaopen_coroutine}, {LUA_TABLIBNAME, luaopen_table},
                             {LUA_STRLIBNAME, luaopen_string}, {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8}, {nullptr, nullptr}};
    for (const luaL_Reg* l = libs; l->func; ++l) { luaL_requiref(L, l->name, l->func, 1); lua_pop(L, 1); }
    // ميتاتيبل الكائنات
    luaL_newmetatable(L, kObjMeta);
    lua_newtable(L); luaL_setfuncs(L, kObjMethods, 0); lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, o_eq); lua_setfield(L, -2, "__eq");
    lua_pushcfunction(L, o_tostring); lua_setfield(L, -2, "__tostring");
    lua_pushstring(L, "locked"); lua_setfield(L, -2, "__metatable");
    lua_pop(L, 1);
    // جدول hind المشترك (يُنسخ لكل سكربت)
    lua_newtable(L); luaL_setfuncs(L, kHind, 0); im->hindRef = luaL_ref(L, LUA_REGISTRYINDEX);
    // bootstrap
    if (luaL_loadbuffer(L, kBootstrap, std::strlen(kBootstrap), "=bootstrap") == LUA_OK) {
        lua_pushcfunction(L, l_aborted); lua_pushinteger(L, static_cast<lua_Integer>(seed));
        im->budget = 1000000000L; im->aborted = false;
        if (lua_pcall(L, 2, 1, 0) == LUA_OK) im->makeEnvRef = luaL_ref(L, LUA_REGISTRYINDEX); else lua_pop(L, 1);
    } else lua_pop(L, 1);
}

ScriptEngine::~ScriptEngine() { if (impl_ && impl_->L) lua_close(impl_->L); }

Result ScriptEngine::attach(GameObject* go, const std::string& name, const std::string& source) {
    Impl* im = impl_.get(); lua_State* L = im->L;
    if (!go) return Result::Fail("الكائن غير صالح");
    if (name.empty() || name.size() > 128) return Result::Fail("اسم السكربت غير صالح");
    if (source.size() > im->lim.maxSourceBytes) return Result::Fail(name + ": السكربت أكبر من الحد المسموح");
    if (im->makeEnvRef == LUA_NOREF) return Result::Fail("آلة Lua لم تُهيّأ");
    int top = lua_gettop(L);
    std::string chunk = "=" + name;
    if (luaL_loadbufferx(L, source.data(), source.size(), chunk.c_str(), "t") != LUA_OK) {
        std::string m = lua_tostring(L, -1) ? lua_tostring(L, -1) : "خطأ في الترجمة"; lua_settop(L, top);
        return Result::Fail(m);
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, im->makeEnvRef);
    pushObj(L, go->id());
    lua_rawgeti(L, LUA_REGISTRYINDEX, im->hindRef);
    std::string err = protectedCall(im, 2, 1);
    if (!err.empty()) { lua_settop(L, top); return Result::Fail(name + ": " + err); }
    // المكدس: chunk, env
    lua_pushvalue(L, -1);
    int envRef = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_setupvalue(L, -2, 1);   // يضبط _ENV للـchunk (ويسحب env)
    err = protectedCall(im, 0);
    if (!err.empty()) { luaL_unref(L, LUA_REGISTRYINDEX, envRef); lua_settop(L, top); return Result::Fail(err); }
    LuaScript s; s.owner = go->id(); s.name = name; s.envRef = envRef;
    auto grab = [&](const char* fn) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, envRef); lua_getfield(L, -1, fn);
        int ref = lua_isfunction(L, -1) ? luaL_ref(L, LUA_REGISTRYINDEX) : (lua_pop(L, 1), LUA_NOREF);
        lua_pop(L, 1);
        return ref;
    };
    s.fnStart = grab("start"); s.fnUpdate = grab("update"); s.fnEnter = grab("on_trigger_enter");
    s.fnStay = grab("on_trigger_stay"); s.fnExit = grab("on_trigger_exit");
    lua_settop(L, top);
    im->scripts.push_back(std::move(s));
    return Result::Ok();
}

int ScriptEngine::attachSceneScripts(Project& project) {
    Impl* im = impl_.get(); int n = 0;
    for (GameObject* g : im->scene.traverse()) {
        if (!g->activeInHierarchy()) continue;
        auto* sc = g->getComponent<Script>();
        if (!sc || !sc->enabled) continue;
        const AssetRecord* rec = project.assets().findByGuid(sc->source);
        if (!rec) { im->errors.push_back({g->name(), "أصل السكربت غير موجود"}); continue; }
        std::string text, err;
        if (!fs::readFile(project.root() / rec->path, text, &err, im->lim.maxSourceBytes)) { im->errors.push_back({rec->path, "تعذّرت قراءة السكربت: " + err}); continue; }
        Result r = attach(g, rec->path, text);
        if (!r) im->errors.push_back({rec->path, r.error}); else ++n;
    }
    return n;
}

bool ScriptEngine::update(float dt) {
    Impl* im = impl_.get(); lua_State* L = im->L;
    if (!(dt >= 0) || !std::isfinite(dt) || dt > 1.0f) return false;
    im->lastDt = dt; im->time += dt;
    for (auto& s : im->scripts) {
        if (s.disabled) continue;
        GameObject* g = im->scene.findById(s.owner);
        if (!g || !g->activeInHierarchy()) continue;
        auto run = [&](int ref, bool withDt) {
            if (ref == LUA_NOREF) return true;
            lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
            if (withDt) lua_pushnumber(L, dt);
            std::string err = protectedCall(im, withDt ? 1 : 0);
            if (!err.empty()) { im->errors.push_back({s.name, err}); s.disabled = true; return false; }
            return true;
        };
        if (!s.started) { s.started = true; if (!run(s.fnStart, false)) continue; }
        run(s.fnUpdate, true);
    }
    return true;
}

void ScriptEngine::notifyTrigger(const Guid& a, const Guid& b, TriggerEvent::Kind kind) {
    Impl* im = impl_.get(); lua_State* L = im->L;
    for (auto& s : im->scripts) {
        if (s.disabled) continue;
        Guid other;
        if (s.owner == a) other = b; else if (s.owner == b) other = a; else continue;
        if (!im->scene.findById(s.owner) || !im->scene.findById(other)) continue;
        int ref = kind == TriggerEvent::Enter ? s.fnEnter : (kind == TriggerEvent::Stay ? s.fnStay : s.fnExit);
        if (ref == LUA_NOREF) continue;
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref); pushObj(L, other);
        std::string err = protectedCall(im, 1);
        if (!err.empty()) { im->errors.push_back({s.name, err}); s.disabled = true; }
    }
}

const std::vector<std::string>& ScriptEngine::logs() const { return impl_->logs; }
const std::vector<ScriptError>& ScriptEngine::errors() const { return impl_->errors; }
size_t ScriptEngine::scriptCount() const { return impl_->scripts.size(); }
size_t ScriptEngine::activeScriptCount() const { size_t n = 0; for (auto& s : impl_->scripts) if (!s.disabled) ++n; return n; }
double ScriptEngine::time() const { return impl_->time; }

// ---------------------------------------------------------------- Script component
Json Script::serialize() const {
    Json j = Json::object();
    j.set("source", Json(source.isNull() ? std::string() : source.toString())); j.set("enabled", Json(enabled));
    return j;
}
bool Script::deserialize(const Json& d, std::string* err) {
    Script t; std::string g = d.at("source").asString("");
    if (!g.empty() && !Guid::parse(g, t.source)) { if (err) *err = "معرّف السكربت غير صالح"; return false; }
    if (d.has("enabled")) { if (!d.at("enabled").isBool()) { if (err) *err = "enabled يجب أن يكون منطقياً"; return false; } t.enabled = d.at("enabled").asBool(true); }
    t.owner_ = owner_; *this = t; return true;
}

}  // namespace hind
