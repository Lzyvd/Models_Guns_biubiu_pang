package com.gunsim.app

import android.content.Context
import android.opengl.GLSurfaceView
import android.view.MotionEvent
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

/** OpenGL ES 3 surface that hosts the native gun scene and forwards touches to it. */
class GunSurfaceView(context: Context, private val host: Host) : GLSurfaceView(context) {
    interface Host {
        val listener: Native.Listener
        fun renderSettings(): RenderCfg
        fun gunConfig(): GunCfg
        fun onNativeReady(ok: Boolean)
    }

    @Volatile
    var ready = false
        private set

    private val renderer = object : Renderer {
        override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
            ready = try {
                Native.nativeInit(context.assets, host.listener, host.renderSettings().toArray(), host.gunConfig().toArray())
            } catch (e: Throwable) {
                false
            }
            host.onNativeReady(ready)
        }

        override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
            if (ready) Native.nativeResize(width, height)
        }

        override fun onDrawFrame(gl: GL10?) {
            if (ready) Native.nativeFrame(System.nanoTime())
        }
    }

    init {
        setEGLContextClientVersion(3)
        // the scene renders into its own framebuffers; a depth buffer on the default one is not
        // needed but asking for it makes the config available on every device
        setEGLConfigChooser(8, 8, 8, 8, 16, 0)
        setRenderer(renderer)
        renderMode = RENDERMODE_CONTINUOUSLY
        preserveEGLContextOnPause = true
    }

    /** Runs [block] on the GL thread. */
    fun runOnGl(block: () -> Unit) {
        if (ready) queueEvent(block)
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (!ready) return false
        val action = when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> 0
            MotionEvent.ACTION_MOVE -> 1
            MotionEvent.ACTION_UP -> 2
            MotionEvent.ACTION_CANCEL -> 3
            else -> return false
        }
        val x = event.x
        val y = event.y
        queueEvent { Native.nativeTouch(action, x, y) }
        return true
    }
}
