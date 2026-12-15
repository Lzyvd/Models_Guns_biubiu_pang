package com.gunsim.app.ui

import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Bitmap
import android.graphics.drawable.GradientDrawable
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.Switch
import android.widget.TextView
import com.gunsim.app.GunCfg
import com.gunsim.app.Native
import com.gunsim.app.Prefs
import com.gunsim.app.RenderCfg

/** Full-screen settings overlay with the five tabs: graphics, sound, gun, other, about. */
class SettingsPanel(context: Context, private val host: Host) : FrameLayout(context) {

    interface Host {
        val settings: Prefs
        fun runOnGl(block: () -> Unit)
        fun onRenderSettingsChanged()
        fun onGunSettingsChanged()
        fun onOtherSettingsChanged()
        fun requestCameraPermission()
        fun cameraPermissionGranted(): Boolean
        fun hasTorch(): Boolean
        fun testVibration()
        fun testSound(id: Int)
        fun glSize(): Pair<Int, Int>
        fun glInfo(): String
        fun closeSettings()
    }

    private data class Card(val title: String, val sub: String?, val cfg: GunCfg, val key: String)

    private val d = Theme.dp(context, 1f)
    private val handler = Handler(Looper.getMainLooper())
    private var tab = 0
    private val tabNames = listOf("画面", "声音", "枪械", "其他", "关于")
    private val tabViews = ArrayList<TextView>()
    private lateinit var content: LinearLayout
    private lateinit var scroll: ScrollView

    // gun previews
    private val previewCache = HashMap<String, Bitmap>()
    private val cardViews = ArrayList<Pair<String, ImageView>>()
    private var bigPreview: ImageView? = null
    private var bigCaption: TextView? = null
    private val previewRunnable = Runnable { renderPreviews(false) }
    private val applyRender = Runnable { host.onRenderSettingsChanged() }

    private val thumbW = 400
    private val thumbH = 225
    private val bigW = 800
    private val bigH = 450

    init {
        setWillNotDraw(false)
        visibility = View.GONE
        isClickable = true

        val backdrop = View(context)
        backdrop.setBackgroundColor(0x99000000.toInt())
        backdrop.setOnClickListener { host.closeSettings() }
        addView(backdrop, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))

        val card = LinearLayout(context)
        card.orientation = LinearLayout.VERTICAL
        card.background = PanelDrawable(0xFA13161B.toInt(), 0xFA0B0D10.toInt(), Theme.STROKE, d, cut = 18f * d)
        val lp = LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT)
        lp.gravity = Gravity.CENTER
        lp.setMargins((14f * d).toInt(), (12f * d).toInt(), (14f * d).toInt(), (12f * d).toInt())
        addView(card, lp)

        // header
        val header = LinearLayout(context)
        header.orientation = LinearLayout.HORIZONTAL
        header.gravity = Gravity.CENTER_VERTICAL
        header.setPadding((20f * d).toInt(), (10f * d).toInt(), (12f * d).toInt(), 0)
        val title = textView("设置", 21f, Theme.TEXT, true)
        title.letterSpacing = 0.2f
        header.addView(title, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        val close = IconButton(context, IconButton.CLOSE)
        close.onClick = { host.closeSettings() }
        header.addView(close, LinearLayout.LayoutParams((38f * d).toInt(), (38f * d).toInt()))
        card.addView(header, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))

        // tab bar
        val tabRow = LinearLayout(context)
        tabRow.orientation = LinearLayout.HORIZONTAL
        tabRow.setPadding((14f * d).toInt(), (4f * d).toInt(), (14f * d).toInt(), 0)
        tabNames.forEachIndexed { i, name ->
            val t = textView(name, 15.5f, Theme.TEXT_DIM, true)
            t.gravity = Gravity.CENTER
            t.letterSpacing = 0.1f
            t.setOnClickListener { showTab(i) }
            tabRow.addView(t, LinearLayout.LayoutParams(0, (42f * d).toInt(), 1f))
            tabViews.add(t)
        }
        card.addView(tabRow, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        val divider = View(context)
        divider.setBackgroundColor(Theme.STROKE)
        card.addView(divider, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Math.max(1f, d).toInt()))

        scroll = ScrollView(context)
        scroll.isVerticalScrollBarEnabled = false
        scroll.overScrollMode = View.OVER_SCROLL_NEVER
        content = LinearLayout(context)
        content.orientation = LinearLayout.VERTICAL
        content.setPadding((20f * d).toInt(), (6f * d).toInt(), (20f * d).toInt(), (22f * d).toInt())
        scroll.addView(content, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        card.addView(scroll, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
    }

    fun open() {
        visibility = View.VISIBLE
        showTab(tab)
    }

    fun close() {
        visibility = View.GONE
        handler.removeCallbacks(previewRunnable)
    }

    val isOpen: Boolean get() = visibility == View.VISIBLE

    private fun showTab(index: Int) {
        tab = index
        tabViews.forEachIndexed { i, t ->
            t.setTextColor(if (i == index) Theme.ACCENT else Theme.TEXT_DIM)
            t.background = if (i == index) underline(Theme.ACCENT, 2.5f) else null
        }
        content.removeAllViews()
        cardViews.clear()
        bigPreview = null
        bigCaption = null
        scroll.scrollTo(0, 0)
        when (index) {
            0 -> buildGraphics()
            1 -> buildSound()
            2 -> buildGun()
            3 -> buildOther()
            else -> buildAbout()
        }
    }

    // ---------------------------------------------------------------------------------------
    // pages
    // ---------------------------------------------------------------------------------------
    private fun buildGraphics() {
        val p = host.settings
        content.addView(section("画质预设"))
        val presetNames = Prefs.PRESETS.map { it.name }
        val custom = textView(if (p.preset == Prefs.PRESET_CUSTOM) "当前：自定义" else "", 12f, Theme.TEXT_DIM)
        content.addView(segmented(null, presetNames, { p.preset }, { i ->
            p.applyPreset(i)
            custom.text = ""
            scheduleRender()
            showTab(0)
        }))
        content.addView(custom)

        content.addView(section("渲染"))
        val (w, h) = host.glSize()
        content.addView(slider("渲染分辨率", 0.5f, 1.0f, { p.renderScale }, { p.renderScale = quantize(it, 0.05f) }, { v ->
            val rw = (w * v).toInt()
            val rh = (h * v).toInt()
            "${(v * 100).toInt()}%　$rw×$rh"
        }, { markCustom() }))
        content.addView(segmented("多重采样抗锯齿", listOf("关", "2×", "4×"), { when (p.msaa) { 4 -> 2; 2 -> 1; else -> 0 } }, {
            p.msaa = when (it) { 2 -> 4; 1 -> 2; else -> 0 }
            markCustom()
        }))
        content.addView(toggle("环境光遮蔽 (SSAO)", "枪械与桌面接触处的柔和暗部", { p.ssao }, { p.ssao = it; markCustom() }))
        content.addView(slider("遮蔽强度", 0.3f, 2.0f, { p.ssaoIntensity }, { p.ssaoIntensity = it }, { "%.2f".format(it) }, { markCustom() }))
        content.addView(toggle("实时阴影", "主光源的软阴影（PCSS）", { p.shadows }, { p.shadows = it; markCustom() }))
        content.addView(segmented("阴影精度", listOf("1024", "2048", "4096"), { when (p.shadowRes) { 1024 -> 0; 4096 -> 2; else -> 1 } }, {
            p.shadowRes = when (it) { 0 -> 1024; 2 -> 4096; else -> 2048 }
            markCustom()
        }))
        content.addView(slider("阴影柔和度", 0.02f, 0.40f, { p.shadowSoft }, { p.shadowSoft = it }, { "%.2f".format(it) }, { markCustom() }))
        content.addView(slider("反光强度", 0f, 1.5f, { p.reflection }, { p.reflection = it }, { "${(it * 100).toInt()}%" }, { markCustom() }))
        content.addView(toggle("泛光 (Bloom)", "枪口焰与高光的柔和溢出", { p.bloom }, { p.bloom = it; markCustom() }))
        content.addView(toggle("FXAA 后期抗锯齿", null, { p.fxaa }, { p.fxaa = it; markCustom() }))

        content.addView(section("枪械模型"))
        content.addView(segmented("模型精度", listOf("低", "中", "高"), { p.modelLod.coerceIn(0, 2) }, {
            p.modelLod = it
            markCustom()
        }))
        content.addView(textView("约 1.8 万 / 2.9 万 / 5.3 万三角面；精度越高表面细节越多", 12f, Theme.TEXT_DIM).apply {
            setPadding(0, (2f * d).toInt(), 0, (4f * d).toInt())
        })

        content.addView(section("镜头"))
        content.addView(slider("曝光", 0.6f, 1.6f, { p.exposure }, { p.exposure = it }, { "%.2f".format(it) }))
        content.addView(slider("暗角", 0f, 0.6f, { p.vignette }, { p.vignette = it }, { "%.2f".format(it) }))
    }

    private fun markCustom() {
        host.settings.preset = Prefs.PRESET_CUSTOM
        scheduleRender()
    }

    private fun scheduleRender() {
        handler.removeCallbacks(applyRender)
        handler.postDelayed(applyRender, 50)
    }

    private fun buildSound() {
        val p = host.settings
        content.addView(section("音量"))
        content.addView(slider("主音量", 0f, 1f, { p.masterVolume }, { p.masterVolume = it }, { "${(it * 100).toInt()}%" }))
        content.addView(slider("枪声", 0f, 1f, { p.shotVolume }, { p.shotVolume = it }, { "${(it * 100).toInt()}%" }))
        content.addView(slider("机械音效（上膛 / 换弹）", 0f, 1f, { p.mechVolume }, { p.mechVolume = it }, { "${(it * 100).toInt()}%" }))
        content.addView(slider("弹壳落地", 0f, 1f, { p.casingVolume }, { p.casingVolume = it }, { "${(it * 100).toInt()}%" }))
        content.addView(section("试听"))
        val row = LinearLayout(context)
        row.orientation = LinearLayout.HORIZONTAL
        val tests = listOf("枪声" to Native.SND_FIRE, "上膛" to Native.SND_SLIDE_FWD, "换弹" to Native.SND_MAG_IN, "弹壳" to Native.SND_CASING, "空击" to Native.SND_DRY)
        for ((name, id) in tests) {
            val b = button(name) { host.testSound(id) }
            val lp = LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f)
            lp.setMargins((3f * d).toInt(), 0, (3f * d).toInt(), 0)
            row.addView(b, lp)
        }
        content.addView(row)
        content.addView(textView("所有音效均由程序合成：枪口爆响、套筒循环、房间混响与黄铜弹壳的碰撞声。", 12f, Theme.TEXT_DIM).apply {
            setPadding(0, (12f * d).toInt(), 0, 0)
        })
    }

    private fun buildGun() {
        val p = host.settings

        val frame = LinearLayout(context)
        frame.orientation = LinearLayout.VERTICAL
        frame.background = PanelDrawable(0xFF0A0C0F.toInt(), 0xFF0E1115.toInt(), Theme.STROKE, d, cut = 12f * d)
        val img = ImageView(context)
        img.scaleType = ImageView.ScaleType.FIT_CENTER
        img.setBackgroundColor(0xFF0A0C0F.toInt())
        frame.addView(img, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, (150f * d).toInt()))
        val cap = textView("", 14f, Theme.TEXT, true)
        cap.setPadding((14f * d).toInt(), (8f * d).toInt(), (14f * d).toInt(), (9f * d).toInt())
        frame.addView(cap)
        content.addView(frame, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = (10f * d).toInt()
        })
        bigPreview = img
        bigCaption = cap
        updateCaption()

        fun cfg(model: Int = p.model, finish: Int = p.finish, grip: Int = p.grip, acc: Int = p.accessory) =
            GunCfg(model, finish, grip, acc, p.laserOn, false)

        fun key(c: GunCfg) = "${c.model}_${c.finish}_${c.grip}_${c.accessory}"

        content.addView(section("枪械型号"))
        content.addView(cards(Prefs.MODEL_NAMES.indices.map { i ->
            Card(Prefs.MODEL_NAMES[i], Prefs.MODEL_NOTES[i], cfg(model = i, finish = if (i == 2) 3 else p.finish), key(cfg(model = i, finish = if (i == 2) 3 else p.finish)))
        }, { p.model }, { i ->
            p.model = i
            if (i == 2) p.finish = 3
            gunChanged()
        }))

        content.addView(section("表面处理"))
        content.addView(cards(Prefs.FINISH_NAMES.indices.map { i ->
            Card(Prefs.FINISH_NAMES[i], null, cfg(finish = i), key(cfg(finish = i)))
        }, { p.finish }, { i ->
            p.finish = i
            if (i != 3 && p.model == 2) p.model = 0
            gunChanged()
        }))

        content.addView(section("握把"))
        content.addView(cards(Prefs.GRIP_NAMES.indices.map { i ->
            Card(Prefs.GRIP_NAMES[i], null, cfg(grip = i), key(cfg(grip = i)))
        }, { p.grip }, { i ->
            p.grip = i
            gunChanged()
        }))

        content.addView(section("配件"))
        content.addView(cards(Prefs.ACCESSORY_NAMES.indices.map { i ->
            Card(Prefs.ACCESSORY_NAMES[i], if (i == 1) "扳机护圈下方导轨安装" else null, cfg(acc = i), key(cfg(acc = i)))
        }, { p.accessory }, { i ->
            p.accessory = i
            gunChanged()
        }))
        content.addView(toggle("激光开关", "关闭后激光器不出光", { p.laserOn }, { p.laserOn = it; gunChanged(false) }))

        content.addView(section("摆放"))
        content.addView(segmented("枪口朝向", listOf("朝右", "朝左"), { if (p.muzzleLeft) 1 else 0 }, {
            p.muzzleLeft = it == 1
            host.onGunSettingsChanged()
        }))

        handler.post { renderPreviews(true) }
    }

    private fun updateCaption() {
        val p = host.settings
        val name = Prefs.MODEL_NAMES[p.model.coerceIn(0, 2)]
        val parts = mutableListOf(Prefs.FINISH_NAMES[p.finish.coerceIn(0, 5)], Prefs.GRIP_NAMES[p.grip.coerceIn(0, 3)])
        if (p.accessory == 1) parts.add("绿色激光")
        bigCaption?.text = "$name　·　${parts.joinToString(" / ")}"
    }

    private fun gunChanged(rerender: Boolean = true) {
        host.onGunSettingsChanged()
        updateCaption()
        if (!rerender) return
        // every card shows the whole gun, so all of them are re-rendered after any change
        for ((k, _) in cardViews) previewCache.remove(k)
        handler.removeCallbacks(previewRunnable)
        handler.postDelayed(previewRunnable, 120)
    }

    private fun renderPreviews(includeBig: Boolean) {
        if (tab != 2 || !isOpen) return
        val wanted = ArrayList<Pair<String, GunCfg>>()
        for ((k, _) in cardViews) {
            if (previewCache.containsKey(k)) continue
            val c = parseKey(k) ?: continue
            if (wanted.none { it.first == k }) wanted.add(k to c)
        }
        val bigKey = "big_${host.settings.model}_${host.settings.finish}_${host.settings.grip}_${host.settings.accessory}"
        val doBig = includeBig || bigPreview?.tag != bigKey
        if (wanted.isEmpty() && !doBig) return
        if (previewCache.size > 48) {
            // keep the thumbnail cache bounded: every model / finish / grip / accessory combination
            // has its own preview, and each one costs about 360 kB
            val keep = bigKey
            val big = previewCache[keep]
            previewCache.clear()
            if (big != null) previewCache[keep] = big
        }

        // cards in small batches so the scene behind keeps animating
        val chunks = wanted.chunked(4)
        fun runChunk(index: Int) {
            if (index >= chunks.size) {
                if (doBig) renderBatch(listOf(bigKey to host.settings.gunCfg()), bigW, bigH) { map ->
                    val bmp = map[bigKey] ?: return@renderBatch
                    previewCache[bigKey] = bmp
                    if (tab == 2) {
                        bigPreview?.setImageBitmap(bmp)
                        bigPreview?.tag = bigKey
                    }
                }
                return
            }
            renderBatch(chunks[index], thumbW, thumbH) { map ->
                for ((k, bmp) in map) {
                    previewCache[k] = bmp
                    for ((ck, view) in cardViews) if (ck == k && tab == 2) view.setImageBitmap(bmp)
                }
            }
            handler.postDelayed({ runChunk(index + 1) }, 30)
        }
        runChunk(0)
    }

    private fun parseKey(key: String): GunCfg? {
        val parts = key.split("_")
        if (parts.size != 4) return null
        return try {
            GunCfg(parts[0].toInt(), parts[1].toInt(), parts[2].toInt(), parts[3].toInt(), host.settings.laserOn, false)
        } catch (_: NumberFormatException) {
            null
        }
    }

    private fun renderBatch(list: List<Pair<String, GunCfg>>, w: Int, h: Int, onDone: (Map<String, Bitmap>) -> Unit) {
        if (list.isEmpty()) return
        val flat = IntArray(list.size * 6)
        list.forEachIndexed { i, (_, c) -> c.toArray().copyInto(flat, i * 6) }
        host.runOnGl {
            val bytes = try {
                Native.nativeRenderPreviews(flat, list.size, w, h)
            } catch (_: Throwable) {
                null
            }
            handler.post {
                if (bytes == null || bytes.size < w * h * 4 * list.size) return@post
                val out = HashMap<String, Bitmap>()
                val frame = w * h * 4
                list.forEachIndexed { i, (key, _) ->
                    val bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
                    bmp.copyPixelsFromBuffer(java.nio.ByteBuffer.wrap(bytes, i * frame, frame))
                    out[key] = bmp
                }
                onDone(out)
            }
        }
    }

    private fun buildOther() {
        val p = host.settings
        content.addView(section("开枪反馈"))
        content.addView(slider("震动强度", 0f, 100f, { p.vibration.toFloat() }, { p.vibration = it.toInt() }, { v ->
            if (v <= 0f) "关闭" else "${v.toInt()}%"
        }))
        val tryRow = LinearLayout(context)
        tryRow.orientation = LinearLayout.HORIZONTAL
        tryRow.addView(button("试震") { host.testVibration() })
        content.addView(tryRow)

        val torchDesc = when {
            !host.hasTorch() -> "此设备没有可用的闪光灯"
            !host.cameraPermissionGranted() -> "需要相机权限，点击开关后授权"
            else -> "开枪瞬间点亮手机闪光灯约 0.1 秒"
        }
        content.addView(toggle("闪光灯闪烁", torchDesc, { p.torch && host.cameraPermissionGranted() }, { checked ->
            if (checked && !host.cameraPermissionGranted()) {
                host.requestCameraPermission()
            } else {
                p.torch = checked
            }
        }))
        content.addView(toggle("开枪时屏幕最亮", "开枪后约 0.3 秒内把屏幕亮度拉到最高，再恢复原亮度", { p.flashBright }, { p.flashBright = it }))
        content.addView(toggle("屏幕全白", "开枪瞬间全屏泛白后快速消退", { p.flashWhite }, { p.flashWhite = it }))

        content.addView(section("操作"))
        content.addView(toggle("音量下键开枪", "关闭后音量键恢复为系统默认行为", { p.volumeKeyFire }, { p.volumeKeyFire = it }))
        content.addView(toggle("保持屏幕常亮", null, { p.keepAwake }, { p.keepAwake = it; host.onOtherSettingsChanged() }))

        content.addView(section("重置"))
        val row = LinearLayout(context)
        row.orientation = LinearLayout.HORIZONTAL
        row.addView(button("恢复默认设置") {
            p.resetAll()
            host.onRenderSettingsChanged()
            host.onGunSettingsChanged()
            host.onOtherSettingsChanged()
            showTab(3)
        })
        content.addView(row)
    }

    private fun buildAbout() {
        content.addView(section("枪械模拟"))
        content.addView(textView("版本 1.0　·　Android OpenGL ES 3.0", 14f, Theme.TEXT_DIM).apply { setPadding(0, (4f * d).toInt(), 0, (10f * d).toInt()) })
        val paragraphs = listOf(
            "把一把 M1911 摆在木桌上：开枪、后坐、抛壳、换弹、上膛，全部实时渲染。",
            "操作：点击右下角扳机键开枪；点击弹匣自动换弹；按住弹匣向外拖动为手动换弹，把底部弹出的新弹匣拖到握把底部的弹匣口；换弹后拖动套筒（或点击套筒）上膛。",
            "枪械模型、贴图与全部音效均由程序生成，不含任何实拍或录音素材。",
            "渲染：PBR 金属材质、PCSS 软阴影、SSAO 环境光遮蔽、HDR 泛光、ACES 色调映射。",
            "设备：${host.glInfo()}"
        )
        for (s in paragraphs) {
            content.addView(textView(s, 13.5f, Theme.TEXT).apply {
                setLineSpacing(3f * d, 1f)
                setPadding(0, (4f * d).toInt(), 0, (4f * d).toInt())
            })
        }
    }

    // ---------------------------------------------------------------------------------------
    // widgets
    // ---------------------------------------------------------------------------------------
    private fun textView(text: String, size: Float, color: Int = Theme.TEXT, bold: Boolean = false): TextView {
        val t = TextView(context)
        t.text = text
        t.setTextColor(color)
        t.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, size)
        t.typeface = if (bold) Theme.condensedBold else Theme.condensed
        return t
    }

    private fun section(title: String): View {
        val l = LinearLayout(context)
        l.orientation = LinearLayout.HORIZONTAL
        l.gravity = Gravity.CENTER_VERTICAL
        l.setPadding(0, (16f * d).toInt(), 0, (6f * d).toInt())
        val bar = View(context)
        bar.setBackgroundColor(Theme.ACCENT)
        l.addView(bar, LinearLayout.LayoutParams((3f * d).toInt(), (14f * d).toInt()))
        val t = textView(title, 13.5f, Theme.ACCENT, true)
        t.letterSpacing = 0.14f
        t.setPadding((8f * d).toInt(), 0, 0, 0)
        l.addView(t)
        return l
    }

    private fun button(text: String, onClick: () -> Unit): TextView {
        val b = textView(text, 14f, Theme.TEXT, true)
        b.gravity = Gravity.CENTER
        b.setPadding((16f * d).toInt(), (9f * d).toInt(), (16f * d).toInt(), (9f * d).toInt())
        b.background = PanelDrawable(0xFF1D2128.toInt(), 0xFF15181D.toInt(), Theme.STROKE, d, radius = 5f * d)
        b.setOnClickListener { onClick() }
        return b
    }

    private fun slider(
        title: String,
        min: Float,
        max: Float,
        get: () -> Float,
        set: (Float) -> Unit,
        fmt: (Float) -> String,
        onChange: (() -> Unit)? = null
    ): View {
        val l = LinearLayout(context)
        l.orientation = LinearLayout.VERTICAL
        l.setPadding(0, (7f * d).toInt(), 0, (5f * d).toInt())
        val top = LinearLayout(context)
        top.orientation = LinearLayout.HORIZONTAL
        top.addView(textView(title, 14.5f), LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        val value = textView(fmt(get().coerceIn(min, max)), 14.5f, Theme.ACCENT, true)
        top.addView(value)
        l.addView(top)
        val bar = SeekBar(context)
        bar.max = 1000
        bar.progress = (((get().coerceIn(min, max) - min) / (max - min)) * 1000f).toInt()
        bar.progressTintList = ColorStateList.valueOf(Theme.ACCENT)
        bar.progressBackgroundTintList = ColorStateList.valueOf(0xFF2A2F37.toInt())
        bar.thumbTintList = ColorStateList.valueOf(Theme.ACCENT)
        bar.setPadding(0, (4f * d).toInt(), 0, 0)
        bar.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(sb: SeekBar?, progress: Int, fromUser: Boolean) {
                val v = min + (max - min) * progress / 1000f
                set(v)
                value.text = fmt(v)
                if (onChange != null) onChange() else scheduleRender()
            }

            override fun onStartTrackingTouch(sb: SeekBar?) {}
            override fun onStopTrackingTouch(sb: SeekBar?) {}
        })
        l.addView(bar, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        return l
    }

    private fun toggle(title: String, desc: String?, get: () -> Boolean, set: (Boolean) -> Unit): View {
        val l = LinearLayout(context)
        l.orientation = LinearLayout.HORIZONTAL
        l.gravity = Gravity.CENTER_VERTICAL
        l.setPadding(0, (8f * d).toInt(), 0, (8f * d).toInt())
        val texts = LinearLayout(context)
        texts.orientation = LinearLayout.VERTICAL
        texts.addView(textView(title, 14.5f))
        if (desc != null) texts.addView(textView(desc, 12f, Theme.TEXT_DIM))
        l.addView(texts, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        val sw = Switch(context)
        sw.showText = false
        sw.isChecked = get()
        sw.thumbTintList = ColorStateList(
            arrayOf(intArrayOf(android.R.attr.state_checked), intArrayOf()),
            intArrayOf(Theme.ACCENT, 0xFF8A929E.toInt())
        )
        sw.trackTintList = ColorStateList(
            arrayOf(intArrayOf(android.R.attr.state_checked), intArrayOf()),
            intArrayOf(Theme.withAlpha(Theme.ACCENT, 0.45f), 0xFF2A2F37.toInt())
        )
        sw.setOnCheckedChangeListener { _, checked -> set(checked) }
        l.addView(sw)
        return l
    }

    private fun segmented(title: String?, options: List<String>, get: () -> Int, set: (Int) -> Unit): View {
        val l = LinearLayout(context)
        l.orientation = LinearLayout.VERTICAL
        l.setPadding(0, (5f * d).toInt(), 0, (5f * d).toInt())
        if (title != null) l.addView(textView(title, 14.5f))
        val row = LinearLayout(context)
        row.orientation = LinearLayout.HORIZONTAL
        val buttons = arrayOfNulls<TextView>(options.size)
        fun refresh() {
            val sel = get()
            buttons.forEachIndexed { i, b ->
                if (b == null) return@forEachIndexed
                val on = i == sel
                b.setTextColor(if (on) 0xFF17120A.toInt() else Theme.TEXT)
                b.background = if (on) fill(Theme.ACCENT, Theme.ACCENT_HOT, 1f, 4f)
                else fill(0xFF1D2128.toInt(), 0xFF15181D.toInt(), 0f, 4f)
            }
        }
        options.forEachIndexed { i, name ->
            val b = textView(name, 14f, Theme.TEXT, true)
            b.gravity = Gravity.CENTER
            b.setPadding(0, (9f * d).toInt(), 0, (9f * d).toInt())
            b.setOnClickListener {
                set(i)
                refresh()
            }
            val lp = LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f)
            lp.setMargins((2f * d).toInt(), (4f * d).toInt(), (2f * d).toInt(), 0)
            row.addView(b, lp)
            buttons[i] = b
        }
        refresh()
        l.addView(row)
        return l
    }

    private fun cards(items: List<Card>, get: () -> Int, set: (Int) -> Unit): View {
        val scroller = HorizontalScrollView(context)
        scroller.isHorizontalScrollBarEnabled = false
        scroller.overScrollMode = View.OVER_SCROLL_NEVER
        val row = LinearLayout(context)
        row.orientation = LinearLayout.HORIZONTAL
        row.setPadding(0, (4f * d).toInt(), 0, (6f * d).toInt())
        val views = arrayOfNulls<View>(items.size)
        fun refresh() {
            val sel = get()
            views.forEachIndexed { i, v ->
                if (v == null) return@forEachIndexed
                v.background = if (i == sel) PanelDrawable(0xFF23201A.toInt(), 0xFF17140F.toInt(), Theme.ACCENT, 1.6f * d, radius = 6f * d)
                else PanelDrawable(0xFF1A1D23.toInt(), 0xFF12151A.toInt(), Theme.STROKE, d, radius = 6f * d)
            }
        }
        items.forEachIndexed { i, card ->
            val c = LinearLayout(context)
            c.orientation = LinearLayout.VERTICAL
            val img = ImageView(context)
            img.scaleType = ImageView.ScaleType.FIT_CENTER
            img.setBackgroundColor(0xFF0B0D10.toInt())
            c.addView(img, LinearLayout.LayoutParams((152f * d).toInt(), (86f * d).toInt()))
            val name = textView(card.title, 14f, Theme.TEXT, true)
            name.setPadding((8f * d).toInt(), (6f * d).toInt(), (8f * d).toInt(), 0)
            c.addView(name)
            if (card.sub != null) {
                val sub = textView(card.sub, 11f, Theme.TEXT_DIM)
                sub.setPadding((8f * d).toInt(), (1f * d).toInt(), (8f * d).toInt(), 0)
                sub.maxLines = 1
                c.addView(sub)
            }
            c.setPadding((3f * d).toInt(), (3f * d).toInt(), (3f * d).toInt(), (6f * d).toInt())
            c.setOnClickListener {
                set(i)
                refresh()
            }
            val lp = LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT)
            lp.setMargins(0, 0, (8f * d).toInt(), 0)
            row.addView(c, lp)
            views[i] = c
            previewCache[card.key]?.let { img.setImageBitmap(it) }
            cardViews.add(card.key to img)
        }
        refresh()
        scroller.addView(row)
        return scroller
    }

    private fun fill(top: Int, bottom: Int, strokeAlpha: Float, radius: Float): GradientDrawable {
        val g = GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, intArrayOf(top, bottom))
        g.cornerRadius = radius * d
        if (strokeAlpha > 0f) g.setStroke(Math.max(1f, d).toInt(), Theme.withAlpha(0xFFFFFFFF.toInt(), strokeAlpha * 0.25f))
        return g
    }

    private fun underline(color: Int, height: Float): BottomBarDrawable = BottomBarDrawable(color, height * d, 10f * d)

    private fun quantize(v: Float, step: Float): Float = Math.round(v / step) * step
}
