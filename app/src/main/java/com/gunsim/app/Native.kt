package com.gunsim.app

import android.content.res.AssetManager

/** JNI entry points of the native renderer / simulation core (libgunsim.so). */
object Native {
    init {
        System.loadLibrary("gunsim")
    }

    /** Callbacks raised by the native side on the GL thread. */
    interface Listener {
        fun onSound(id: Int, intensity: Float)
        fun onFire()
        fun onHud(
            rounds: Int,
            chambered: Boolean,
            slideLocked: Boolean,
            magIn: Boolean,
            needRack: Boolean,
            laser: Boolean,
            hint: Int
        )
    }

    const val SND_FIRE = 1
    const val SND_DRY = 2
    const val SND_SLIDE_BACK = 3
    const val SND_SLIDE_FWD = 4
    const val SND_MAG_OUT = 5
    const val SND_MAG_IN = 6
    const val SND_CASING = 7
    const val SND_TRIGGER = 8
    const val SND_CASING_ROLL = 9

    const val HINT_NONE = 0
    const val HINT_EMPTY = 1
    const val HINT_RELOAD = 2
    const val HINT_RACK = 3
    const val HINT_READY = 4

    @JvmStatic
    external fun nativeInit(am: AssetManager, listener: Listener, settings: FloatArray, gun: IntArray): Boolean

    @JvmStatic
    external fun nativeShutdown()

    @JvmStatic
    external fun nativeResize(w: Int, h: Int)

    @JvmStatic
    external fun nativeFrame(nowNanos: Long)

    @JvmStatic
    external fun nativeFire()

    @JvmStatic
    external fun nativeTouch(action: Int, x: Float, y: Float)

    @JvmStatic
    external fun nativeSetRenderSettings(settings: FloatArray)

    @JvmStatic
    external fun nativeSetGun(gun: IntArray)

    @JvmStatic
    external fun nativeReset()

    @JvmStatic
    external fun nativeHud(): IntArray

    /** Renders [count] previews (6 ints per config: model, finish, grip, accessory, laserOn, muzzleLeft). */
    @JvmStatic
    external fun nativeRenderPreviews(cfgs: IntArray, count: Int, w: Int, h: Int): ByteArray?

    @JvmStatic
    external fun nativeGlInfo(): String
}

/** Mirror of the native RenderSettings struct; the field order of [toArray] is fixed by jni.cpp. */
data class RenderCfg(
    val renderScale: Float = 0.8f,
    val msaa: Int = 4,
    val shadowRes: Int = 2048,
    val ssao: Boolean = true,
    val ssaoSamples: Int = 12,
    val ssaoIntensity: Float = 1.0f,
    val ssaoRadius: Float = 14.0f,
    val bloom: Boolean = true,
    val bloomStrength: Float = 0.07f,
    val bloomThreshold: Float = 1.3f,
    val fxaa: Boolean = true,
    val shadows: Boolean = true,
    val exposure: Float = 1.0f,
    val reflection: Float = 1.0f,
    val envRes: Int = 64,
    val vignette: Float = 0.3f,
    val grain: Float = 0.010f,
    val shadowSoft: Float = 0.12f,
    val aniso: Int = 8,
    val modelLod: Int = 1,
    val whiteFlash: Float = 0.0f,
    val debugView: Int = 0
) {
    fun toArray(): FloatArray = floatArrayOf(
        renderScale, msaa.toFloat(), shadowRes.toFloat(), if (ssao) 1f else 0f, ssaoSamples.toFloat(), ssaoIntensity,
        ssaoRadius, if (bloom) 1f else 0f, bloomStrength, bloomThreshold, if (fxaa) 1f else 0f, if (shadows) 1f else 0f,
        exposure, reflection, envRes.toFloat(), vignette, grain, shadowSoft, aniso.toFloat(), modelLod.toFloat(),
        whiteFlash, debugView.toFloat()
    )
}

/** Mirror of the native GunConfig struct. */
data class GunCfg(
    val model: Int = 0,
    val finish: Int = 0,
    val grip: Int = 0,
    val accessory: Int = 0,
    val laserOn: Boolean = true,
    val muzzleLeft: Boolean = false
) {
    fun toArray(): IntArray = intArrayOf(model, finish, grip, accessory, if (laserOn) 1 else 0, if (muzzleLeft) 1 else 0)

    companion object {
        fun fromArray(a: IntArray): GunCfg = GunCfg(
            a.getOrElse(0) { 0 }, a.getOrElse(1) { 0 }, a.getOrElse(2) { 0 }, a.getOrElse(3) { 0 },
            a.getOrElse(4) { 1 } != 0, a.getOrElse(5) { 0 } != 0
        )
    }
}
