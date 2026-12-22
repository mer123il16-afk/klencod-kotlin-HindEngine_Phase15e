#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "hind/FileSystem.h"

namespace hind {

// عقدة YAML خالية من فقدان: كل القيم النصية تبقى نصوصاً (حتى لا يُفسد معرّف 32 رقماً مثلاً)،
// ويُحوَّل للرقم عند الطلب فقط.
struct YNode {
    enum class Kind { Null, Scalar, Map, Seq } kind = Kind::Null;
    std::string s;
    std::vector<std::pair<std::string, YNode>> map;
    std::vector<YNode> seq;

    bool isNull() const { return kind == Kind::Null; }
    bool isMap() const { return kind == Kind::Map; }
    bool isSeq() const { return kind == Kind::Seq; }
    bool isScalar() const { return kind == Kind::Scalar; }
    size_t size() const { return isSeq() ? seq.size() : (isMap() ? map.size() : 0); }
    const YNode* find(const std::string& key) const;
    const YNode& at(const std::string& key) const;  // عقدة Null ثابتة إن غاب المفتاح
    const YNode& operator[](size_t i) const;
    std::string str(const std::string& def = "") const { return isScalar() ? s : def; }
    double num(double def = 0) const;
    int64_t i64(int64_t def = 0) const;
    bool boolean(bool def = false) const;
};

struct UnityDoc {
    int classId = 0;        // من "!u!<id>"
    int64_t fileId = 0;     // من "&<id>"
    bool stripped = false;
    std::string className;  // المفتاح الأعلى، مثل GameObject
    YNode body;             // قيمة المفتاح الأعلى
};

constexpr int kMaxYamlDepth = 64;

// يحلّل ملف Unity بصيغة YAML النصية (.unity .prefab .mat .meta .asset ...).
// يرفض الصيغة الثنائية برسالة واضحة، ويحدّ العمق وعدد المستندات.
Result parseUnityYaml(const std::string& text, std::vector<UnityDoc>& docs, size_t maxDocs = 1000000);

}  // namespace hind
