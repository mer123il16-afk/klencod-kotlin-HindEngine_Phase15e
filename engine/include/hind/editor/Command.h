#pragma once
#include <memory>
#include <string>
#include <vector>

#include "hind/GameObject.h"
#include "hind/Scene.h"

namespace hind {

// أمر قابل للتراجع. apply يُستدعى للتنفيذ وإعادة التنفيذ؛ revert للتراجع.
class Command {
public:
    virtual ~Command() = default;
    virtual bool apply(Scene& s) = 0;   // يعيد false عند الفشل بدون تغيير المشهد
    virtual void revert(Scene& s) = 0;
    virtual std::string label() const = 0;
    virtual bool mergeWith(const Command&) { return false; }
    virtual std::vector<Guid> produced() const { return {}; }  // معرّفات الكائنات الجديدة (للتحديد)
};

class CommandStack {
public:
    explicit CommandStack(size_t limit = 200) : limit_(limit) {}
    bool execute(std::unique_ptr<Command> c, Scene& s);  // ينفّذ ثم يسجّل
    void pushDone(std::unique_ptr<Command> c);           // أمر نُفّذ فعلاً (مثل السحب)
    bool undo(Scene& s);
    bool redo(Scene& s);
    bool canUndo() const { return pos_ > 0; }
    bool canRedo() const { return pos_ < cmds_.size(); }
    std::string undoLabel() const { return canUndo() ? cmds_[pos_ - 1]->label() : std::string(); }
    std::string redoLabel() const { return canRedo() ? cmds_[pos_]->label() : std::string(); }
    void clear() { cmds_.clear(); pos_ = 0; cleanPos_ = 0; }
    void markClean() { cleanPos_ = static_cast<long>(pos_); }
    bool isDirty() const { return cleanPos_ != static_cast<long>(pos_); }
    size_t size() const { return cmds_.size(); }
    const Command* last() const { return pos_ ? cmds_[pos_ - 1].get() : nullptr; }

private:
    void record(std::unique_ptr<Command> c);
    std::vector<std::unique_ptr<Command>> cmds_;
    size_t pos_ = 0;
    long cleanPos_ = 0;  // -1 = نقطة الحفظ لم تعد قابلة للوصول
    size_t limit_;
};

// مصانع الأوامر
std::unique_ptr<Command> makeCreateObject(const std::string& name, const Guid& parent);
// ينشئ كائناً بمكوّن MeshRenderer يشير إلى الشبكة (خطوة تراجع واحدة)
std::unique_ptr<Command> makeCreateMeshObject(const std::string& name, const Guid& parent, const Guid& mesh);
// ينسخ Prefab (وثيقة hindprefab) بمعرّفات جديدة كخطوة تراجع واحدة
std::unique_ptr<Command> makeInstantiatePrefab(const Json& prefab, const Guid& source, const Guid& parent);
std::unique_ptr<Command> makeDeleteObjects(std::vector<Guid> ids);
std::unique_ptr<Command> makeDuplicateObjects(std::vector<Guid> ids);
std::unique_ptr<Command> makeSetTransform(const Guid& id, const Transform& before, const Transform& after);
std::unique_ptr<Command> makeRename(const Guid& id, const std::string& name);
std::unique_ptr<Command> makeSetActive(const Guid& id, bool active);
std::unique_ptr<Command> makeReparent(const Guid& id, const Guid& newParent, int newIndex);
std::unique_ptr<Command> makeSetComponentData(const Guid& id, size_t index, const Json& after);
std::unique_ptr<Command> makeAddComponent(const Guid& id, const std::string& type);
std::unique_ptr<Command> makeRemoveComponent(const Guid& id, size_t index);

}  // namespace hind
