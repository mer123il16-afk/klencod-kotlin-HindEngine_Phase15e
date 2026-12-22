#include "TestFramework.h"
#include "hind/Component.h"
#include "hind/Scene.h"
#include "hind/Script.h"
#include "hind/import/UnityConvert.h"

using namespace hind;

namespace {
struct CFx {
    Scene scene; GameObject* go; ScriptEngine eng; ConvertReport rep; std::string lua;
    CFx() : go(nullptr), eng(scene) { registerBuiltinComponents(); go = scene.createObject("Hero"); }
    Result conv(const std::string& cs) { return convertCSharpToLua(cs, lua, rep); }
    Result convAndAttach(const std::string& cs) { Result r = conv(cs); if (!r) return r; return eng.attach(go, "conv.lua", lua); }
    bool warned(const std::string& n) const { for (auto& w : rep.warnings) if (w.find(n) != std::string::npos) return true; return false; }
};
}  // namespace

TEST(cs2lua_rotator_with_fields_and_deltatime) {
    CFx f; CHECK(f.convAndAttach(R"(
using UnityEngine;
public class Rotator : MonoBehaviour {
    public float speed = 90f;
    [SerializeField] private float extra = 10f;
    void Update() { transform.Rotate(0, (speed + extra) * Time.deltaTime, 0); }
})").ok);
    f.eng.update(0.5f); f.eng.update(0.5f);
    CHECK_NEAR(f.go->transform.rotation.toEulerDeg().y, 100, 0.01); CHECK(f.eng.errors().empty());
}
TEST(cs2lua_allman_braces_if_else_for_and_locals) {
    CFx f; CHECK(f.convAndAttach(R"(
public class Counter : MonoBehaviour
{
    int total = 0;
    void Start()
    {
        for (int i = 0; i < 5; i++)
        {
            total += i;
        }
        if (total > 100)
        {
            Debug.Log("huge");
        }
        else if (total == 10)
        {
            Debug.Log("ten " + total);
        }
        else
        {
            Debug.Log("other");
        }
        bool flag = total >= 10 && !(total != 10);
        if (flag) Debug.Log("flag");
        int k = 3;
        while (k > 0) { k--; }
        Debug.Log("k=" + k);
    }
})").ok);
    f.eng.update(0.1f);
    CHECK_EQ(f.eng.logs().size(), 3u); CHECK(f.eng.logs()[0] == "ten 10"); CHECK(f.eng.logs()[1] == "flag"); CHECK(f.eng.logs()[2] == "k=0");
    CHECK(f.eng.errors().empty());
}
TEST(cs2lua_transform_assignments_and_property_reads) {
    CFx f; CHECK(f.convAndAttach(R"(
public class Mover : MonoBehaviour {
    void Start() {
        transform.position = new Vector3(1f, 2f, 3f);
        transform.localScale = new Vector3(2, 2, 2);
        transform.Translate(0, 1, 0);
        float h = transform.position.y;
        gameObject.SetActive(h > 100);
        Debug.Log(gameObject.name + " " + Mathf.Floor(Mathf.Sqrt(16f)));
    }
})").ok);
    f.eng.update(0.1f);
    CHECK_NEAR(f.go->transform.position.y, 3, 1e-5); CHECK_NEAR(f.go->transform.scale.x, 2, 1e-5); CHECK(!f.go->active());
    CHECK(f.eng.logs()[0] == "Hero 4");
}
TEST(cs2lua_trigger_methods_map_to_callbacks) {
    CFx f; GameObject* z = f.scene.createObject("Zone");
    CHECK(f.convAndAttach(R"(
public class Door : MonoBehaviour {
    void OnTriggerEnter(Collider other) { Debug.Log("in " + other.gameObject.name); }
    void OnTriggerExit(Collider c) { Debug.Log("out " + c.name); }
})").ok);
    f.eng.notifyTrigger(f.go->id(), z->id(), TriggerEvent::Enter); f.eng.notifyTrigger(f.go->id(), z->id(), TriggerEvent::Exit);
    CHECK_EQ(f.eng.logs().size(), 2u); CHECK(f.eng.logs()[0] == "in Zone"); CHECK(f.eng.logs()[1] == "out Zone");
}
TEST(cs2lua_awake_and_start_merge_in_order) {
    CFx f; CHECK(f.convAndAttach("public class A : MonoBehaviour { void Start() { Debug.Log(\"start\"); } void Awake() { Debug.Log(\"awake\"); } }").ok);
    f.eng.update(0.1f); CHECK_EQ(f.eng.logs().size(), 2u);
    bool awakeFirst = f.eng.logs()[0] == "awake"; CHECK(awakeFirst);   // Awake قبل Start دائماً
}
TEST(cs2lua_unsupported_lines_are_flagged_not_guessed) {
    CFx f; CHECK(f.convAndAttach(R"(
public class Bad : MonoBehaviour {
    public Transform target;
    private Rigidbody rb;
    void Start() {
        rb = GetComponent<Rigidbody>();
        rb.AddForce(Vector3.up * 5);
        StartCoroutine(Wait());
        Debug.Log("still works");
    }
    IEnumerator Wait() { yield return new WaitForSeconds(1); }
    void OnCollisionEnter(Collision c) { Debug.Log("hit"); }
})").ok);
    CHECK(f.rep.partial); CHECK(f.warned("GetComponent")); CHECK(f.warned("StartCoroutine")); CHECK(f.warned("OnCollisionEnter")); CHECK(f.warned("Transform target"));
    CHECK(f.lua.find("[غير مدعوم]") != std::string::npos);
    f.eng.update(0.1f); CHECK_EQ(f.eng.logs().size(), 1u); CHECK(f.eng.logs()[0] == "still works");
}
TEST(cs2lua_dangerous_apis_are_never_translated) {
    CFx f; CHECK(f.convAndAttach(R"(
using System.IO;
public class Evil : MonoBehaviour {
    void Start() {
        File.WriteAllText("a.txt", "x");
        System.Diagnostics.Process.Start("sh");
        Debug.Log("ok");
    }
})").ok);
    CHECK(f.rep.partial); CHECK(f.warned("خطرة"));
    CHECK(f.lua.find("os.") == std::string::npos); CHECK(f.lua.find("io.") == std::string::npos);
    f.eng.update(0.1f); CHECK_EQ(f.eng.logs().size(), 1u);
}
TEST(cs2lua_rejects_non_monobehaviour_and_oversize_and_empty) {
    CFx f; CHECK(!f.conv("public class Plain { int x; }").ok); CHECK(!f.conv("").ok); CHECK(!f.conv(std::string(2 << 20, 'a')).ok);
    CHECK(!f.conv("public class A : MonoBehaviour { void Start() { ").ok);   // أقواس غير متوازنة
}
TEST(cs2lua_comments_strings_and_braces_inside_strings_are_safe) {
    CFx f; CHECK(f.convAndAttach(R"(
public class S : MonoBehaviour {
    void Start() {
        // Debug.Log("commented");
        /* Debug.Log("block"); */
        Debug.Log("a { b } ; // not a comment");
    }
})").ok);
    f.eng.update(0.1f); CHECK_EQ(f.eng.logs().size(), 1u); CHECK(f.eng.logs()[0] == "a { b } ; // not a comment");
}
TEST(cs2lua_integer_division_warning_present) {
    CFx f; CHECK(f.conv("public class D : MonoBehaviour { void Start() { int x = 7 / 2; Debug.Log(x); } }").ok); CHECK(f.warned("القسمة"));
}
