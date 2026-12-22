#pragma once
// السكربت البصري: رسم كتل JSON ("hindvisual" v1) يُحوَّل إلى Lua آمن (لا يمكن حقن شيفرة: كل الأسماء والقيم تُتحقق وتُهرَّب).
#include <string>
#include <vector>

#include "hind/FileSystem.h"
#include "hind/Json.h"

namespace hind {

// الأحداث: start, update, trigger_enter, trigger_stay, trigger_exit
// الإجراءات: translate/rotate/set_position/set_rotation/set_scale (x,y,z)، set_var، if، repeat، log، set_active
// التعبيرات: رقم/نص/منطقي، {var}، {op:add|sub|mul|div|mod|lt|gt|le|ge|eq|ne|and|or|not|min|max}، {call:dt|time|random}، {prop:position.x|...|name|other.name}
Result generateLuaFromGraph(const Json& graph, std::string& outLua, std::vector<std::string>& warnings);

}  // namespace hind
