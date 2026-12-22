package com.hindgame.engine

/** نصوص الواجهة (عربي/إنجليزي). */
object Strings {
    var lang = "ar"

    private val ar = mapOf(
        "move" to "تحريك", "rotate" to "تدوير", "scale" to "تكبير", "snap" to "مغناطيس",
        "undo" to "تراجع", "redo" to "إعادة", "duplicate" to "نسخ", "delete" to "حذف", "add" to "إضافة",
        "focus" to "تركيز", "save" to "حفظ", "lang" to "EN",
        "hierarchy" to "التسلسل", "inspector" to "الخصائص", "project" to "المشروع", "console" to "السجل",
        "name" to "الاسم", "active" to "مفعّل", "position" to "الموضع", "rotation" to "الدوران", "scaleLbl" to "المقياس",
        "addComponent" to "إضافة مكوّن", "remove" to "إزالة", "scan" to "فحص الأصول", "clear" to "مسح",
        "rename" to "إعادة تسمية", "addChild" to "إضافة ابن", "toRoot" to "نقل إلى الجذر", "toggle" to "تفعيل/تعطيل",
        "cancel" to "إلغاء", "ok" to "موافق", "none" to "لا شيء محدد", "empty" to "فارغ",
        "importProject" to "IMPORT PROJECT — استيراد", "importPath" to "استيراد من مسار (مجلد أو ملف)", "analysis" to "تحليل ما قبل الاستيراد",
        "importAll" to "استيراد كل المدعوم", "selectItems" to "اختيار عناصر", "importSelected" to "استيراد المحدد", "report" to "تقرير الاستيراد",
        "copying" to "جارٍ نسخ الملف… لا تلمس الشاشة", "analyzing" to "جارٍ التحليل… لا تلمس الشاشة", "importing" to "جارٍ الاستيراد… لا تلمس الشاشة", "cannotRead" to "تعذّرت قراءة الملف",
        "pathHint" to "إن كان المسار خارج مساحة التطبيق فقد يلزم منح صلاحية الوصول إلى الملفات.",
        "primitive" to "مجسّم", "physics" to "فيزياء", "physSimulate" to "معاينة محاكاة 3 ثوانٍ", "physResult" to "محاكاة: %d جسم، %d خطوة، %d حدث Trigger (لا تغيّر المشهد)", "prefab" to "Prefab", "prefabCreate" to "إنشاء Prefab من المحدد", "prefabInstantiate" to "إضافة نسخة", "prefabUnpack" to "فكّ الارتباط", "prefabApply" to "تطبيق التعديلات على الأصل", "selectFirst" to "حدّد كائناً أولاً", "noPrefabs" to "لا توجد Prefabs في المشروع", "cube" to "مكعب", "sphere" to "كرة", "plane" to "مستوى", "realistic" to "واقعي", "wire" to "سلكي", "glFailed" to "تعذّر تشغيل العرض الواقعي",
        "play" to "▶ تشغيل", "stop" to "■ إيقاف", "playStats" to "تشغيل: إطار %d، متوسط %.2f مللي، أخطاء %d", "export" to "تصدير", "exportNote" to "ينتج حزمة اللعبة (game.hindpack) وملفات التصدير. لا يبني APK بعد.", "exportDone" to "تم التصدير إلى %s (%d ملف) — بدون APK", "saved" to "تم الحفظ", "unsaved" to "● غير محفوظ", "newObject" to "كائن جديد", "noAssets" to "لا توجد أصول"
    )
    private val en = mapOf(
        "move" to "Move", "rotate" to "Rotate", "scale" to "Scale", "snap" to "Snap",
        "undo" to "Undo", "redo" to "Redo", "duplicate" to "Duplicate", "delete" to "Delete", "add" to "Add",
        "focus" to "Focus", "save" to "Save", "lang" to "ع",
        "hierarchy" to "Hierarchy", "inspector" to "Inspector", "project" to "Project", "console" to "Console",
        "name" to "Name", "active" to "Active", "position" to "Position", "rotation" to "Rotation", "scaleLbl" to "Scale",
        "addComponent" to "Add Component", "remove" to "Remove", "scan" to "Scan assets", "clear" to "Clear",
        "rename" to "Rename", "addChild" to "Add child", "toRoot" to "Move to root", "toggle" to "Toggle active",
        "cancel" to "Cancel", "ok" to "OK", "none" to "Nothing selected", "empty" to "Empty",
        "importProject" to "IMPORT PROJECT", "importPath" to "Import from path (folder or file)", "analysis" to "Pre-import analysis",
        "importAll" to "Import all supported", "selectItems" to "Select items", "importSelected" to "Import selected", "report" to "Import report",
        "copying" to "Copying file… do not touch the screen", "analyzing" to "Analyzing… do not touch the screen", "importing" to "Importing… do not touch the screen", "cannotRead" to "Could not read the file",
        "pathHint" to "If the path is outside the app storage, file-access permission may be required.",
        "primitive" to "Primitive", "physics" to "Physics", "physSimulate" to "Preview 3s simulation", "physResult" to "Simulation: %d bodies, %d steps, %d trigger events (scene unchanged)", "prefab" to "Prefab", "prefabCreate" to "Create Prefab from selection", "prefabInstantiate" to "Add instance", "prefabUnpack" to "Unpack", "prefabApply" to "Apply to asset", "selectFirst" to "Select an object first", "noPrefabs" to "No prefabs in project", "cube" to "Cube", "sphere" to "Sphere", "plane" to "Plane", "realistic" to "Realistic", "wire" to "Wire", "glFailed" to "Realistic view failed",
        "play" to "▶ Play", "stop" to "■ Stop", "playStats" to "Play: frame %d, avg %.2f ms, errors %d", "export" to "Export", "exportNote" to "Produces the game pack (game.hindpack) and export files. Does NOT build an APK yet.", "exportDone" to "Exported to %s (%d files) — no APK", "saved" to "Saved", "unsaved" to "● Unsaved", "newObject" to "New Object", "noAssets" to "No assets"
    )

    fun t(key: String): String = (if (lang == "en") en else ar)[key] ?: key
}
