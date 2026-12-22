package com.hindgame.engine

import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.net.Uri
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.provider.OpenableColumns
import android.text.InputType
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.inputmethod.EditorInfo
import android.widget.CheckBox
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.PopupMenu
import android.widget.ScrollView
import android.widget.TextView
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

/**
 * محرر HIND ENGINE — تصميم على نمط Unity (أفقي):
 *  شريط علوي بقوائم (ملف/تعديل/كائن/مكوّن/عرض) + زر تشغيل، لوحة التسلسل يسار، المشهد وسط، الخصائص يمين،
 *  وشريط سفلي (المشروع/السجل). كل الفواصل قابلة للسحب لتغيير الأحجام. كل المنطق في النواة (HindNative.api).
 */
class MainActivity : Activity() {
    // ---- الألوان
    private val cBg = Color.parseColor("#141414")
    private val cPanel = Color.parseColor("#1F1F1F")
    private val cHeader = Color.parseColor("#2C2C2C")
    private val cCard = Color.parseColor("#292929")
    private val cField = Color.parseColor("#363636")
    private val orange = Color.parseColor("#FF7A00")
    private val grey = Color.parseColor("#8E8E8E")
    private val green = Color.parseColor("#2E9E4F")
    private val red = Color.parseColor("#C94040")
    private val selBg = Color.parseColor("#5A3200")

    private fun tr(ar: String, en: String) = if (Strings.lang == "en") en else ar
    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()
    private val prefs by lazy { getSharedPreferences("hind_ui", MODE_PRIVATE) }

    // ---- العناصر الدائمة
    private lateinit var scene: SceneView
    private var glView: GlSceneView? = null
    private lateinit var statusText: TextView
    private lateinit var hintText: TextView
    private lateinit var hierBody: LinearLayout
    private lateinit var inspBody: LinearLayout
    private lateinit var inspTitle: TextView
    private lateinit var bottomBody: LinearLayout
    private lateinit var bottomActions: LinearLayout
    private lateinit var bottomTabs: LinearLayout
    private lateinit var toolRow: LinearLayout
    private lateinit var playBtn: TextView
    private lateinit var undoBtn: TextView
    private lateinit var redoBtn: TextView
    private lateinit var saveBtn: TextView

    private var status = JSONObject()
    private var realistic = false
    private var lastWarn = ""
    private var bottomTab = "project"
    private var bottomOpen = false
    private lateinit var upperPanel: View
    private lateinit var bottomPanel: View
    private lateinit var bottomDiv: View
    private lateinit var bottomScroll: View
    private var pendingMessage: String? = null
    private val projectDir by lazy { File(getExternalFilesDir(null) ?: filesDir, "Projects/Demo") }

    private fun applyViewMode() {
        glView?.visibility = if (realistic) View.VISIBLE else View.GONE
        scene.setOverlay(realistic)
        if (realistic) glView?.requestRender()
    }

    private fun onRenderInfo(info: JSONObject) {
        val w = info.optJSONArray("warnings")
        val first = if (w != null && w.length() > 0) w.optString(0) else ""
        if (first != lastWarn) { lastWarn = first; if (first.isNotEmpty()) say(first) }
    }

    private fun say(t: String) { if (::statusText.isInitialized) statusText.text = t }

    private fun selectedNode(): JSONObject? {
        val nodes = HindNative.api("hierarchy").optJSONArray("nodes") ?: return null
        for (i in 0 until nodes.length()) { val n = nodes.getJSONObject(i); if (n.optBoolean("selected")) return n }
        return null
    }

    // ------------------------------------------------------------------ دورة الحياة
    override fun onPause() { if (playing) stopPlay(); super.onPause() }

    @Suppress("DEPRECATION")
    private fun goImmersive() {
        window.decorView.systemUiVisibility = View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or View.SYSTEM_UI_FLAG_LAYOUT_STABLE
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) goImmersive()
    }

    /** اللوحة السفلية مطويّة افتراضياً ليأخذ المشهد أكبر مساحة. */
    private fun applyBottom() {
        val up = upperPanel.layoutParams as LinearLayout.LayoutParams
        val bt = bottomPanel.layoutParams as LinearLayout.LayoutParams
        if (bottomOpen) {
            up.height = 0; up.weight = prefs.getFloat("wUpper2", 3.0f)
            bt.height = 0; bt.weight = prefs.getFloat("wBottom2", 1.4f)
            bottomDiv.visibility = View.VISIBLE; bottomScroll.visibility = View.VISIBLE
        } else {
            up.height = 0; up.weight = 1f
            bt.height = dp(32); bt.weight = 0f
            bottomDiv.visibility = View.GONE; bottomScroll.visibility = View.GONE
        }
        upperPanel.requestLayout(); bottomPanel.requestLayout()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        bottomOpen = prefs.getBoolean("bottomOpen", false)
        openOrCreateProject()
        buildUi()
        refreshAll()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        buildUi()
        refreshAll()
    }

    private fun openOrCreateProject() {
        val exists = File(projectDir, "project.hind.json").exists()
        val r = if (exists) HindNative.api("project.open", JSONObject().put("path", projectDir.absolutePath))
        else HindNative.api("project.create", JSONObject().put("path", projectDir.absolutePath).put("name", "Demo"))
        if (!r.optBoolean("ok")) pendingMessage = r.optString("error")
        else if (!exists) {
            Strings.lang = "ar"
            demoScene()   // مشروع جديد: نضع أرضية وكرة ومكعباً ليجد المبتدئ شيئاً يحرّكه ويشغّله فوراً
            HindNative.api("project.save")
        }
    }

    // ------------------------------------------------------------------ مساعدات الواجهة
    private fun round(color: Int, r: Int = 6) = GradientDrawable().apply { setColor(color); cornerRadius = dp(r).toFloat() }

    private fun pressable(v: View) {
        v.setOnTouchListener { view, e ->
            when (e.actionMasked) {
                MotionEvent.ACTION_DOWN -> view.alpha = 0.6f
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> view.alpha = 1f
            }
            false
        }
    }

    private fun flatBtn(text: String, textColor: Int = Color.WHITE, bg: Int = Color.TRANSPARENT, h: Int = 30, onClick: (View) -> Unit): TextView = TextView(this).apply {
        this.text = text; setTextColor(textColor); textSize = 14f; gravity = Gravity.CENTER
        setPadding(dp(12), 0, dp(12), 0); background = round(bg)
        isClickable = true; setOnClickListener { onClick(it) }
        layoutParams = LinearLayout.LayoutParams(-2, dp(h)).apply { setMargins(dp(2), dp(3), dp(2), dp(3)) }
        pressable(this)
    }

    private fun panelHeader(title: String): LinearLayout {
        val bar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL
            setBackgroundColor(cHeader); setPadding(dp(8), 0, dp(4), 0)
            layoutParams = LinearLayout.LayoutParams(-1, dp(32))
        }
        bar.addView(TextView(this).apply {
            text = title; setTextColor(orange); textSize = 14f; typeface = Typeface.DEFAULT_BOLD
            layoutParams = LinearLayout.LayoutParams(0, -2, 1f)
        })
        return bar
    }

    private fun weighted(v: View, w: Float, tag: String, horizontal: Boolean): View {
        v.tag = tag
        v.layoutParams = if (horizontal) LinearLayout.LayoutParams(0, -1, prefs.getFloat(tag, w)) else LinearLayout.LayoutParams(-1, 0, prefs.getFloat(tag, w))
        return v
    }

    /** فاصل قابل للسحب يغيّر أوزان اللوحتين المجاورتين (a قبله وb بعده) ويحفظها. */
    private fun divider(horizontal: Boolean, a: View, b: View): View {
        val line = Color.parseColor("#0C0C0C")
        val d = View(this).apply {
            setBackgroundColor(line)
            layoutParams = if (horizontal) LinearLayout.LayoutParams(dp(8), -1) else LinearLayout.LayoutParams(-1, dp(8))
        }
        var last = 0f
        d.setOnTouchListener { v, e ->
            when (e.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    last = if (horizontal) e.rawX else e.rawY
                    v.setBackgroundColor(orange)
                    v.parent?.requestDisallowInterceptTouchEvent(true)
                }
                MotionEvent.ACTION_MOVE -> {
                    val cur = if (horizontal) e.rawX else e.rawY
                    val delta = cur - last; last = cur
                    val la = a.layoutParams as LinearLayout.LayoutParams
                    val lb = b.layoutParams as LinearLayout.LayoutParams
                    val total = la.weight + lb.weight
                    val size = (if (horizontal) a.width + b.width else a.height + b.height).toFloat()
                    if (size > 0f) {
                        val min = total * 0.12f
                        val na = (la.weight + delta / size * total).coerceIn(min, total - min)
                        la.weight = na; lb.weight = total - na
                        a.requestLayout(); b.requestLayout()
                    }
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    v.setBackgroundColor(line)
                    val la = a.layoutParams as LinearLayout.LayoutParams
                    val lb = b.layoutParams as LinearLayout.LayoutParams
                    prefs.edit().putFloat(a.tag as String, la.weight).putFloat(b.tag as String, lb.weight).apply()
                }
            }
            true
        }
        return d
    }

    private class MenuItemDef(val title: String, val enabled: Boolean = true, val action: () -> Unit)

    private fun popup(anchor: View, items: List<MenuItemDef>) {
        val pm = PopupMenu(this, anchor)
        for ((i, it) in items.withIndex()) pm.menu.add(0, i, i, it.title).isEnabled = it.enabled
        pm.setOnMenuItemClickListener { mi -> items[mi.itemId].action(); true }
        pm.show()
    }

    // ------------------------------------------------------------------ البناء
    private fun buildUi() {
        val layoutJson = HindNative.api("layout.get").optJSONObject("layout") ?: JSONObject()
        if (pendingLangApplied.not()) { Strings.lang = layoutJson.optString("language", "ar"); pendingLangApplied = true }

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL; setBackgroundColor(cBg)
            layoutDirection = View.LAYOUT_DIRECTION_LTR
        }

        // ---- الشريط العلوي: قوائم + تشغيل
        val top = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL
            setBackgroundColor(Color.parseColor("#1A1A1A")); setPadding(dp(6), 0, dp(6), 0)
        }
        top.addView(TextView(this).apply { text = "HIND"; setTextColor(orange); textSize = 16f; typeface = Typeface.DEFAULT_BOLD; setPadding(dp(6), 0, dp(10), 0) })
        top.addView(flatBtn(tr("ملف", "File") + " ▾") { popup(it, fileMenu()) })
        top.addView(flatBtn(tr("تعديل", "Edit") + " ▾") { popup(it, editMenu()) })
        top.addView(flatBtn(tr("كائن", "Object") + " ▾") { popup(it, objectMenuItems()) })
        top.addView(flatBtn(tr("مكوّن", "Component") + " ▾") { popup(it, componentMenu()) })
        top.addView(flatBtn(tr("عرض", "View") + " ▾") { popup(it, viewMenu()) })
        top.addView(View(this), LinearLayout.LayoutParams(0, 1, 1f))
        playBtn = flatBtn("", Color.WHITE, green, 30) { if (playing) stopPlay() else startPlay() }
        top.addView(playBtn)
        top.addView(View(this), LinearLayout.LayoutParams(0, 1, 1f))
        undoBtn = flatBtn("↶") { call("undo") }
        redoBtn = flatBtn("↷") { call("redo") }
        saveBtn = flatBtn("") { doSave() }
        top.addView(undoBtn); top.addView(redoBtn); top.addView(saveBtn)
        root.addView(HorizontalScrollView(this).apply { isFillViewport = true; isHorizontalScrollBarEnabled = false; addView(top, FrameLayout.LayoutParams(-1, dp(38))) }, LinearLayout.LayoutParams(-1, dp(38)))

        // ---- اللوحات
        val hierPanel = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(cPanel) }
        val hh = panelHeader(tr("التسلسل", "Hierarchy"))
        hh.addView(flatBtn("＋", Color.BLACK, orange) { popup(it, createItems()) })
        hierPanel.addView(hh)
        hierBody = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(4), dp(4), dp(4), dp(8)) }
        hierPanel.addView(ScrollView(this).apply { addView(hierBody) }, LinearLayout.LayoutParams(-1, 0, 1f))

        val sceneCol = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(cPanel) }
        val sh = panelHeader(tr("المشهد", "Scene"))
        toolRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
        sh.addView(HorizontalScrollView(this).apply { isHorizontalScrollBarEnabled = false; addView(toolRow) })
        sceneCol.addView(sh)
        scene = SceneView(this) { refreshAll() }
        glView = GlSceneView(this, { info -> onRenderInfo(info) }, { err -> say(tr("تعذّر تشغيل العرض الواقعي", "Realistic view failed") + ": " + err); realistic = false; applyViewMode() })
        scene.onChanged = { if (realistic) glView?.requestRender() }
        hintText = TextView(this).apply {
            setTextColor(Color.parseColor("#DDDDDD")); textSize = 11f; setPadding(dp(8), dp(3), dp(8), dp(3))
            background = round(Color.parseColor("#88000000"), 8); gravity = Gravity.CENTER
        }
        val sceneBox = FrameLayout(this).apply {
            addView(glView, FrameLayout.LayoutParams(-1, -1))
            addView(scene, FrameLayout.LayoutParams(-1, -1))
            addView(hintText, FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply { bottomMargin = dp(4) })
        }
        sceneCol.addView(sceneBox, LinearLayout.LayoutParams(-1, 0, 1f))
        applyViewMode()

        val inspPanel = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(cPanel) }
        val ih = panelHeader(tr("الخصائص", "Inspector"))
        inspTitle = TextView(this).apply { setTextColor(Color.LTGRAY); textSize = 12f; setPadding(dp(6), 0, dp(6), 0); maxLines = 1 }
        ih.addView(inspTitle)
        inspPanel.addView(ih)
        inspBody = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(6), dp(6), dp(6), dp(12)) }
        inspPanel.addView(ScrollView(this).apply { addView(inspBody) }, LinearLayout.LayoutParams(-1, 0, 1f))

        weighted(hierPanel, 0.8f, "wHier2", true); weighted(sceneCol, 3.2f, "wScene2", true); weighted(inspPanel, 1.5f, "wInsp2", true)
        val upper = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        upper.addView(hierPanel); upper.addView(divider(true, hierPanel, sceneCol)); upper.addView(sceneCol)
        upper.addView(divider(true, sceneCol, inspPanel)); upper.addView(inspPanel)

        // ---- الشريط السفلي: المشروع / السجل
        val bottom = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(cPanel) }
        val bh = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL; setBackgroundColor(cHeader); setPadding(dp(4), 0, dp(4), 0) }
        bottomTabs = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        bh.addView(bottomTabs); bh.addView(View(this), LinearLayout.LayoutParams(0, 1, 1f))
        bottomActions = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        bh.addView(bottomActions)
        bottom.addView(bh, LinearLayout.LayoutParams(-1, dp(32)))
        bottomBody = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(8), dp(4), dp(8), dp(8)) }
        bottomScroll = ScrollView(this).apply { addView(bottomBody) }
        bottom.addView(bottomScroll, LinearLayout.LayoutParams(-1, 0, 1f))

        weighted(upper, 3.0f, "wUpper2", false); weighted(bottom, 1.4f, "wBottom2", false)
        upperPanel = upper; bottomPanel = bottom
        bottomDiv = divider(false, upper, bottom)
        // زر الطيّ/الفتح للوحة السفلية
        bh.addView(flatBtn(if (bottomOpen) "▾" else "▴", Color.WHITE, Color.TRANSPARENT, 28) { bottomOpen = !bottomOpen; prefs.edit().putBoolean("bottomOpen", bottomOpen).apply(); buildUi(); refreshAll() })
        val mid = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        mid.addView(upper); mid.addView(bottomDiv); mid.addView(bottom)
        applyBottom()
        root.addView(mid, LinearLayout.LayoutParams(-1, 0, 1f))

        // ---- شريط الحالة
        statusText = TextView(this).apply {
            setTextColor(Color.LTGRAY); textSize = 11f; setPadding(dp(10), 0, dp(10), 0); gravity = Gravity.CENTER_VERTICAL
            setBackgroundColor(Color.parseColor("#0F0F0F")); maxLines = 1
        }
        root.addView(statusText, LinearLayout.LayoutParams(-1, dp(20)))
        setContentView(root)
        goImmersive()
        pendingMessage?.let { say(it); pendingMessage = null }
    }
    private var pendingLangApplied = false

    // ------------------------------------------------------------------ القوائم
    private fun hasSel() = status.optInt("selectionCount") > 0
    private fun hasProject() = status.optBoolean("hasProject")

    private fun fileMenu() = listOf(
        MenuItemDef(tr("حفظ المشروع", "Save project"), hasProject()) { doSave() },
        MenuItemDef(tr("استيراد مشروع/ملف (Unity وغيره)", "Import project/file"), hasProject() && !playing) { startImportPicker() },
        MenuItemDef(tr("استيراد من مسار", "Import from path"), hasProject() && !playing) { askText(tr("استيراد من مسار", "Import from path"), "/storage/emulated/0/") { analyzePath(it, null) } },
        MenuItemDef(tr("فحص الأصول", "Scan assets"), hasProject()) { val r = HindNative.api("project.scan"); say(if (r.optBoolean("ok")) r.optString("summary") else r.optString("error")); refreshAll() },
        MenuItemDef(tr("مشهد تجريبي (أرضية + كرة + مكعب)", "Add demo scene"), hasProject() && !playing) { demoScene(); refreshAll() },
        MenuItemDef(tr("تصدير اللعبة…", "Export game…"), hasProject() && !playing) { exportDialog() },
        MenuItemDef(if (Strings.lang == "ar") "English" else "العربية") {
            call("layout.setLanguage", JSONObject().put("language", if (Strings.lang == "ar") "en" else "ar"), refresh = false)
            Strings.lang = if (Strings.lang == "ar") "en" else "ar"; buildUi(); refreshAll()
        }
    )

    private fun editMenu() = listOf(
        MenuItemDef(tr("تراجع", "Undo"), status.optBoolean("canUndo")) { call("undo") },
        MenuItemDef(tr("إعادة", "Redo"), status.optBoolean("canRedo")) { call("redo") },
        MenuItemDef(tr("نسخ الكائن المحدد", "Duplicate"), hasSel()) { call("duplicate") },
        MenuItemDef(tr("حذف الكائن المحدد", "Delete"), hasSel()) { call("delete") },
        MenuItemDef(tr("إعادة تسمية", "Rename"), hasSel()) { selectedNode()?.let { n -> objectRename(n.getString("id"), n.optString("name")) } },
        MenuItemDef(tr("تركيز الكاميرا على المحدد", "Focus selected"), hasSel()) { call("camera.focus") }
    )

    private fun createItems() = listOf(
        MenuItemDef(tr("كائن فارغ", "Empty object")) { call("create", JSONObject().put("name", tr("كائن جديد", "New Object"))) },
        MenuItemDef(tr("مكعب", "Cube")) { call("create", JSONObject().put("name", tr("مكعب", "Cube")).put("primitive", "cube")) },
        MenuItemDef(tr("كرة", "Sphere")) { call("create", JSONObject().put("name", tr("كرة", "Sphere")).put("primitive", "sphere")) },
        MenuItemDef(tr("مستوى", "Plane")) { call("create", JSONObject().put("name", tr("مستوى", "Plane")).put("primitive", "plane")) },
        MenuItemDef(tr("كاميرا", "Camera")) { createWith(tr("كاميرا", "Camera"), "Camera") },
        MenuItemDef(tr("إضاءة", "Light")) { createWith(tr("إضاءة", "Light"), "Light") }
    )

    private fun objectMenuItems(): List<MenuItemDef> {
        val items = ArrayList<MenuItemDef>(createItems())
        items.add(MenuItemDef(tr("ابن للمحدد", "Child of selected"), hasSel()) {
            selectedNode()?.let { n -> call("create", JSONObject().put("name", tr("كائن جديد", "New Object")).put("parent", n.getString("id"))) }
        })
        items.add(MenuItemDef("Prefab…", hasProject() && !playing) { prefabDialog() })
        return items
    }

    private fun componentMenu(): List<MenuItemDef> {
        val en = hasSel() && !playing
        return listOf(
            MenuItemDef(tr("جسم فيزيائي (Rigidbody)", "Rigidbody"), en) { addToSelected("Rigidbody") },
            MenuItemDef(tr("مصادم صندوق", "Box Collider"), en) { addToSelected("BoxCollider") },
            MenuItemDef(tr("مصادم كرة", "Sphere Collider"), en) { addToSelected("SphereCollider") },
            MenuItemDef(tr("مصادم كبسولة", "Capsule Collider"), en) { addToSelected("CapsuleCollider") },
            MenuItemDef(tr("كل المكوّنات…", "All components…"), en) { allComponentsDialog() },
            MenuItemDef(tr("معاينة فيزياء 3 ثوانٍ", "Preview physics 3s"), hasProject() && !playing) { physicsPreview() }
        )
    }

    private fun viewMenu() = listOf(
        MenuItemDef(if (realistic) tr("✔ عرض واقعي", "✔ Realistic") else tr("عرض واقعي", "Realistic"), hasProject()) { realistic = true; applyViewMode(); refreshAll() },
        MenuItemDef(if (!realistic) tr("✔ عرض سلكي", "✔ Wireframe") else tr("عرض سلكي", "Wireframe"), hasProject()) { realistic = false; applyViewMode(); refreshAll() },
        MenuItemDef(if (status.optBoolean("snap")) tr("✔ مغناطيس", "✔ Snap") else tr("مغناطيس (Snap)", "Snap"), hasProject()) { call("setSnap", JSONObject().put("enabled", !status.optBoolean("snap"))) },
        MenuItemDef(tr("تركيز على المحدد", "Focus selected"), hasSel()) { call("camera.focus") }
    )

    private fun doSave() {
        val r = call("project.save")
        if (r.optBoolean("ok")) say(tr("تم الحفظ ✔", "Saved ✔"))
    }

    private fun createWith(name: String, comp: String) {
        val r = HindNative.api("create", JSONObject().put("name", name))
        if (!r.optBoolean("ok")) { say(r.optString("error")); return }
        val a = HindNative.api("addComponent", JSONObject().put("id", r.optString("id")).put("type", comp))
        say(if (a.optBoolean("ok")) "" else a.optString("error")); refreshAll()
    }

    private fun addToSelected(type: String) {
        val n = selectedNode() ?: run { say(tr("حدّد كائناً أولاً", "Select an object first")); return }
        call("addComponent", JSONObject().put("id", n.getString("id")).put("type", type))
    }

    private fun allComponentsDialog() {
        val n = selectedNode() ?: run { say(tr("حدّد كائناً أولاً", "Select an object first")); return }
        val addable = HindNative.api("inspector", JSONObject().put("id", n.getString("id"))).optJSONArray("addable") ?: JSONArray()
        val names = Array(addable.length()) { addable.getString(it) }
        val labels = Array(names.size) { compName(names[it]) }
        AlertDialog.Builder(this).setTitle(tr("إضافة مكوّن", "Add Component")).setItems(labels) { _, w ->
            call("addComponent", JSONObject().put("id", n.getString("id")).put("type", names[w]))
        }.show()
    }

    private fun physicsPreview() {
        val r = HindNative.api("physics.simulate", JSONObject().put("seconds", 3))
        if (!r.optBoolean("ok")) { say(r.optString("error")); return }
        val bodies = r.optJSONArray("bodies") ?: JSONArray()
        say(tr("معاينة الفيزياء: ${bodies.length()} جسم، ${r.optInt("steps")} خطوة (لا تغيّر المشهد). للتجربة الحية اضغط ▶ تشغيل", "Physics preview: ${bodies.length()} bodies"))
    }

    /** مشهد تجريبي: أرضية بمصادم، كرة تسقط عليها بفيزياء، ومكعب. */
    private fun demoScene() {
        fun mk(name: String, prim: String, pos: DoubleArray, scale: DoubleArray?): String {
            val r = HindNative.api("create", JSONObject().put("name", name).put("primitive", prim))
            val id = r.optString("id")
            if (id.isNotEmpty()) {
                val t = JSONObject().put("id", id).put("position", JSONArray(pos.toList()))
                if (scale != null) t.put("scale", JSONArray(scale.toList()))
                HindNative.api("setTransform", t)
            }
            return id
        }
        fun addWith(id: String, type: String, key: String?, value: JSONArray?) {
            HindNative.api("addComponent", JSONObject().put("id", id).put("type", type))
            if (key == null || value == null) return
            val comps = HindNative.api("inspector", JSONObject().put("id", id)).optJSONArray("components") ?: return
            for (i in comps.length() - 1 downTo 0) {
                val c = comps.getJSONObject(i)
                if (c.optString("type") == type) {
                    val data = c.getJSONObject("data").put(key, value)
                    HindNative.api("setComponent", JSONObject().put("id", id).put("index", c.getInt("index")).put("data", data)); return
                }
            }
        }
        val ground = mk(tr("أرضية", "Ground"), "cube", doubleArrayOf(0.0, -0.1, 0.0), doubleArrayOf(10.0, 0.2, 10.0))
        if (ground.isNotEmpty()) addWith(ground, "BoxCollider", "size", JSONArray(listOf(10.0, 0.2, 10.0)))
        val ball = mk(tr("كرة", "Ball"), "sphere", doubleArrayOf(0.0, 4.0, 0.0), null)
        if (ball.isNotEmpty()) { addWith(ball, "SphereCollider", null, null); addWith(ball, "Rigidbody", null, null) }
        mk(tr("مكعب", "Cube"), "cube", doubleArrayOf(2.5, 0.5, 0.0), null)
    }

    // ------------------------------------------------------------------ Play
    private val handler = Handler(Looper.getMainLooper())
    private var playing = false
    private var lastTick = 0L
    private val tick = object : Runnable {
        override fun run() {
            if (!playing) return
            val now = System.nanoTime()
            val dt = ((now - lastTick) / 1e9).coerceIn(0.0, 0.1); lastTick = now
            val r = HindNative.api("play.step", JSONObject().put("dt", dt))
            if (!r.optBoolean("ok")) { stopPlay(); say(r.optString("error")); return }
            val st = r.optJSONObject("stats")
            val logs = r.optJSONArray("logs"); val errs = r.optJSONArray("errors")
            val last = if (logs != null && logs.length() > 0) logs.optString(logs.length() - 1) else ""
            val e = errs?.length() ?: 0
            say(tr("▶ يعمل — إطار ${st?.optInt("frames") ?: 0} · ${"%.1f".format(st?.optDouble("avgStepMs") ?: 0.0)} مللي", "▶ Running — frame ${st?.optInt("frames") ?: 0}") +
                (if (e > 0) tr(" · أخطاء: $e — ${errs?.optString(0)}", " · errors: $e") else "") + (if (last.isNotEmpty()) "  |  $last" else ""))
            scene.invalidate()
            handler.postDelayed(this, 16)
        }
    }
    private fun startPlay() {
        val r = HindNative.api("play.start", JSONObject())
        if (!r.optBoolean("ok")) { say(r.optString("error")); return }
        playing = true; scene.locked = true; lastTick = System.nanoTime(); handler.post(tick); refreshAll()
    }
    private fun stopPlay() {
        playing = false; scene.locked = false; handler.removeCallbacks(tick)
        HindNative.api("play.stop", JSONObject()); say(tr("■ توقف التشغيل — عاد المشهد كما كان", "■ Stopped — scene restored")); refreshAll()
    }

    private fun exportDialog() {
        val input = EditText(this).apply { setText("com.hindgame.mygame"); setSingleLine() }
        AlertDialog.Builder(this).setTitle(tr("تصدير اللعبة", "Export game"))
            .setMessage(tr("اسم الحزمة (Package):\nينتج مجلداً فيه game.hindpack وملفات التصدير. بناء APK نهائي غير جاهز بعد.", "Package name. Produces a folder with game.hindpack. A final APK build is not ready yet."))
            .setView(input)
            .setPositiveButton(tr("تصدير", "Export")) { _, _ ->
                val r = HindNative.api("export.game", JSONObject().put("name", "Export_" + System.currentTimeMillis() / 1000).put("package", input.text.toString().trim()))
                if (r.optBoolean("ok")) showInfo(tr("تم التصدير", "Exported"), tr("المجلد:\n", "Folder:\n") + File(projectDir, r.optString("path")).absolutePath + "\n\n" + tr("الملفات: ", "Files: ") + r.optInt("files") + "\n\n" + tr("هذه حزمة اللعبة (بيانات). لا يوجد APK بعد: وضع التشغيل المستقل داخل التطبيق قيد التطوير.", "This is the game data pack. No APK yet."))
                else showInfo(tr("فشل التصدير", "Export failed"), r.optString("error"))
            }.setNegativeButton(tr("إلغاء", "Cancel"), null).show()
    }

    // ------------------------------------------------------------------ call + تحديث
    private val allowedWhilePlaying = setOf("camera.focus", "camera.orbit", "camera.zoom", "camera.pan", "layout.setLanguage", "layout.setActive", "layout.setSceneFraction", "select", "project.save", "setTool", "setSnap")

    private fun call(cmd: String, args: JSONObject = JSONObject(), refresh: Boolean = true): JSONObject {
        if (playing && cmd !in allowedWhilePlaying) { say(tr("أوقف التشغيل ■ أولاً لتعديل المشهد", "Stop play first to edit")); return JSONObject().put("ok", false) }
        val r = HindNative.api(cmd, args)
        if (!r.optBoolean("ok")) say(r.optString("error")) else if (!playing) say("")
        if (refresh) refreshAll()
        return r
    }

    private fun refreshAll() {
        status = HindNative.api("status")
        refreshTop()
        refreshTools()
        refreshHierarchy()
        refreshInspector()
        refreshBottom()
        refreshHint()
        scene.invalidate()
        if (realistic) glView?.requestRender()
    }

    private fun refreshTop() {
        playBtn.text = if (playing) tr("■  إيقاف", "■  Stop") else tr("▶  تشغيل", "▶  Play")
        playBtn.background = round(if (playing) red else green)
        playBtn.alpha = if (hasProject()) 1f else 0.4f
        undoBtn.alpha = if (status.optBoolean("canUndo")) 1f else 0.35f
        redoBtn.alpha = if (status.optBoolean("canRedo")) 1f else 0.35f
        val dirty = status.optBoolean("dirty")
        saveBtn.text = tr("حفظ", "Save") + if (dirty) " ●" else ""
        saveBtn.setTextColor(if (dirty) orange else Color.WHITE)
    }

    private fun refreshTools() {
        toolRow.removeAllViews()
        val tool = status.optString("tool")
        fun toolBtn(name: String, label: String) {
            val on = tool == name
            toolRow.addView(flatBtn(label, if (on) Color.BLACK else Color.WHITE, if (on) orange else cField, 30) { call("setTool", JSONObject().put("tool", name)) })
        }
        toolBtn("move", "✥ " + tr("تحريك", "Move")); toolBtn("rotate", "⟳ " + tr("تدوير", "Rotate")); toolBtn("scale", "⤢ " + tr("تكبير", "Scale"))
        val snap = status.optBoolean("snap")
        toolRow.addView(flatBtn("▦ " + tr("مغناطيس", "Snap"), if (snap) Color.BLACK else Color.WHITE, if (snap) orange else cField, 30) { call("setSnap", JSONObject().put("enabled", !snap)) })
        toolRow.addView(flatBtn("◎ " + tr("تركيز", "Focus"), Color.WHITE, cField, 30) { call("camera.focus") })
        toolRow.addView(flatBtn(if (realistic) "◐ " + tr("واقعي", "Real") else "◌ " + tr("سلكي", "Wire"), Color.WHITE, cField, 30) { realistic = !realistic; applyViewMode(); refreshAll() })
    }

    private fun refreshHint() {
        val t = when {
            !hasProject() -> ""
            playing -> tr("▶ وضع التشغيل: حرّك الكاميرا فقط (إصبع = تدوير، إصبعان = تقريب)", "Play mode: camera only")
            !hasSel() -> tr("اضغط على كائن لتحديده · إصبع على الفراغ = تدوير · إصبعان = تقريب", "Tap an object to select · drag = orbit · pinch = zoom")
            else -> tr("اسحب الأسهم الملوّنة لتحريك الكائن · غيّر الأداة من الأعلى", "Drag the colored handles · change tool above")
        }
        hintText.text = t; hintText.visibility = if (t.isEmpty()) View.GONE else View.VISIBLE
    }

    private fun label(t: String, color: Int = Color.WHITE, size: Float = 14f, bold: Boolean = false) = TextView(this).apply {
        text = t; setTextColor(color); textSize = size; setPadding(0, dp(4), 0, dp(4))
        if (bold) typeface = Typeface.DEFAULT_BOLD
    }

    // --------------------------------------------------------------- Hierarchy
    private fun refreshHierarchy() {
        hierBody.removeAllViews()
        if (!hasProject()) { hierBody.addView(label(tr("لا يوجد مشروع", "No project"), grey)); return }
        val nodes = HindNative.api("hierarchy").optJSONArray("nodes") ?: JSONArray()
        if (nodes.length() == 0) hierBody.addView(label(tr("المشهد فارغ. اضغط ＋ لإضافة كائن.", "Empty scene. Tap ＋ to add."), grey))
        for (i in 0 until nodes.length()) {
            val n = nodes.getJSONObject(i)
            val id = n.getString("id"); val sel = n.optBoolean("selected")
            val row = LinearLayout(this).apply {
                orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL
                background = round(if (sel) selBg else Color.TRANSPARENT, 4)
                setPadding(dp(6) + dp(14) * n.optInt("depth"), 0, dp(2), 0)
                layoutParams = LinearLayout.LayoutParams(-1, dp(40)).apply { setMargins(0, dp(1), 0, dp(1)) }
            }
            val icon = if (n.optInt("children") > 0) "▾ " else "◆ "
            row.addView(TextView(this).apply {
                text = icon + n.optString("name"); textSize = 15f; maxLines = 1
                setTextColor(if (!n.optBoolean("active")) grey else Color.WHITE)
                layoutParams = LinearLayout.LayoutParams(0, -2, 1f)
            })
            if (sel) row.addView(flatBtn("⋮", Color.WHITE, Color.TRANSPARENT, 34) { objectMenu(id, n.optString("name")) })
            row.setOnClickListener { call("select", JSONObject().put("id", id)) }
            row.setOnLongClickListener { objectMenu(id, n.optString("name")); true }
            hierBody.addView(row)
        }
    }

    private fun objectRename(id: String, name: String) = askText(tr("إعادة تسمية", "Rename"), name) { if (it.isNotEmpty()) call("rename", JSONObject().put("id", id).put("name", it)) }

    private fun objectMenu(id: String, name: String) {
        val items = arrayOf(tr("إعادة تسمية", "Rename"), tr("إضافة ابن", "Add child"), tr("نسخ", "Duplicate"), tr("نقل إلى الجذر", "Move to root"), tr("تفعيل/تعطيل", "Toggle active"), tr("حذف", "Delete"))
        AlertDialog.Builder(this).setTitle(name).setItems(items) { _, which ->
            when (which) {
                0 -> objectRename(id, name)
                1 -> call("create", JSONObject().put("name", tr("كائن جديد", "New Object")).put("parent", id))
                2 -> { call("select", JSONObject().put("id", id), refresh = false); call("duplicate") }
                3 -> call("reparent", JSONObject().put("id", id).put("parent", ""))
                4 -> {
                    val cur = HindNative.api("inspector", JSONObject().put("id", id)).optBoolean("active", true)
                    call("setActive", JSONObject().put("id", id).put("active", !cur))
                }
                5 -> { call("select", JSONObject().put("id", id), refresh = false); call("delete") }
            }
        }.show()
    }

    private fun askText(title: String, initial: String, onOk: (String) -> Unit) {
        val input = EditText(this).apply { setText(initial); setSelection(initial.length) }
        AlertDialog.Builder(this).setTitle(title).setView(input)
            .setPositiveButton(tr("موافق", "OK")) { _, _ -> onOk(input.text.toString().trim()) }
            .setNegativeButton(tr("إلغاء", "Cancel"), null).show()
    }

    // --------------------------------------------------------------- Inspector
    private val compNames = mapOf(
        "Camera" to "كاميرا", "Light" to "إضاءة", "Rigidbody" to "جسم فيزيائي", "BoxCollider" to "مصادم صندوق",
        "SphereCollider" to "مصادم كرة", "CapsuleCollider" to "مصادم كبسولة", "MeshRenderer" to "عارض المجسّم", "Script" to "سكربت",
        "Animator" to "أنيميتور", "AudioSource" to "مصدر صوت", "ParticleEmitter" to "باعث جسيمات", "PrefabInstance" to "نسخة Prefab"
    )
    private val propNames = mapOf(
        "mass" to "الكتلة", "drag" to "مقاومة الحركة", "angularDrag" to "مقاومة الدوران", "useGravity" to "الجاذبية", "isKinematic" to "حركي (بلا فيزياء)",
        "center" to "المركز", "size" to "الحجم", "radius" to "نصف القطر", "height" to "الارتفاع", "isTrigger" to "مستشعر (Trigger)",
        "fovDeg" to "زاوية الرؤية", "nearPlane" to "أقرب مسافة", "farPlane" to "أبعد مسافة", "orthographic" to "عرض مسطح",
        "intensity" to "الشدة", "color" to "اللون", "range" to "المدى", "castShadows" to "يرمي ظلاً", "receiveShadows" to "يستقبل ظلاً",
        "volume" to "مستوى الصوت", "loop" to "تكرار", "speed" to "السرعة", "enabled" to "مفعّل", "mesh" to "المجسّم", "material" to "الخامة"
    )
    private fun compName(t: String) = if (Strings.lang == "ar") (compNames[t]?.let { "$it ($t)" } ?: t) else t
    private fun propName(k: String) = if (Strings.lang == "ar") (propNames[k]?.let { "$it · $k" } ?: k) else k

    private fun card(): LinearLayout = LinearLayout(this).apply {
        orientation = LinearLayout.VERTICAL; background = round(cCard, 8); setPadding(dp(10), dp(6), dp(10), dp(10))
        layoutParams = LinearLayout.LayoutParams(-1, -2).apply { setMargins(0, dp(4), 0, dp(6)) }
    }

    private fun refreshInspector() {
        inspBody.removeAllViews()
        if (!hasProject()) return
        val r = HindNative.api("inspector")
        if (!r.optBoolean("ok")) {
            inspTitle.text = ""
            inspBody.addView(label(tr("لم تحدّد أي كائن.\n\nاضغط على كائن في «التسلسل» أو في «المشهد» لتظهر خصائصه هنا وتعدّلها.", "Nothing selected.\nTap an object in the Hierarchy or Scene."), grey, 14f))
            return
        }
        val id = r.getString("id")
        inspTitle.text = r.optString("name")

        val head = card()
        head.addView(label(tr("الاسم", "Name"), grey, 12f))
        head.addView(textField(r.optString("name")) { v -> if (v.isNotEmpty()) call("rename", JSONObject().put("id", id).put("name", v)) })
        head.addView(CheckBox(this).apply {
            text = tr("مفعّل", "Active"); setTextColor(Color.WHITE); isChecked = r.optBoolean("active", true)
            setOnCheckedChangeListener { _, c -> call("setActive", JSONObject().put("id", id).put("active", c)) }
        })
        inspBody.addView(head)

        val t = r.getJSONObject("transform")
        val tc = card()
        tc.addView(label(tr("التحويل (Transform)", "Transform"), orange, 14f, true))
        fun vecRow(title: String, key: String) {
            tc.addView(label(title, grey, 12f))
            tc.addView(vecFields(t.getJSONArray(key)) { arr -> call("setTransform", JSONObject().put("id", id).put(key, arr)) })
        }
        vecRow(tr("الموضع", "Position"), "position"); vecRow(tr("الدوران", "Rotation"), "rotationEuler"); vecRow(tr("المقياس", "Scale"), "scale")
        inspBody.addView(tc)

        val comps = r.optJSONArray("components") ?: JSONArray()
        for (i in 0 until comps.length()) {
            val c = comps.getJSONObject(i)
            val index = c.getInt("index")
            val cc = card()
            val hd = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
            hd.addView(label(compName(c.getString("type")), orange, 14f, true), LinearLayout.LayoutParams(0, -2, 1f))
            hd.addView(flatBtn("✕", Color.parseColor("#FF8A80"), Color.TRANSPARENT, 30) { call("removeComponent", JSONObject().put("id", id).put("index", index)) })
            cc.addView(hd)
            val data = c.getJSONObject("data")
            val keys = data.keys()
            while (keys.hasNext()) addDataField(cc, id, index, data, keys.next())
            inspBody.addView(cc)
        }
        inspBody.addView(flatBtn("＋ " + tr("إضافة مكوّن", "Add Component"), Color.BLACK, orange, 40) { allComponentsDialog() })
    }

    private fun addDataField(col: LinearLayout, id: String, index: Int, data: JSONObject, key: String) {
        fun commit(newValue: Any) {
            val copy = JSONObject(data.toString())
            copy.put(key, newValue)
            call("setComponent", JSONObject().put("id", id).put("index", index).put("data", copy))
        }
        when (val v = data.get(key)) {
            is Boolean -> col.addView(CheckBox(this).apply {
                text = propName(key); setTextColor(Color.WHITE); isChecked = v
                setOnCheckedChangeListener { _, c -> commit(c) }
            })
            is Number -> { col.addView(label(propName(key), grey, 12f)); col.addView(numField(v.toDouble()) { commit(it) }) }
            is String -> { col.addView(label(propName(key), grey, 12f)); col.addView(textField(v) { commit(it) }) }
            is JSONArray -> {
                col.addView(label(propName(key), grey, 12f))
                if (v.length() == 3) col.addView(vecFields(v) { commit(it) }) else col.addView(label(v.toString(), grey, 12f))
            }
            else -> { col.addView(label(propName(key), grey, 12f)); col.addView(label(v.toString(), grey, 12f)) }
        }
    }

    private fun fmt(d: Double): String {
        val s = String.format(java.util.Locale.US, "%.4f", d).trimEnd('0').trimEnd('.')
        return if (s.isEmpty() || s == "-") "0" else s
    }

    private fun styleField(e: EditText) {
        e.setTextColor(Color.WHITE); e.background = round(cField, 6); e.setPadding(dp(8), dp(8), dp(8), dp(8))
        e.imeOptions = EditorInfo.IME_ACTION_DONE; e.setSingleLine(true); e.textSize = 14f
    }

    private fun commitOnDone(e: EditText, original: String, onCommit: (String) -> Unit) {
        var last = original
        val doIt = {
            val now = e.text.toString().trim()
            if (now != last) { last = now; onCommit(now) }
        }
        e.setOnEditorActionListener { _, action, _ -> if (action == EditorInfo.IME_ACTION_DONE) { doIt(); e.clearFocus(); true } else false }
        e.setOnFocusChangeListener { _, focus -> if (!focus) doIt() }
    }

    private fun textField(value: String, onCommit: (String) -> Unit): EditText = EditText(this).apply {
        setText(value); styleField(this); commitOnDone(this, value, onCommit)
    }

    private fun numField(value: Double, onCommit: (Double) -> Unit): EditText = EditText(this).apply {
        val s = fmt(value)
        setText(s); styleField(this)
        inputType = InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL or InputType.TYPE_NUMBER_FLAG_SIGNED
        commitOnDone(this, s) { txt -> txt.toDoubleOrNull()?.let(onCommit) ?: run { say(tr("قيمة غير رقمية", "Not a number")); refreshAll() } }
    }

    /** ثلاثة حقول X/Y/Z بألوان المحاور المعتادة. */
    private fun vecFields(arr: JSONArray, onCommit: (JSONArray) -> Unit): LinearLayout {
        val row = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; layoutDirection = View.LAYOUT_DIRECTION_LTR; gravity = Gravity.CENTER_VERTICAL }
        val vals = DoubleArray(3) { arr.optDouble(it, 0.0) }
        val axes = arrayOf("X" to Color.parseColor("#E05555"), "Y" to Color.parseColor("#55C055"), "Z" to Color.parseColor("#5588E0"))
        for (i in 0 until 3) {
            row.addView(TextView(this).apply { text = axes[i].first; setTextColor(axes[i].second); typeface = Typeface.DEFAULT_BOLD; setPadding(dp(4), 0, dp(3), 0) })
            val f = numField(vals[i]) { nv ->
                val out = JSONArray()
                for (j in 0 until 3) out.put(if (j == i) nv else vals[j])
                onCommit(out)
            }
            row.addView(f, LinearLayout.LayoutParams(0, -2, 1f).apply { setMargins(0, 0, dp(4), 0) })
        }
        return row
    }

    // ------------------------------------------------------- الشريط السفلي: المشروع / السجل
    private fun refreshBottom() {
        bottomTabs.removeAllViews(); bottomActions.removeAllViews(); bottomBody.removeAllViews()
        fun tab(id: String, title: String) {
            val on = bottomTab == id
            bottomTabs.addView(flatBtn(title, if (on) Color.BLACK else Color.WHITE, if (on) orange else Color.TRANSPARENT, 26) { bottomTab = id; if (!bottomOpen) { bottomOpen = true; prefs.edit().putBoolean("bottomOpen", true).apply(); buildUi(); refreshAll() } else refreshBottom() })
        }
        tab("project", tr("المشروع", "Project")); tab("console", tr("السجل", "Console"))
        if (!hasProject()) return
        if (bottomTab == "project") {
            bottomActions.addView(flatBtn(tr("استيراد", "Import") + " ▾", Color.BLACK, orange, 30) { v ->
                popup(v, listOf(
                    MenuItemDef(tr("اختيار ملف/مشروع Unity", "Pick file/project")) { startImportPicker() },
                    MenuItemDef(tr("من مسار", "From path")) { askText(tr("استيراد من مسار", "Import from path"), "/storage/emulated/0/") { analyzePath(it, null) } }
                ))
            })
            val assets = HindNative.api("assets.list", JSONObject().put("type", "Unknown")).optJSONArray("assets") ?: JSONArray()
            if (assets.length() == 0) bottomBody.addView(label(tr("لا توجد أصول بعد. اضغط «استيراد» لإضافة ملفات أو مشروع Unity.", "No assets yet. Use Import."), grey, 13f))
            for (i in 0 until assets.length()) {
                val a = assets.getJSONObject(i)
                bottomBody.addView(label("▫ ${a.optString("path")}   [${a.optString("type")}]", Color.WHITE, 13f))
            }
        } else {
            bottomActions.addView(flatBtn(tr("مسح", "Clear"), Color.WHITE, cField, 30) { HindNative.api("console.clear"); refreshBottom() })
            val entries = HindNative.api("console").optJSONArray("entries") ?: JSONArray()
            if (entries.length() == 0) bottomBody.addView(label(tr("السجل فارغ.", "Console is empty."), grey, 13f))
            for (i in entries.length() - 1 downTo 0) {
                val e = entries.getJSONObject(i)
                val color = when (e.optString("level")) { "error" -> Color.parseColor("#FF5555"); "warning" -> Color.parseColor("#FFC107"); else -> Color.LTGRAY }
                bottomBody.addView(label(e.optString("message"), color, 12f))
            }
        }
    }

    /** Prefab: كل الإجراءات تمر عبر أوامر prefab.* الحقيقية في المحرك. */
    private fun prefabDialog() {
        val labels = arrayOf(Strings.t("prefabCreate"), Strings.t("prefabInstantiate"), Strings.t("prefabUnpack"), Strings.t("prefabApply"))
        AlertDialog.Builder(this).setTitle(Strings.t("prefab")).setItems(labels) { _, i ->
            val node = selectedNode()
            when (i) {
                0 -> if (node == null) say(Strings.t("selectFirst"))
                     else call("prefab.create", JSONObject().put("id", node.getString("id")).put("name", node.getString("name").replace(Regex("[^A-Za-z0-9 _.-]"), "_").trim('.', ' ').ifEmpty { "Prefab" }.take(64)))
                1 -> {
                    val list = HindNative.api("assets.list", JSONObject().put("type", "Prefab")).optJSONArray("assets") ?: JSONArray()
                    if (list.length() == 0) { say(Strings.t("noPrefabs")); return@setItems }
                    val paths = Array(list.length()) { list.getJSONObject(it).getString("path") }
                    AlertDialog.Builder(this).setTitle(Strings.t("prefabInstantiate")).setItems(paths) { _, k ->
                        call("prefab.instantiate", JSONObject().put("asset", list.getJSONObject(k).getString("guid")))
                    }.show()
                }
                2 -> if (node == null) say(Strings.t("selectFirst")) else call("prefab.unpack", JSONObject().put("id", node.getString("id")))
                3 -> if (node == null) say(Strings.t("selectFirst")) else call("prefab.apply", JSONObject().put("id", node.getString("id")))
            }
        }.show()
    }


    // ------------------------------------------------------------------ IMPORT PROJECT
    private val reqPick = 4001

    private fun startImportPicker() {
        val i = Intent(Intent.ACTION_OPEN_DOCUMENT).apply { addCategory(Intent.CATEGORY_OPENABLE); type = "*/*" }
        startActivityForResult(i, reqPick)
    }

    @Deprecated("Deprecated in Java")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != reqPick || resultCode != RESULT_OK) return
        val uri = data?.data ?: return
        copyThenAnalyze(uri)
    }

    private fun displayName(uri: Uri): String {
        var n = "import.bin"
        contentResolver.query(uri, null, null, null, null)?.use { c ->
            val idx = c.getColumnIndex(OpenableColumns.DISPLAY_NAME)
            if (idx >= 0 && c.moveToFirst()) n = c.getString(idx) ?: n
        }
        return n.replace(Regex("[^\\p{L}\\p{N}._ -]"), "_").take(80)
    }

    /** نافذة تقدّم غير قابلة للإغلاق: المحرك أحادي الخيط فنمنع أي لمس أثناء العمل الخلفي. */
    private fun busyDialog(text: String): AlertDialog =
        AlertDialog.Builder(this).setMessage(text).setCancelable(false).create().also { it.show() }

    private fun copyThenAnalyze(uri: Uri) {
        val dir = File(cacheDir, "imports").apply { deleteRecursively(); mkdirs() }
        val target = File(dir, displayName(uri))
        val busy = busyDialog(Strings.t("copying"))
        Thread {
            var err: String? = null
            try {
                contentResolver.openInputStream(uri)?.use { input -> target.outputStream().use { input.copyTo(it, 1 shl 16) } }
                    ?: run { err = Strings.t("cannotRead") }
            } catch (e: Exception) { err = e.message ?: Strings.t("cannotRead") }
            runOnUiThread {
                busy.dismiss()
                if (err != null) { target.delete(); showInfo(Strings.t("importProject"), err!!) }
                else analyzePath(target.absolutePath, target)
            }
        }.start()
    }

    private fun mb(b: Long) = String.format("%.1f MB", b / 1048576.0)

    private fun statusAr(s: String) = when (s) {
        "imported" -> "✔ ناجح"; "partial" -> "◐ جزئي"; "needsConversion" -> "⟳ يحتاج تحويلاً"
        "unsupported" -> "✖ غير مدعوم"; "failed" -> "✖ فشل"; else -> s
    }

    private fun analyzePath(path: String, temp: File?) {
        // فك .unitypackage وقراءة المجلدات الكبيرة قد يطولان: نعمل في خيط خلفي خلف نافذة تمنع اللمس
        val busy = busyDialog(Strings.t("analyzing"))
        Thread {
            val r = HindNative.api("import.analyze", JSONObject().put("path", path))
            runOnUiThread {
                busy.dismiss()
                if (!r.optBoolean("ok")) {
                    temp?.delete()
                    showInfo(Strings.t("importProject"), r.optString("error") + "\n\n" + Strings.t("pathHint"))
                } else showAnalysis(r.getJSONObject("analysis"), temp)
            }
        }.start()
    }

    private fun showAnalysis(a: JSONObject, temp: File?) {
        val id = a.optString("id")
        val sb = StringBuilder()
        sb.append(if (a.optBoolean("unityProject")) "مشروع Unity ${a.optString("unityVersion")}\n" else "المصدر: ${a.optString("kind")}\n")
        sb.append("الوجهة: Assets/Imported/${a.optString("name")}\n")
        val counts = a.optJSONObject("counts")
        counts?.keys()?.asSequence()?.sorted()?.forEach { sb.append("• $it: ${counts.optInt(it)}\n") }
        sb.append("المساحة المطلوبة: ${mb(a.optLong("bytesNeeded"))}\n")
        val w = a.optJSONArray("warnings") ?: JSONArray()
        for (i in 0 until w.length()) sb.append("\n⚠ ${w.getString(i)}")
        val tv = label(sb.toString(), Color.WHITE, 14f)
        val sv = ScrollView(this).apply { setPadding(dp(16), dp(8), dp(16), dp(8)); addView(tv) }
        AlertDialog.Builder(this).setTitle(Strings.t("analysis")).setView(sv).setCancelable(false)
            .setPositiveButton(Strings.t("importAll")) { _, _ -> runImport(id, null, temp) }
            .setNeutralButton(Strings.t("selectItems")) { _, _ -> selectItems(a, temp) }
            .setNegativeButton(Strings.t("cancel")) { _, _ -> HindNative.api("import.cancel", JSONObject().put("id", id)); temp?.delete() }
            .show()
    }

    private fun selectItems(a: JSONObject, temp: File?) {
        val id = a.optString("id")
        val items = a.optJSONArray("items") ?: JSONArray()
        val paths = ArrayList<String>(); val labels = ArrayList<CharSequence>()
        for (i in 0 until items.length()) {
            val it = items.getJSONObject(i)
            if (it.optString("status") == "unsupported") continue
            paths.add(it.optString("path")); labels.add(it.optString("path"))
        }
        if (paths.size > 300) {
            showInfo(Strings.t("selectItems"), "العناصر كثيرة (${paths.size}). اختيار العناصر متاح حتى 300 عنصر؛ استخدم «استيراد كل المدعوم».")
            showAnalysis(a, temp); return
        }
        val checked = BooleanArray(paths.size) { true }
        AlertDialog.Builder(this).setTitle(Strings.t("selectItems")).setCancelable(false)
            .setMultiChoiceItems(labels.toTypedArray(), checked) { _, which, on -> checked[which] = on }
            .setPositiveButton(Strings.t("importSelected")) { _, _ ->
                val sel = paths.filterIndexed { i, _ -> checked[i] }
                if (sel.isEmpty()) showAnalysis(a, temp) else runImport(id, sel, temp)
            }
            .setNegativeButton(Strings.t("cancel")) { _, _ -> showAnalysis(a, temp) }
            .show()
    }

    private fun runImport(id: String, selected: List<String>?, temp: File?) {
        val busy = busyDialog(Strings.t("importing"))
        val args = JSONObject().put("id", id)
        if (selected != null) args.put("selected", JSONArray(selected))
        Thread {
            val r = HindNative.api("import.run", args)
            runOnUiThread {
                busy.dismiss(); temp?.delete()
                refreshAll()
                if (!r.optBoolean("ok")) { showInfo(Strings.t("importProject"), r.optString("error")); return@runOnUiThread }
                showReport(r.getJSONObject("report"))
            }
        }.start()
    }

    private fun showReport(rep: JSONObject) {
        val sb = StringBuilder(rep.optString("summary")).append("\n\n")
        val items = rep.optJSONArray("items") ?: JSONArray()
        for (i in 0 until minOf(items.length(), 200)) {
            val it = items.getJSONObject(i)
            sb.append("${statusAr(it.optString("status"))}  ${it.optString("source")}")
            if (it.optString("note").isNotEmpty()) sb.append("\n    ${it.optString("note")}")
            sb.append("\n")
        }
        if (items.length() > 200) sb.append("… و${items.length() - 200} عنصراً آخر\n")
        val w = rep.optJSONArray("warnings") ?: JSONArray()
        for (i in 0 until minOf(w.length(), 50)) sb.append("\n⚠ ${w.getString(i)}")
        showInfo(Strings.t("report"), sb.toString())
    }

    private fun showInfo(title: String, text: String) {
        val sv = ScrollView(this).apply { setPadding(dp(16), dp(8), dp(16), dp(8)); addView(label(text, Color.WHITE, 13f)) }
        AlertDialog.Builder(this).setTitle(title).setView(sv).setPositiveButton(Strings.t("ok"), null).show()
    }

}
