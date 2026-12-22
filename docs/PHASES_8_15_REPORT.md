# HIND ENGINE — تقرير المراحل 8 إلى 15 (v0.15.0-phase15)

المحرر **أفقي أساساً** (`sensorLandscape`، والعمودي غير مدعوم عمداً). لم تُجرَّب الواجهة على جهاز.

## ما أُنجز وتم اختباره على المضيف (486 اختبار Release + ASan/UBSan، 26 اختبار GL — كلها ناجحة)
| المرحلة | المحتوى | الملفات الرئيسية |
|---|---|---|
| 8 الأنيميشن | منحنيات (Linear/Step/Smooth)، `.hanim`، `.hctrl` (حالات/انتقالات/شروط/Trigger/Any/مزج)، مكوّن Animator، استيراد `.anim` من Unity | `Animation.*` |
| 9 Lua | Lua 5.4 مدمج، sandbox (بلا io/os/debug)، حد تعليمات وذاكرة، مقاومة pcall/coroutine، كائنات `self`، `hind.*` | `Script.*`, `third_party/lua` |
| 9 Visual Scripting | رسم JSON → Lua (أحداث/أفعال/تعابير/شروط/حلقات) مع حدود وتهريب نصوص | `VisualScript.*` |
| 9 C#→Lua | محوّل محافظ: حقول، Start/Update/Awake، Transform، شروط/حلقات، OnTrigger*؛ كل ما لا يُفهم يُعلَّم «غير مدعوم» ولا يُخمَّن؛ APIs الخطرة لا تُترجم | `import/CSharpToLua.cpp` |
| 10 الصوت | فك WAV (8/16/24/32 وfloat) بتحقق صارم، Mixer (gain/pan/loop/إعادة أخذ عينات/حد أصوات)، مكوّن AudioSource | `Audio.*` |
| 10 الجسيمات | محاكاة CPU حتمية (rate/عمر/مخروط/جاذبية/حجم/لون)، مكوّن ParticleEmitter | `Particles.*` |
| 10 UI | مراسي على نمط RectTransform، تخطيط شجري، اختبار نقر | `UiLayout.*` |
| 11 التضاريس | خريطة ارتفاعات، عيّنات bilinear، ضوضاء حتمية، فرشاة، Mesh بمستويات LOD، حفظ/تحميل | `Terrain.*` |
| 11 الملاحة/AI | شبكة A* (8 اتجاهات بلا قطع زوايا)، Seek/Arrive، آلة حالات Idle/Chase/Attack/Return تتبع المسار | `Navigation.*` |
| 12 Play | تشغيل **نسخة** من المشهد (فيزياء + أنيميشن + سكربتات + Triggers)، Pause/Stop، المشهد الأصلي لا يتغير؛ أوامر `play.*` | `PlaySession.*` |
| 13 التصدير | `export.game`: ينتج `game.hindpack` + `export.json` + README + قالب Workflow | `Ship.cpp` |
| 14 .hindpack + قوالب | أرشيف بـCRC32 ورفض المسارات الخبيثة/المكررة/المبتورة وحدود؛ قوالب empty/basic3d/physics | `Ship.*` |
| 15 Profiler/ثبات | نافذة متحركة (avg/p95/max/fps) تظهر في `play.status`؛ حدود وتحققات في كل الوحدات؛ فحوص ASan/UBSan | `Ship.*`, `PlaySession.*` |

## ما لم يُنجز / حدود صريحة
- **لا يوجد APK ولا وضع Player**: التصدير ينتج الحزمة والـmanifest فقط. الـWorkflow قالب غير مجرَّب.
- **كود Android (Kotlin/JNI/Gradle) لم يُترجَم أبداً** (لا SDK/NDK هنا). أزرار Play/Export أُضيفت لكنها غير مجرَّبة على جهاز.
- لا يوجد عرض «Game» أثناء Play: الواجهة تعرض إحصاءات وآخر سجل نصياً؛ `play.snapshot` يعطي مواضع الكائنات.
- الصوت: لا تشغيل فعلي على الجهاز (AAudio/Oboe غير موصول)؛ الجسيمات والتضاريس والـUI لا يُرسَم منها شيء في العارض بعد.
- الفيزياء: أجسام خطية فقط (بلا دوران ديناميكي/مفاصل/MeshCollider).
- الأنيميشن: بلا Skinning ولا Blend Trees ولا Layers؛ `.controller` من Unity لا يُحوَّل.
- C#→Lua مجموعة جزئية صغيرة؛ GetComponent/Coroutines/OnCollision… تُعلَّم غير مدعومة.
- دوال أنماط Lua (`string.find`…) لا تُقاطَع بخطاف التعليمات داخل C (محدودة بحجم النص والذاكرة).
- لم تُختبر مشاريع Unity حقيقية ولا أداء GPU على هاتف.
- لا تمرير للمسار عبر Terrain/Navigation من داخل المشهد (مكوّنات Terrain/NavGrid كمكتبات فقط، بلا مكوّن مشهد).

## تشغيل الاختبارات
```
cmake -S . -B build && cmake --build build -j8
./build/tests/hind_tests        # 486
./build/tests/hind_gl_tests     # 26
```
بناء Android: ارفع المجلد إلى GitHub وشغّل Actions (`./gradlew assembleDebug` داخل `android/`) وأرسل لي نتيجة السجل لإصلاح أي أخطاء.

## تصحيح بناء Android (2026-12-21)
النتيجة الفعلية على GitHub Actions: بناء C++ (arm64-v8a وarmeabi-v7a) وKotlin وتجميع APK نجح (BUILD SUCCESSFUL). فشلت فقط خطوة رفع الـAPK لأن المسار المتوقع app/build/outputs/apk/debug؛ صُحّح بتوجيه مجلد build إلى <الجذر>/app/build. لم يُشغَّل التطبيق على جهاز بعد.
البناء الأول على GitHub فشل: «Directory does not contain a Gradle build» لأن مشروع Gradle كان داخل `android/`. أُضيفت `settings.gradle.kts` و`build.gradle.kts` و`gradle.properties` في الجذر (تشير إلى `android/app`). لم يُتحقق منه بعد — لا Gradle/SDK هنا.

## إعادة تصميم الواجهة (على نمط Unity) + إصلاح جسر JNI
- تم إصلاح خطأ جوهري: كان يُنشأ EditorApi جديد مع كل استدعاء JNI فتضيع حالة التشغيل والاستيراد. الآن نسخة واحدة دائمة.
- الواجهة أفقية بالكامل: شريط علوي بقوائم منسدلة، التسلسل يسار، المشهد وسط، المفتش يمين، المشروع/السجل أسفل، وكل الفواصل قابلة للسحب.
- زر تشغيل/إيقاف واضح؛ أثناء التشغيل تُقفل أدوات التعديل ويُعرض المشهد المشغّل.
- التصدير يعرض نتيجته ومساره، ويذكر بصراحة أنه لا يُنتج APK بعد.
- (15e) بعد تجربة المستخدم: الشاشة قصيرة، فأُخفيت أشرطة النظام (وضع ملء الشاشة)، وصُغّرت الأشرطة، وطُويت اللوحة السفلية افتراضياً (زر ▴ يفتحها) ليكبر المشهد.
- غير مُتحقَّق: الواجهة لم تُجرَّب إلا بتسجيل شاشة واحد.
