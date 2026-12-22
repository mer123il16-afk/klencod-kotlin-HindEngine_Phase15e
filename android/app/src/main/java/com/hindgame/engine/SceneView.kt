package com.hindgame.engine

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.view.MotionEvent
import android.view.View
import org.json.JSONObject
import kotlin.math.hypot

/**
 * Scene View: يرسم الخطوط التي تبنيها النواة، ويترجم اللمس إلى أوامر:
 *  - إصبع على مقبض Gizmo: سحب التحويل. إصبع على فراغ: تدوير الكاميرا. نقرة: اختيار.
 *  - إصبعان: تقريب (pinch) وتحريك (pan).
 */
class SceneView(context: Context, private val onEdited: () -> Unit) : View(context) {
    /** عند تعيينه يُطلب إعادة رسم العرض الواقعي كلما تغيّر المشهد */
    var onChanged: (() -> Unit)? = null
    /** true أثناء التشغيل: لا اختيار ولا مقابض، الكاميرا فقط */
    var locked = false
    /** true: خلفية شفافة وتُرسم الخطوط فوق العرض الواقعي */
    fun setOverlay(on: Boolean) { setBackgroundColor(if (on) Color.TRANSPARENT else Color.parseColor("#181818")); invalidate() }
    override fun invalidate() { super.invalidate(); onChanged?.invoke() }

    private enum class Mode { NONE, TAP, ORBIT, GIZMO, MULTI, IGNORE }

    private val palette = intArrayOf(
        Color.parseColor("#2E2E2E"), Color.parseColor("#444444"), Color.parseColor("#C0392B"), Color.parseColor("#27AE60"),
        Color.parseColor("#2980B9"), Color.parseColor("#9E9E9E"), Color.parseColor("#FF7A00"), Color.parseColor("#FF4444"),
        Color.parseColor("#44DD44"), Color.parseColor("#4488FF"), Color.parseColor("#FFE000"), Color.parseColor("#D0D0D0")
    )
    private val widths = floatArrayOf(1f, 1.5f, 2f, 2f, 2f, 2f, 3.5f, 4f, 4f, 4f, 5f, 2f)
    private val paints = Array(palette.size) { i ->
        Paint(Paint.ANTI_ALIAS_FLAG).apply { color = palette[i]; strokeWidth = widths[i] * resources.displayMetrics.density; style = Paint.Style.STROKE }
    }

    private var mode = Mode.NONE
    private var downX = 0f; private var downY = 0f; private var lastX = 0f; private var lastY = 0f
    private var pinchDist = 0f; private var midX = 0f; private var midY = 0f
    private val slop = 12f * resources.displayMetrics.density

    init { setBackgroundColor(Color.parseColor("#181818")) }

    override fun onDraw(canvas: Canvas) {
        val a = HindNative.renderLines(width.toFloat(), height.toFloat())
        var i = 0
        while (i + 4 < a.size) {
            val idx = a[i + 4].toInt().coerceIn(0, paints.size - 1)
            canvas.drawLine(a[i], a[i + 1], a[i + 2], a[i + 3], paints[idx])
            i += 5
        }
    }

    private fun xywh(x: Float, y: Float) = JSONObject().put("x", x.toDouble()).put("y", y.toDouble()).put("w", width.toDouble()).put("h", height.toDouble())

    private fun dist(e: MotionEvent) = hypot(e.getX(0) - e.getX(1), e.getY(0) - e.getY(1))

    override fun onTouchEvent(e: MotionEvent): Boolean {
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                parent?.requestDisallowInterceptTouchEvent(true)
                downX = e.x; downY = e.y; lastX = e.x; lastY = e.y
                mode = if (!locked && HindNative.api("gizmo.begin", xywh(e.x, e.y)).optBoolean("ok")) Mode.GIZMO else Mode.TAP
            }
            MotionEvent.ACTION_POINTER_DOWN -> {
                if (mode == Mode.GIZMO) { HindNative.api("gizmo.end"); onEdited() }
                if (e.pointerCount >= 2) {
                    mode = Mode.MULTI
                    pinchDist = dist(e)
                    midX = (e.getX(0) + e.getX(1)) / 2; midY = (e.getY(0) + e.getY(1)) / 2
                }
            }
            MotionEvent.ACTION_MOVE -> when (mode) {
                Mode.GIZMO -> { HindNative.api("gizmo.drag", xywh(e.x, e.y)); invalidate() }
                Mode.TAP, Mode.ORBIT -> {
                    if (mode == Mode.TAP && hypot(e.x - downX, e.y - downY) > slop) mode = Mode.ORBIT
                    if (mode == Mode.ORBIT) {
                        HindNative.api("camera.orbit", JSONObject().put("dx", (e.x - lastX).toDouble()).put("dy", (e.y - lastY).toDouble()))
                        invalidate()
                    }
                    lastX = e.x; lastY = e.y
                }
                Mode.MULTI -> if (e.pointerCount >= 2) {
                    val d = dist(e)
                    val mx = (e.getX(0) + e.getX(1)) / 2; val my = (e.getY(0) + e.getY(1)) / 2
                    if (pinchDist > 1f) HindNative.api("camera.zoom", JSONObject().put("scale", (d / pinchDist).toDouble()))
                    HindNative.api("camera.pan", JSONObject().put("dx", (mx - midX).toDouble()).put("dy", (my - midY).toDouble()).put("h", height.toDouble()))
                    pinchDist = d; midX = mx; midY = my
                    invalidate()
                }
                else -> {}
            }
            MotionEvent.ACTION_POINTER_UP -> if (e.pointerCount - 1 < 2) mode = Mode.IGNORE
            MotionEvent.ACTION_UP -> {
                when (mode) {
                    Mode.GIZMO -> { HindNative.api("gizmo.end"); onEdited() }
                    Mode.TAP -> { if (!locked) { HindNative.api("pick", xywh(e.x, e.y)); onEdited() } }
                    else -> {}
                }
                mode = Mode.NONE
                invalidate()
            }
            MotionEvent.ACTION_CANCEL -> {
                if (mode == Mode.GIZMO) { HindNative.api("gizmo.end"); onEdited() }
                mode = Mode.NONE
            }
        }
        return true
    }
}
