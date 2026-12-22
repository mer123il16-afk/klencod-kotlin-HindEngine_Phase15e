#include "hind/editor/Command.h"
#include "hind/Prefab.h"

#include <algorithm>
#include <functional>
#include <set>

namespace hind {

// ------------------------------------------------------------ CommandStack
void CommandStack::record(std::unique_ptr<Command> c) {
    if (cleanPos_ > static_cast<long>(pos_)) cleanPos_ = -1;  // الفرع المحذوف كان يحوي نقطة الحفظ
    cmds_.resize(pos_);
    if (pos_ > 0 && cleanPos_ != static_cast<long>(pos_) && cmds_[pos_ - 1]->mergeWith(*c)) return;
    cmds_.push_back(std::move(c));
    ++pos_;
    if (cmds_.size() > limit_) {
        cmds_.erase(cmds_.begin());
        --pos_;
        if (cleanPos_ >= 0) --cleanPos_;
        if (cleanPos_ < 0) cleanPos_ = -1;
    }
}

bool CommandStack::execute(std::unique_ptr<Command> c, Scene& s) {
    if (!c || !c->apply(s)) return false;
    record(std::move(c));
    return true;
}
void CommandStack::pushDone(std::unique_ptr<Command> c) { if (c) record(std::move(c)); }

bool CommandStack::undo(Scene& s) {
    if (!canUndo()) return false;
    cmds_[pos_ - 1]->revert(s);
    --pos_;
    return true;
}
bool CommandStack::redo(Scene& s) {
    if (!canRedo()) return false;
    if (!cmds_[pos_]->apply(s)) return false;
    ++pos_;
    return true;
}

// ------------------------------------------------------------------- أدوات
namespace {

GameObject* find(Scene& s, const Guid& id) { return id.isNull() ? nullptr : s.findById(id); }
Guid parentIdOf(const GameObject* g) { return g->parent() ? g->parent()->id() : Guid(); }

struct Entry {
    Json snapshot;
    Guid parent;
    int index = 0;
    Guid rootId;
};

Entry captureEntry(Scene& s, GameObject* go) {
    return {s.subtreeToJson(go), parentIdOf(go), static_cast<int>(s.siblingIndex(go)), go->id()};
}

bool restoreEntry(Scene& s, const Entry& e) {
    GameObject* parent = e.parent.isNull() ? nullptr : s.findById(e.parent);
    if (!e.parent.isNull() && !parent) return false;
    GameObject* root = nullptr;
    return s.insertSubtree(e.snapshot, parent, e.index, root).ok;
}

// ----------------------------------------------------- إضافة كائنات (إنشاء/تكرار)
class AddObjectsCmd : public Command {
public:
    using Producer = std::function<bool(Scene&, std::vector<GameObject*>&)>;
    AddObjectsCmd(std::string label, Producer p) : label_(std::move(label)), producer_(std::move(p)) {}
    bool apply(Scene& s) override {
        if (!done_) {
            std::vector<GameObject*> roots;
            if (!producer_(s, roots) || roots.empty()) return false;
            for (auto* r : roots) entries_.push_back(captureEntry(s, r));
            done_ = true;
            return true;
        }
        size_t restored = 0;
        for (auto& e : entries_) {
            if (!restoreEntry(s, e)) break;
            ++restored;
        }
        if (restored != entries_.size()) {  // تراجع جزئي
            for (size_t i = restored; i-- > 0;) if (auto* g = s.findById(entries_[i].rootId)) s.destroyObject(g);
            return false;
        }
        return true;
    }
    void revert(Scene& s) override {
        for (size_t i = entries_.size(); i-- > 0;)
            if (auto* g = s.findById(entries_[i].rootId)) s.destroyObject(g);
    }
    std::string label() const override { return label_; }
    std::vector<Guid> produced() const override {
        std::vector<Guid> v;
        for (auto& e : entries_) v.push_back(e.rootId);
        return v;
    }
private:
    std::string label_;
    Producer producer_;
    std::vector<Entry> entries_;
    bool done_ = false;
};

// ------------------------------------------------------------------ حذف
class DeleteObjectsCmd : public Command {
public:
    explicit DeleteObjectsCmd(std::vector<Guid> ids) : ids_(std::move(ids)) {}
    bool apply(Scene& s) override {
        if (!captured_) {
            std::set<Guid> want(ids_.begin(), ids_.end());
            std::vector<GameObject*> tops;
            for (auto& id : ids_) {
                GameObject* g = find(s, id);
                if (!g) continue;
                bool nested = false;
                for (GameObject* p = g->parent(); p; p = p->parent()) if (want.count(p->id())) { nested = true; break; }
                if (!nested) tops.push_back(g);
            }
            if (tops.empty()) return false;
            for (auto* g : tops) {
                entries_.push_back(captureEntry(s, g));  // الفهرس وقت الحذف الفعلي
                s.destroyObject(g);
            }
            captured_ = true;
            return true;
        }
        for (auto& e : entries_) if (auto* g = s.findById(e.rootId)) s.destroyObject(g);
        return true;
    }
    void revert(Scene& s) override {
        for (size_t i = entries_.size(); i-- > 0;) restoreEntry(s, entries_[i]);
    }
    std::string label() const override { return "حذف"; }
private:
    std::vector<Guid> ids_;
    std::vector<Entry> entries_;
    bool captured_ = false;
};

// ------------------------------------------------------------- خصائص بسيطة
class SetTransformCmd : public Command {
public:
    SetTransformCmd(Guid id, Transform b, Transform a) : id_(id), before_(b), after_(a) {}
    bool apply(Scene& s) override { auto* g = find(s, id_); if (!g) return false; g->transform = after_; return true; }
    void revert(Scene& s) override { if (auto* g = find(s, id_)) g->transform = before_; }
    std::string label() const override { return "تحويل"; }
private:
    Guid id_; Transform before_, after_;
};

class RenameCmd : public Command {
public:
    RenameCmd(Guid id, std::string n) : id_(id), after_(std::move(n)) {}
    bool apply(Scene& s) override { auto* g = find(s, id_); if (!g) return false; if (!captured_) { before_ = g->name(); captured_ = true; } g->setName(after_); return true; }
    void revert(Scene& s) override { if (auto* g = find(s, id_)) g->setName(before_); }
    std::string label() const override { return "إعادة تسمية"; }
private:
    Guid id_; std::string before_, after_; bool captured_ = false;
};

class SetActiveCmd : public Command {
public:
    SetActiveCmd(Guid id, bool a) : id_(id), after_(a) {}
    bool apply(Scene& s) override { auto* g = find(s, id_); if (!g) return false; before_ = g->active(); g->setActive(after_); return true; }
    void revert(Scene& s) override { if (auto* g = find(s, id_)) g->setActive(before_); }
    std::string label() const override { return "تفعيل/تعطيل"; }
private:
    Guid id_; bool before_ = true, after_;
};

class ReparentCmd : public Command {
public:
    ReparentCmd(Guid id, Guid np, int idx) : id_(id), newParent_(np), newIndex_(idx) {}
    bool apply(Scene& s) override {
        GameObject* g = find(s, id_);
        if (!g) return false;
        GameObject* np = newParent_.isNull() ? nullptr : find(s, newParent_);
        if (!newParent_.isNull() && !np) return false;
        Guid oldParent = parentIdOf(g);
        int oldIndex = static_cast<int>(s.siblingIndex(g));
        Transform oldT = g->transform;
        if (!s.setParent(g, np, true)) return false;
        if (newIndex_ >= 0) s.setSiblingIndex(g, static_cast<size_t>(newIndex_));
        if (!captured_) { oldParent_ = oldParent; oldIndex_ = oldIndex; oldT_ = oldT; captured_ = true; }
        return true;
    }
    void revert(Scene& s) override {
        GameObject* g = find(s, id_);
        if (!g) return;
        GameObject* op = oldParent_.isNull() ? nullptr : find(s, oldParent_);
        s.setParent(g, op, false);
        g->transform = oldT_;
        s.setSiblingIndex(g, static_cast<size_t>(oldIndex_));
    }
    std::string label() const override { return "تغيير الأب"; }
private:
    Guid id_, newParent_, oldParent_;
    int newIndex_, oldIndex_ = 0;
    Transform oldT_;
    bool captured_ = false;
};

// ----------------------------------------------------------------- المكوّنات
class SetComponentDataCmd : public Command {
public:
    SetComponentDataCmd(Guid id, size_t idx, Json after) : id_(id), idx_(idx), after_(std::move(after)) {}
    bool apply(Scene& s) override {
        auto* g = find(s, id_);
        if (!g || idx_ >= g->components().size()) return false;
        Component* c = g->components()[idx_].get();
        Json before = c->serialize();
        std::string err;
        if (!c->deserialize(after_, &err)) return false;
        before_ = before;
        return true;
    }
    void revert(Scene& s) override {
        auto* g = find(s, id_);
        if (g && idx_ < g->components().size()) g->components()[idx_]->deserialize(before_, nullptr);
    }
    std::string label() const override { return "تعديل مكوّن"; }
private:
    Guid id_; size_t idx_; Json before_, after_;
};

std::unique_ptr<Component> makeComponent(const std::string& type, const Json& data) {
    auto c = ComponentRegistry::instance().create(type);
    if (!c) return std::make_unique<UnknownComponent>(type, data);
    if (!data.isNull()) c->deserialize(data, nullptr);
    return c;
}

class AddComponentCmd : public Command {
public:
    AddComponentCmd(Guid id, std::string type) : id_(id), type_(std::move(type)) {}
    bool apply(Scene& s) override {
        auto* g = find(s, id_);
        if (!g || !ComponentRegistry::instance().isRegistered(type_)) return false;
        if (!captured_) { index_ = g->components().size(); captured_ = true; }
        g->insertComponent(index_, makeComponent(type_, data_));
        return true;
    }
    void revert(Scene& s) override {
        auto* g = find(s, id_);
        if (g && index_ < g->components().size()) {
            data_ = g->components()[index_]->serialize();
            g->removeComponent(g->components()[index_].get());
        }
    }
    std::string label() const override { return "إضافة مكوّن"; }
private:
    Guid id_; std::string type_; Json data_; size_t index_ = 0; bool captured_ = false;
};

class RemoveComponentCmd : public Command {
public:
    RemoveComponentCmd(Guid id, size_t idx) : id_(id), idx_(idx) {}
    bool apply(Scene& s) override {
        auto* g = find(s, id_);
        if (!g || idx_ >= g->components().size()) return false;
        Component* c = g->components()[idx_].get();
        type_ = c->typeName();
        data_ = c->serialize();
        g->removeComponent(c);
        return true;
    }
    void revert(Scene& s) override {
        if (auto* g = find(s, id_)) g->insertComponent(idx_, makeComponent(type_, data_));
    }
    std::string label() const override { return "حذف مكوّن"; }
private:
    Guid id_; size_t idx_; std::string type_; Json data_;
};

}  // namespace

std::unique_ptr<Command> makeCreateObject(const std::string& name, const Guid& parent) {
    return std::make_unique<AddObjectsCmd>("إنشاء كائن", [name, parent](Scene& s, std::vector<GameObject*>& out) {
        GameObject* p = parent.isNull() ? nullptr : s.findById(parent);
        if (!parent.isNull() && !p) return false;
        GameObject* g = s.createObject(name, p);
        if (!g) return false;
        out.push_back(g);
        return true;
    });
}

std::unique_ptr<Command> makeCreateMeshObject(const std::string& name, const Guid& parent, const Guid& mesh) {
    return std::make_unique<AddObjectsCmd>("إنشاء مجسّم", [name, parent, mesh](Scene& s, std::vector<GameObject*>& out) {
        GameObject* p = parent.isNull() ? nullptr : s.findById(parent);
        if (!parent.isNull() && !p) return false;
        GameObject* g = s.createObject(name, p);
        if (!g) return false;
        g->addComponent<MeshRenderer>()->mesh = mesh;
        out.push_back(g);
        return true;
    });
}

std::unique_ptr<Command> makeInstantiatePrefab(const Json& prefab, const Guid& source, const Guid& parent) {
    return std::make_unique<AddObjectsCmd>("إنشاء من Prefab", [prefab, source, parent](Scene& s, std::vector<GameObject*>& out) {
        GameObject* p = parent.isNull() ? nullptr : s.findById(parent);
        if (!parent.isNull() && !p) return false;
        GameObject* root = nullptr;
        if (!instantiatePrefab(s, prefab, p, source, root)) return false;
        out.push_back(root);
        return true;
    });
}

std::unique_ptr<Command> makeDuplicateObjects(std::vector<Guid> ids) {
    return std::make_unique<AddObjectsCmd>("تكرار", [ids](Scene& s, std::vector<GameObject*>& out) {
        std::set<Guid> want(ids.begin(), ids.end());
        for (auto& id : ids) {
            GameObject* g = s.findById(id);
            if (!g) continue;
            bool nested = false;
            for (GameObject* p = g->parent(); p; p = p->parent()) if (want.count(p->id())) { nested = true; break; }
            if (nested) continue;
            if (GameObject* d = s.duplicate(g)) out.push_back(d);
        }
        return !out.empty();
    });
}

std::unique_ptr<Command> makeDeleteObjects(std::vector<Guid> ids) { return std::make_unique<DeleteObjectsCmd>(std::move(ids)); }
std::unique_ptr<Command> makeSetTransform(const Guid& id, const Transform& b, const Transform& a) { return std::make_unique<SetTransformCmd>(id, b, a); }
std::unique_ptr<Command> makeRename(const Guid& id, const std::string& n) { return std::make_unique<RenameCmd>(id, n); }
std::unique_ptr<Command> makeSetActive(const Guid& id, bool a) { return std::make_unique<SetActiveCmd>(id, a); }
std::unique_ptr<Command> makeReparent(const Guid& id, const Guid& np, int idx) { return std::make_unique<ReparentCmd>(id, np, idx); }
std::unique_ptr<Command> makeSetComponentData(const Guid& id, size_t i, const Json& a) { return std::make_unique<SetComponentDataCmd>(id, i, a); }
std::unique_ptr<Command> makeAddComponent(const Guid& id, const std::string& t) { return std::make_unique<AddComponentCmd>(id, t); }
std::unique_ptr<Command> makeRemoveComponent(const Guid& id, size_t i) { return std::make_unique<RemoveComponentCmd>(id, i); }

}  // namespace hind
