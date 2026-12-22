package com.hindgame.engine

import android.content.Context
import android.opengl.GLES30
import android.opengl.GLSurfaceView
import org.json.JSONObject
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

/**
 * العرض الواقعي (PBR) للمشهد عبر OpenGL ES 3. يرسم خلف SceneView الذي يبقى فوقه لرسم المقابض والتحديد واللمس.
 * العرض عند الطلب فقط (requestRender) لتوفير البطارية.
 */
class GlSceneView(context: Context, private val onInfo: (JSONObject) -> Unit, private val onError: (String) -> Unit) : GLSurfaceView(context) {
    private var w = 1
    private var h = 1
    private var ready = false

    init {
        setEGLContextClientVersion(3)
        setEGLConfigChooser(8, 8, 8, 8, 24, 0)
        setRenderer(object : Renderer {
            override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
                val err = HindNative.renderInit()
                ready = err.isEmpty()
                if (!ready) post { onError(err) }
            }
            override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) { w = width; h = height }
            override fun onDrawFrame(gl: GL10?) {
                if (!ready) { GLES30.glClearColor(0.16f, 0.16f, 0.18f, 1f); GLES30.glClear(GLES30.GL_COLOR_BUFFER_BIT); return }
                val s = HindNative.renderFrame(w, h)
                try { val j = JSONObject(s); post { onInfo(j) } } catch (_: Exception) {}
            }
        })
        renderMode = RENDERMODE_WHEN_DIRTY
    }
}
