# HIND ENGINE
**HIND GAME STUDIO — المطوّر: Mohanad Al-Aidi**

محرك ألعاب أندرويد أصلي (C++17 + Kotlin + JNI). الإصدار الحالي: **0.4.0-phase4 — المرحلة 4 من 15**.

## ما الموجود فعلاً في المرحلة 1
| الوحدة | الملفات | الوظيفة |
|---|---|---|
| الرياضيات | `Math.h` | Vec3 / Quat / Mat4 (TRS، قلب، تفكيك) |
| JSON | `Json.*` | محلل صارم يحدّ العمق ويرفض المشوّه |
| المعرّفات | `Ids.*` | Guid 128-بت ثابت |
| الملفات الآمنة | `FileSystem.*` | منع Path Traversal والروابط الرمزية، كتابة ذرّية + `.bak`، تجزئة |
| المشهد | `Scene.*`, `GameObject.h` | Hierarchy، أب/ابن بلا حلقات، نسخ عميق، حفظ/فتح JSON مع التحقق |
| المكوّنات | `Component.*` | Camera, Light, Rigidbody, BoxCollider, MeshRenderer + حفظ المكوّنات المجهولة كما هي |
| قاعدة الأصول | `AssetDatabase.*` | `.meta` بمعرّف ثابت، كشف جديد/معدّل/محذوف/منقول، اعتماديات، إعدادات استيراد |
| المشروع | `Project.*` | إنشاء/فتح، قفل جلسة، حفظ ذرّي، حفظ تلقائي واسترداد بعد الانهيار |
| الجلسة + JNI | `EngineSession.*`, `jni_bridge.cpp` | ما تستدعيه واجهة أندرويد |

## المرحلة 2: المحرر وScene Editor
| الوحدة | الوظيفة |
|---|---|
| `editor/Command.*` | Undo/Redo لكل العمليات (إنشاء، حذف شجرة، نسخ، إعادة تسمية، تفعيل، تغيير الأب، تحويل، مكوّنات)، تتبّع «غير محفوظ» |
| `editor/Editor.*` | التحديد، الأدوات، الالتقاط بالنقر (Picking)، سحب Gizmo للتحريك/التدوير/التكبير مع Snap |
| `editor/EditorCamera.*` | Orbit وPan وPinch-Zoom وFocus |
| `editor/SceneViewRender.*` | شبكة، مجسمات سلكية، علامات الكاميرا/الإضاءة، مقابض Gizmo (خطوط مقصوصة عند مستوى القص) |
| `editor/Layout.*` | تخطيط اللوحات (إخفاء/ترتيب/حجم المشهد)، اللغة العربية/الإنجليزية، المظهر؛ يُحفظ في `ProjectSettings/EditorLayout.json` |
| `editor/EditorApi.*` | واجهة أوامر JSON موحدة بين الواجهة والنواة (مختبرة بالكامل) |
| واجهة Kotlin | شريط أدوات، Scene View باللمس، Hierarchy، Inspector يولّد حقوله من بيانات المكوّن، Project، Console، فاصل قابل للسحب |

اللوحات الموجودة فعلاً: Scene / Hierarchy / Inspector / Project / Console. لوحات Game وAnimation وAnimator وProfiler وBuild تُضاف مع أنظمتها (المراحل 8، 12، 13، 15) ولا توجد أزرار وهمية لها.

## المرحلة 3: IMPORT PROJECT ومستورِدات الأصول
| الوحدة | الوظيفة |
|---|---|
| `import/Zip.*` | فك ZIP آمن: يرفض الأرشيف كله عند `..` أو مسار مطلق أو NUL أو أسماء مكررة أو تعارض ملف/مجلد أو قنبلة ضغط أو Zip64؛ يتجاوز الروابط الرمزية والمشفّر؛ فك متدفق مع فحص CRC والحجم الفعلي؛ ملف مؤقت ثم إعادة تسمية |
| `import/MeshIO.*` | محمّلات OBJ / STL (نصي وثنائي) / PLY / GLB / glTF مع تحقق صارم، وصيغة التشغيل المحوّلة `.hmesh` (مع CRC) |
| `import/Probes.*` | قراءة ترويسات الصور (PNG/JPEG/BMP/TGA/WebP) والصوت (WAV/FLAC/OGG/MP3) مع حدود منطقية للأبعاد |
| `import/ImportManager.*` | التحليل قبل الاستيراد، الاستيراد الذرّي إلى `Assets/Imported/<الاسم>` (لا يكتب فوق شيء أبداً)، التحويل والكاش `Library/Converted` و`Library/ImportInfo` (يتخطى غير المتغيّر)، حالات صادقة |
| أوامر `EditorApi` | `import.analyze` `import.run` `import.cancel` `assets.preview` `assets.reimport` `assets.missingRefs` |
| واجهة Kotlin | زر **IMPORT PROJECT** (منتقي ملفات النظام) + استيراد من مسار (مجلد/ملف) + شاشة التحليل + اختيار عناصر + تقرير |

الحالات: ناجح / جزئي / يحتاج تحويلاً / غير مدعوم / فشل. FBX وDAE ومشاهد Unity وPrefab والخامات وC# تُحفظ كأصول خام وتُعلَّم «يحتاج تحويلاً» (التحويل في المرحلة 4)، ولا يُنفَّذ أي كود.

## المرحلة 4: الهجرة من Unity
| الوحدة | الوظيفة |
|---|---|
| `import/UnityPackage.*` | فك `.unitypackage` (tar.gz) بأمان: لا يقبل إلا `<32hex>/asset|asset.meta|pathname`، يتحقق من كل مسار (تحت `Assets/` فقط)، يتجاهل الروابط الرمزية، حدود حجم ونسبة ضغط، ولا يكتب شيئاً عند الفشل |
| `import/UnityYaml.*` | محلّل YAML نصي لصيغة Unity (`.unity .prefab .mat .meta .asset`): مستندات `--- !u!ID &fileID`، خرائط/قوائم/Flow، نصوص متعددة الأسطر، حدّ عمق ومستندات؛ يرفض الصيغة الثنائية مع شرح «Force Text» |
| `import/UnityConvert.*` | خامة Unity ← `.hmat` (Standard وأسماء URP Lit)، مشهد `.unity` ← `.hscene` (تسلسل، Transform، Camera، Light، MeshFilter+MeshRenderer، Rigidbody، BoxCollider)، وتحليل C# نصياً |
| `ImportManager` | خريطة GUID من ملفات `.meta` (`Library/UnityGuidMap`)، تحويل الخامات ثم المشاهد مع ربط المراجع بمعرّفات HIND، تحليل C# **بلا تنفيذ** وتنبيهات APIs الحساسة |

ما لا يُحوَّل يُحفظ كبيانات خام (`Unity.<Component>`) ويُعلَّم «جزئي»، فلا يضيع شيء ولا يُدّعى عمله. السكربتات C# تُحلَّل فقط (الأصناف، دوال دورة الحياة، الحقول، APIs خطرة).

## المرحلة 5: العارض الواقعي (PBR) على OpenGL ES 3
- `hind_render`: عارض GLES 3.0 حقيقي: metallic-roughness (GGX + Smith + Schlick + Lambert)، ≤4 أضواء (اتجاهي/نقطي/مخروطي)، ظل اتجاهي (PCF) بمصفوفة مستقرة، شفافية مرتبة، culling، نسيج baseColor (sRGB)، ACES.
- المعادلات في الـshader مطابقة لمرجع C++ (`PbrRef.h`)، و**اختبارات GPU تقارن البكسلات بالمرجع** على Mesa llvmpipe (GLES 3.2) — `hind_gl_tests`.
- `SceneRenderer`: Scene + Project → شبكات (`.hmesh` المحوّلة أو المجسّمات المدمجة) + خامات `.hmat` + أنسجة PNG/TGA/BMP مع كاش وتحذيرات للأصول المفقودة/التالفة.
- مجسّمات مدمجة (مكعب/كرة/مستوى) وزر «مجسّم» في المحرر؛ زر «واقعي/سلكي» يبدّل Scene View.
- اتفاقية المحاور: Y للأعلى، ومحور -z المحلي هو «الأمام» للكاميرا والأضواء (OpenGL/glTF). المشهد الافتراضي حُدّث لذلك.

## المرحلة 6: Prefab وتعدد المشاهد
- صيغة `.hprefab` ("hindprefab" v1): شجرة كائنات بجذر واحد. `prefab.create` (من كائن محدد إلى `Assets/Prefabs`)، `prefab.instantiate` (معرّفات جديدة، تراجع بخطوة واحدة)، `prefab.unpack`، `prefab.apply` (يعيد كتابة الأصل مع نسخة احتياطية). المكوّن `PrefabInstance` يربط النسخة بأصلها.
- استيراد Unity: ملفات `.prefab` النصية تُحوَّل إلى `.hprefab` أثناء الهجرة (لا تُستبدل ملفات موجودة؛ الثنائي/التالف يُسجَّل «يحتاج تحويل»).
- `SceneManager`: تحميل مشاهد متعددة (إضافي/استبدال)، إلغاء التحميل، مشهد فعّال؛ فشل التحميل لا يغيّر الحالة الحالية.
- زر «Prefab» في المحرر (أزرار تستدعي الأوامر الحقيقية). **كود Android لم يُجمَّع بعد.**
- حدود: لا «Revert/تحديث تلقائي» للنسخ الموجودة عند تعديل الأصل، النسخ المتداخلة من Unity تبقى عناصر نائبة `Unity.PrefabInstance`، `SceneManager` على مستوى المحرك فقط (المحرر ما زال يحرّر مشهداً واحداً).

## المرحلة 7: الفيزياء
- `PhysicsWorld` (C++ نقي): أجسام صلبة **خطية** (جاذبية، drag، كتلة، Kinematic)، مصادمات كرة/صندوق (OBB)/كبسولة، ارتداد واحتكاك (إعدادات عامة)، تصحيح اختراق، خطوات فرعية تلقائية لمنع الاختراق للأجسام السريعة، Triggers (Enter/Stay/Exit)، و`raycast`. يعمل على لقطة ولا يعدّل المشهد إلا عند `writeBack()`.
- مكوّنان جديدان: `SphereCollider` و`CapsuleCollider` (محور Y). استيراد Unity: SphereCollider وCapsuleCollider يُحوَّلان (محور غير Y يُحوَّل مع تحذير).
- API: `physics.raycast` و`physics.simulate` (للقراءة فقط، المحاكاة على لقطة). التقاط الأجسام في Scene View يعمل مع المصادمات الجديدة (صندوق محيط تقريبي).
- زر «فيزياء» في المحرر: إضافة Rigidbody/Colliders للمحدد ومعاينة محاكاة. **كود Android لم يُجمَّع بعد.**
- حدود: لا دوران ديناميكي (لا تدحرج ولا سقوط مائل)، لا مفاصل، لا MeshCollider، لا CCD حقيقي (خطوات فرعية فقط)، معاملات الارتداد/الاحتكاك عامة لا لكل مصادم، تصادم كبسولة–صندوق تقريبي بنقطة تلامس واحدة، O(n²) بلا broadphase. تشغيلها على المشهد الحي (Play) في المرحلة 12.

## ما ليس موجوداً بعد (لن نتظاهر بغيره)
الأنيميشن، Lua، Animator وTerrain من Unity (المراحل 8/11)، محوّل FBX/DAE، تحويل C# إلى Lua (المرحلة 9)، التصدير إلى APK للألعاب. هذه المراحل 8–15.
حدود العارض الحالية: بلا IBL/انعكاسات، بلا normal map، ظل واحد اتجاهي بدون cascades، لا JPEG/WebP (حوّلها إلى PNG)، النماذج متعددة الأجزاء تُعرض الشبكة الأولى فقط، وضع cutout يُرسم معتماً.
كود Android (JNI/Kotlin/GLSurfaceView) **لم يُجمَّع ولم يُشغَّل بعد** — لا يوجد SDK/NDK في بيئة التطوير؛ يُتحقق منه عبر GitHub Actions. أزرار Play/Pause/Stop تأتي في المرحلة 12.

## التشغيل والاختبار على أي جهاز لينكس/ماك (أو Termux)
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
./build/tests/hind_tests
./build/tests/hind_gl_tests   # يحتاج libgles-dev وlibegl-dev وMesa؛ يتخطى تلقائياً إن لم يوجد سياق GL
```

## بناء APK من الهاتف (بدون كمبيوتر)
1. ارفع مجلد المشروع كاملاً إلى مستودع GitHub.
2. تبويب **Actions** ← **Build HIND ENGINE** ← **Run workflow**.
3. بعد النجاح نزّل الملف `HindEngine-debug-apk` من الـ Artifacts.

> **تنبيه صريح:** سير عمل البناء مكتوب لكنه **لم يُشغَّل بعد** (بيئتي لا تحتوي Android SDK/NDK). النواة C++ مختبرة بالكامل؛ أما حزمة Gradle/JNI/Kotlin فلم تُبنَ. أرسل لي أي خطأ يظهر في Actions وأصلحه فوراً.

## الهيكل
```
engine/      نواة C++ (مكتبة ساكنة، لا تعتمد على أندرويد)
tests/       اختبارات الوحدة والتكامل
android/     مشروع Gradle + JNI + واجهة Kotlin
docs/        التقارير والمعمارية
.github/     GitHub Actions
```

## المراحل 8–15 (v0.15.0-phase15)
تفاصيل كاملة وحدود صريحة في `docs/PHASES_8_15_REPORT.md`. المحرر أفقي أساساً. **لا يوجد APK متحقَّق منه** ولا وضع Player؛ كود Android لم يُترجَم بعد.
