#pragma once
// مجسّمات مدمجة بمعرّفات محجوزة ثابتة (لا تحتاج ملفاً في المشروع).
#include "hind/Ids.h"
#include "hind/import/MeshData.h"

namespace hind {

enum class BuiltinMesh : uint64_t { Cube = 1, Sphere = 2, Plane = 3 };

Guid builtinMeshGuid(BuiltinMesh k);
bool isBuiltinMeshGuid(const Guid& g, BuiltinMesh* out = nullptr);
MeshData makeBuiltinMesh(BuiltinMesh k);  // مكعب 1×1×1، كرة قطرها 1، مستوى 1×1 في XZ يواجه +y

}  // namespace hind
