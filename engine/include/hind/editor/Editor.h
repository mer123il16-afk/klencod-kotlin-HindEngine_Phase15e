#pragma once
#include <functional>
#include <string>
#include <vector>

#include "hind/editor/Command.h"
#include "hind/editor/EditorCamera.h"
#include "hind/editor/Gizmo.h"

namespace hind {

// حالة المحرر فوق المشهد: تحديد، أدوات، تراجع، كاميرا، سحب Gizmo.
class Editor {
public:
    explicit Editor(Scene& scene) : scene_(scene) {}

    Scene& scene() { return scene_; }
    const Scene& scene() const { return scene_; }
    CommandStack history;
    EditorCamera camera;
    Tool tool = Tool::Move;
    bool snapEnabled = false;
    float moveSnap = 0.5f, rotateSnap = 15.0f, scaleSnap = 0.1f;

    std::function<void()> onChanged;  // بعد كل تعديل ناجح (الحفظ التلقائي)

    void reset();  // مشهد جديد: يمسح التحديد والتاريخ

    // ---- التحديد
    const std::vector<Guid>& selection() const { return selection_; }
    GameObject* primary() const;
    void select(const Guid& id, bool additive = false);
    void clearSelection() { selection_.clear(); }
    bool isSelected(const Guid& id) const;

    // ---- الأوامر (كلها قابلة للتراجع)
    Result createObject(const std::string& name, const Guid& parent = Guid());
    Result instantiatePrefab(const Json& prefab, const Guid& source, const Guid& parent = Guid());
    Result createMeshObject(const std::string& name, const Guid& mesh, const Guid& parent = Guid());
    Result deleteSelection();
    Result duplicateSelection();
    Result rename(const Guid& id, const std::string& name);
    Result setActive(const Guid& id, bool active);
    Result reparent(const Guid& id, const Guid& newParent, int index = -1);
    Result setTransform(const Guid& id, const Transform& t);
    Result addComponent(const Guid& id, const std::string& type);
    Result removeComponent(const Guid& id, size_t index);
    Result setComponentData(const Guid& id, size_t index, const Json& data);
    bool undo();
    bool redo();
    bool dirty() const { return history.isDirty(); }

    // ---- Scene View
    GameObject* pick(float sx, float sy, float w, float h) const;
    void focusSelection();
    GizmoFrame gizmoFrame(const GameObject* go) const;
    bool gizmoBegin(float sx, float sy, float w, float h);
    void gizmoDrag(float sx, float sy, float w, float h);
    void gizmoEnd();
    bool gizmoActive() const { return gizmo_.active(); }
    const Gizmo& gizmo() const { return gizmo_; }

    static Vec3 worldPosition(const GameObject* go);
    // حدود الكائن المحلية (نصف الأبعاد ومركز): من BoxCollider إن وُجد وإلا مكعب وحدة
    static void localBounds(const GameObject* go, Vec3& center, Vec3& half);

private:
    Result run(std::unique_ptr<Command> c);
    void prune();
    void changed() { if (onChanged) onChanged(); }

    Scene& scene_;
    std::vector<Guid> selection_;
    Gizmo gizmo_;
    Guid dragId_;
    Transform dragStart_;
};

}  // namespace hind
