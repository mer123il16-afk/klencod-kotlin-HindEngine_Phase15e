#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hind {

// JSON خفيف: يحافظ على ترتيب المفاتيح، يحدّ العمق، ويرفض المدخلات المشوّهة.
class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json() = default;
    Json(bool v) : type_(Type::Bool), b_(v) {}
    Json(int v) : type_(Type::Number), n_(v) {}
    Json(int64_t v) : type_(Type::Number), n_(static_cast<double>(v)) {}
    Json(uint64_t v) : type_(Type::Number), n_(static_cast<double>(v)) {}
    Json(double v) : type_(Type::Number), n_(v) {}
    Json(float v);  // يحوّل عبر أقصر تمثيل عشري حتى لا تظهر أرقام زائدة (0.1 وليس 0.10000000149)
    Json(const char* v) : type_(Type::String), s_(v) {}
    Json(std::string v) : type_(Type::String), s_(std::move(v)) {}

    static Json array() { Json j; j.type_ = Type::Array; return j; }
    static Json object() { Json j; j.type_ = Type::Object; return j; }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool(bool def = false) const { return isBool() ? b_ : def; }
    double asNumber(double def = 0) const { return isNumber() ? n_ : def; }
    int asInt(int def = 0) const { return isNumber() ? static_cast<int>(n_) : def; }
    float asFloat(float def = 0) const { return isNumber() ? static_cast<float>(n_) : def; }
    const std::string& asString() const { return s_; }  // فارغة إن لم تكن نصاً
    std::string asString(const std::string& def) const { return isString() ? s_ : def; }

    // مصفوفة
    size_t size() const { return isArray() ? a_.size() : (isObject() ? o_.size() : 0); }
    const Json& operator[](size_t i) const { return i < a_.size() ? a_[i] : nullJson(); }
    void push(Json v) { if (isArray()) a_.push_back(std::move(v)); }
    const std::vector<Json>& items() const { return a_; }

    // كائن
    bool has(const std::string& k) const { return find(k) != nullptr; }
    const Json& at(const std::string& k) const { const Json* p = find(k); return p ? *p : nullJson(); }
    const Json* find(const std::string& k) const;
    void set(const std::string& k, Json v);
    const std::vector<std::pair<std::string, Json>>& members() const { return o_; }

    // ترميز: indent < 0 مضغوط، وإلا مسافات بادئة.
    std::string dump(int indent = -1) const;

    // تحليل صارم. يعيد false ويملأ err عند أي خطأ.
    static bool parse(std::string_view text, Json& out, std::string* err = nullptr, int maxDepth = 64);

    static const Json& nullJson();

private:
    void dumpTo(std::string& out, int indent, int level) const;

    Type type_ = Type::Null;
    bool b_ = false;
    double n_ = 0;
    std::string s_;
    std::vector<Json> a_;
    std::vector<std::pair<std::string, Json>> o_;
};

}  // namespace hind
