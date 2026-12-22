#pragma once
// قراءة .hmat ("hindmaterial" v1) إلى وصف عرض آمن (قيم مقيّدة).
#include <string>

#include "hind/Ids.h"
#include "hind/Json.h"
#include "hind/render/RenderTypes.h"

namespace hind {

struct MaterialDesc {
    std::string name;
    RenderMaterial render;    // baseColorTexture يملؤه مخزن الموارد لاحقاً
    Guid baseColorTexture;    // أصل الصورة (معرّف HIND)
    bool cutout = false;      // alpha-test غير مدعوم بعد: يُرسم معتماً
    std::string renderMode = "opaque";
};

bool parseMaterial(const Json& j, MaterialDesc& out, std::string* err);

}  // namespace hind
