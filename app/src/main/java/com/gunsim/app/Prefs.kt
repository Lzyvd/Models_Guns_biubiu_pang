package com.gunsim.app

import android.content.Context
import android.content.SharedPreferences

/** All persisted user settings.  Reads are cheap; writes are asynchronous. */
class Prefs(context: Context) {
    private val sp: SharedPreferences = context.getSharedPreferences("gunsim", Context.MODE_PRIVATE)

    // ---- graphics -------------------------------------------------------------------------
    var preset: Int
        get() = sp.getInt("preset", PRESET_BALANCED)
        set(v) = put("preset", v)
    var renderScale: Float
        get() = sp.getFloat("renderScale", 0.8f)
        set(v) = put("renderScale", v)
    var msaa: Int
        get() = sp.getInt("msaa", 2)
        set(v) = put("msaa", v)
    var shadowRes: Int
        get() = sp.getInt("shadowRes", 2048)
        set(v) = put("shadowRes", v)
    var shadows: Boolean
        get() = sp.getBoolean("shadows", true)
        set(v) = put("shadows", v)
    var shadowSoft: Float
        get() = sp.getFloat("shadowSoft", 0.12f)
        set(v) = put("shadowSoft", v)
    var ssao: Boolean
        get() = sp.getBoolean("ssao", true)
        set(v) = put("ssao", v)
    var ssaoIntensity: Float
        get() = sp.getFloat("ssaoIntensity", 1.0f)
        set(v) = put("ssaoIntensity", v)
    var bloom: Boolean
        get() = sp.getBoolean("bloom", true)
        set(v) = put("bloom", v)
    var fxaa: Boolean
        get() = sp.getBoolean("fxaa", true)
        set(v) = put("fxaa", v)
    var reflection: Float
        get() = sp.getFloat("reflection", 1.0f)
        set(v) = put("reflection", v)
    var exposure: Float
        get() = sp.getFloat("exposure", 1.0f)
        set(v) = put("exposure", v)
    var vignette: Float
        get() = sp.getFloat("vignette", 0.3f)
        set(v) = put("vignette", v)
    var modelLod: Int
        get() = sp.getInt("modelLod", 1)
        set(v) = put("modelLod", v)

    // ---- sound ----------------------------------------------------------------------------
    var masterVolume: Float
        get() = sp.getFloat("masterVolume", 0.9f)
        set(v) = put("masterVolume", v)
    var shotVolume: Float
        get() = sp.getFloat("shotVolume", 1.0f)
        set(v) = put("shotVolume", v)
    var mechVolume: Float
        get() = sp.getFloat("mechVolume", 0.85f)
        set(v) = put("mechVolume", v)
    var casingVolume: Float
        get() = sp.getFloat("casingVolume", 0.8f)
        set(v) = put("casingVolume", v)

    // ---- gun ------------------------------------------------------------------------------
    var model: Int
        get() = sp.getInt("model", 0)
        set(v) = put("model", v)
    var finish: Int
        get() = sp.getInt("finish", 1)
        set(v) = put("finish", v)
    var grip: Int
        get() = sp.getInt("grip", 0)
        set(v) = put("grip", v)
    var accessory: Int
        get() = sp.getInt("accessory", 0)
        set(v) = put("accessory", v)
    var laserOn: Boolean
        get() = sp.getBoolean("laserOn", true)
        set(v) = put("laserOn", v)
    var muzzleLeft: Boolean
        get() = sp.getBoolean("muzzleLeft", false)
        set(v) = put("muzzleLeft", v)

    // ---- other ----------------------------------------------------------------------------
    var vibration: Int
        get() = sp.getInt("vibration", 70)
        set(v) = put("vibration", v)
    var torch: Boolean
        get() = sp.getBoolean("torch", true)
        set(v) = put("torch", v)
    var flashBright: Boolean
        get() = sp.getBoolean("flashBright", true)
        set(v) = put("flashBright", v)
    var flashWhite: Boolean
        get() = sp.getBoolean("flashWhite", true)
        set(v) = put("flashWhite", v)
    var volumeKeyFire: Boolean
        get() = sp.getBoolean("volumeKeyFire", true)
        set(v) = put("volumeKeyFire", v)
    var keepAwake: Boolean
        get() = sp.getBoolean("keepAwake", true)
        set(v) = put("keepAwake", v)

    fun renderCfg(): RenderCfg = RenderCfg(
        renderScale = renderScale.coerceIn(0.35f, 1.0f),
        msaa = msaa,
        shadowRes = shadowRes,
        ssao = ssao,
        ssaoSamples = if (preset >= PRESET_ULTRA) 16 else if (preset == PRESET_HIGH) 12 else 8,
        ssaoIntensity = ssaoIntensity,
        ssaoRadius = 14.0f,
        bloom = bloom,
        bloomStrength = 0.07f,
        bloomThreshold = 1.3f,
        fxaa = fxaa,
        shadows = shadows,
        exposure = exposure,
        reflection = reflection,
        envRes = if (preset >= PRESET_HIGH) 128 else 64,
        vignette = vignette,
        grain = 0.010f,
        shadowSoft = shadowSoft,
        aniso = 8,
        modelLod = modelLod.coerceIn(0, 2)
    )

    fun gunCfg(): GunCfg = GunCfg(model, finish, grip, accessory, laserOn, muzzleLeft)

    fun applyPreset(index: Int) {
        val p = PRESETS[index]
        preset = index
        renderScale = p.scale
        msaa = p.msaa
        shadowRes = p.shadowRes
        ssao = p.ssao
        bloom = p.bloom
        fxaa = p.fxaa
        modelLod = p.lod
    }

    fun resetAll() {
        sp.edit().clear().apply()
    }

    private fun put(key: String, v: Int) = sp.edit().putInt(key, v).apply()
    private fun put(key: String, v: Float) = sp.edit().putFloat(key, v).apply()
    private fun put(key: String, v: Boolean) = sp.edit().putBoolean(key, v).apply()

    companion object {
        const val PRESET_LOW = 0
        const val PRESET_BALANCED = 1
        const val PRESET_HIGH = 2
        const val PRESET_ULTRA = 3
        const val PRESET_CUSTOM = 4

        data class QualityPreset(
            val name: String,
            val scale: Float,
            val msaa: Int,
            val shadowRes: Int,
            val ssao: Boolean,
            val bloom: Boolean,
            val fxaa: Boolean,
            val lod: Int
        )

        val PRESETS = listOf(
            QualityPreset("省电", 0.6f, 0, 1024, false, false, true, 0),
            QualityPreset("均衡", 0.8f, 2, 2048, true, true, true, 1),
            QualityPreset("高清", 1.0f, 4, 2048, true, true, true, 1),
            QualityPreset("极致", 1.0f, 4, 4096, true, true, true, 2)
        )

        val MODEL_NAMES = listOf("M1911", "M1911A1", "黄金 M1911")
        val MODEL_NOTES = listOf("经典政府型 · 圆弧握把背板", "二战军版 · 拱形背板 · 短扳机", "24K 镀金 · 礼仪收藏型")
        val FINISH_NAMES = listOf("磷化", "烤蓝", "镀铬", "镀金", "不锈钢", "沙漠色")
        val GRIP_NAMES = listOf("胡桃木", "棕色塑料", "黑色聚合物", "象牙白")
        val ACCESSORY_NAMES = listOf("无配件", "绿色激光")
    }
}
