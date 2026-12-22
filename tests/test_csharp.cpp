#include "TestFramework.h"
#include "hind/import/UnityConvert.h"

using namespace hind;

static const Json* cls(const Json& a, const std::string& name) {
    for (auto& c : a.at("classes").items()) if (c.at("name").asString() == name) return &c;
    return nullptr;
}
static bool hasStr(const Json& arr, const std::string& s) { for (auto& x : arr.items()) if (x.asString() == s) return true; return false; }

TEST(cs_monobehaviour_lifecycle_and_fields) {
    Json a = analyzeCSharp("using UnityEngine;\npublic class Player : MonoBehaviour {\n  public float speed = 5f;\n  [SerializeField] private int hp;\n  private int secret;\n  void Start() { }\n  void Update() { transform.Translate(0,0,speed); }\n  void OnCollisionEnter(Collision c) {}\n  void Helper() {}\n}\n");
    const Json* p = cls(a, "Player"); CHECK(p != nullptr); if (!p) return;
    CHECK_EQ(p->at("base").asString(), std::string("MonoBehaviour")); CHECK_EQ(p->at("kind").asString(), std::string("MonoBehaviour"));
    CHECK(hasStr(p->at("lifecycle"), "Start")); CHECK(hasStr(p->at("lifecycle"), "Update")); CHECK(hasStr(p->at("lifecycle"), "OnCollisionEnter")); CHECK(!hasStr(p->at("lifecycle"), "Helper"));
    bool speed = false, hp = false, secret = false;
    for (auto& f : p->at("fields").items()) { if (f.at("name").asString() == "speed") speed = f.at("type").asString() == "float"; if (f.at("name").asString() == "hp") hp = true; if (f.at("name").asString() == "secret") secret = true; }
    CHECK(speed); CHECK(hp); CHECK(!secret);
}
TEST(cs_comments_and_strings_do_not_confuse_parser) {
    Json a = analyzeCSharp("// class Fake : MonoBehaviour {}\n/* class Fake2 : MonoBehaviour { void Update(){} } */\npublic class Real : MonoBehaviour { string s = \"class Ghost : MonoBehaviour { void Start(){} }\"; }\n");
    CHECK(cls(a, "Real") != nullptr); CHECK(cls(a, "Fake") == nullptr); CHECK(cls(a, "Fake2") == nullptr); CHECK(cls(a, "Ghost") == nullptr);
}
TEST(cs_multiple_classes_scriptableobject_and_plain) {
    Json a = analyzeCSharp("public class Data : ScriptableObject { public int x; }\npublic class Util { public static void F() {} }\npublic class Gen<T> : MonoBehaviour where T : class { }\n");
    CHECK(cls(a, "Data") && cls(a, "Data")->at("kind").asString() == "ScriptableObject"); CHECK(cls(a, "Util") && cls(a, "Util")->at("kind").asString() == "class");
    CHECK(cls(a, "Gen") != nullptr);
}
TEST(cs_risky_apis_flagged_but_nothing_executed) {
    Json a = analyzeCSharp("using System.IO; using System.Diagnostics;\nclass X : MonoBehaviour { void Start() { File.ReadAllText(\"a\"); Process.Start(\"cmd\"); } [DllImport(\"native\")] static extern void N(); }\n");
    CHECK(hasStr(a.at("risky"), "System.IO")); CHECK(hasStr(a.at("risky"), "Process.Start")); CHECK(hasStr(a.at("risky"), "DllImport"));
}
TEST(cs_safe_script_has_no_risky_flags) {
    Json a = analyzeCSharp("public class A : MonoBehaviour { void Update() { transform.Rotate(0, 1, 0); } }\n");
    CHECK_EQ(a.at("risky").size(), 0u);
}
TEST(cs_risky_word_inside_string_or_comment_is_not_flagged) {
    Json a = analyzeCSharp("public class A : MonoBehaviour { // Process.Start(\"x\")\n string t = \"DllImport System.IO\"; }\n");
    CHECK_EQ(a.at("risky").size(), 0u);
}
TEST(cs_garbage_and_unbalanced_do_not_crash) {
    Json a = analyzeCSharp("class { { { ((( ]]] \x01\x02 public class Z : MonoBehaviour {"); CHECK(a.at("classes").isArray());
    Json b = analyzeCSharp(""); CHECK_EQ(b.at("classes").size(), 0u);
    std::string deep(100000, '{'); Json c = analyzeCSharp("class Q : MonoBehaviour " + deep); CHECK(c.at("classes").isArray());
}
TEST(cs_namespace_and_attributes) {
    Json a = analyzeCSharp("namespace Game.Core {\n[RequireComponent(typeof(Rigidbody))]\npublic class Mover : MonoBehaviour {\n [Header(\"X\")] public Vector3 dir;\n public int Prop { get; set; }\n void FixedUpdate() {}\n}\n}\n");
    const Json* m = cls(a, "Mover"); CHECK(m != nullptr); if (!m) return;
    CHECK(hasStr(m->at("lifecycle"), "FixedUpdate")); bool dir = false, prop = false;
    for (auto& f : m->at("fields").items()) { if (f.at("name").asString() == "dir") dir = true; if (f.at("name").asString() == "Prop") prop = true; }
    CHECK(dir); CHECK(!prop);
}
