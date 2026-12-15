package com.gunsim.app

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.content.pm.PackageManager
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import android.window.OnBackInvokedCallback
import android.window.OnBackInvokedDispatcher
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.TextView
import com.gunsim.app.ui.HudView
import com.gunsim.app.ui.IconButton
import com.gunsim.app.ui.PillButton
import com.gunsim.app.ui.SettingsPanel
import com.gunsim.app.ui.Theme
import com.gunsim.app.ui.TriggerButton

/** Single-screen game activity: GL scene + HUD + settings overlay. */
class MainActivity : Activity(), GunSurfaceView.Host, SettingsPanel.Host {

    private lateinit var prefs: Prefs
    private lateinit var root: FrameLayout
    private lateinit var hudLayer: FrameLayout
    private lateinit var glView: GunSurfaceView
    private lateinit var hud: HudView
    private lateinit var trigger: TriggerButton
    private lateinit var settingsButton: IconButton
    private lateinit var laserButton: PillButton
    private lateinit var whiteOverlay: View
    private lateinit var loading: LinearLayout
    private lateinit var loadingText: TextView
    private lateinit var settingsPanel: SettingsPanel
    private lateinit var sounds: SoundBank
    private lateinit var effects: Effects

    private val handler = Handler(Looper.getMainLooper())
    private var nativeReady = false
    private var glInfoString = ""

    // only created on API 33+, where predictive back exists
    private val backCallback: OnBackInvokedCallback? =
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) OnBackInvokedCallback { closeSettings() } else null

    override val listener = object : Native.Listener {
        override fun onSound(id: Int, intensity: Float) {
            sounds.play(id, intensity)
        }

        override fun onFire() {
            handler.post { if (nativeReady) effects.onFire() }
        }

        override fun onHud(
            rounds: Int,
            chambered: Boolean,
            slideLocked: Boolean,
            magIn: Boolean,
            needRack: Boolean,
            laser: Boolean,
            hint: Int
        ) {
            handler.post { hud.setState(rounds, chambered, slideLocked, magIn, needRack, hint) }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        prefs = Prefs(this)
        applyKeepAwake()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            window.attributes = window.attributes.apply {
                layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
            }
        }

        root = FrameLayout(this)
        root.setBackgroundColor(Color.BLACK)
        setContentView(root)

        whiteOverlay = View(this)
        whiteOverlay.setBackgroundColor(Color.WHITE)
        whiteOverlay.visibility = View.GONE
        root.addView(whiteOverlay, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT))

        sounds = SoundBank(this, prefs)
        effects = Effects(this, prefs, whiteOverlay)

        glView = GunSurfaceView(this, this)
        root.addView(glView, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT))

        hudLayer = FrameLayout(this)
        root.addView(hudLayer, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT))

        hud = HudView(this)
        hudLayer.addView(hud, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT))

        val d = Theme.dp(this, 1f)
        settingsButton = IconButton(this, IconButton.GEAR)
        settingsButton.onClick = { openSettings() }
        settingsButton.contentDescription = "设置"
        hudLayer.addView(settingsButton, FrameLayout.LayoutParams((46f * d).toInt(), (46f * d).toInt(), Gravity.TOP or Gravity.START).apply {
            setMargins((14f * d).toInt(), (12f * d).toInt(), 0, 0)
        })

        laserButton = PillButton(this)
        laserButton.label = "激光"
        laserButton.onClick = {
            prefs.laserOn = !prefs.laserOn
            onGunSettingsChanged()
        }
        hudLayer.addView(laserButton, FrameLayout.LayoutParams((92f * d).toInt(), (32f * d).toInt(), Gravity.TOP or Gravity.END).apply {
            setMargins(0, (108f * d).toInt(), (14f * d).toInt(), 0)
        })

        trigger = TriggerButton(this)
        trigger.onFire = { fire() }
        trigger.contentDescription = "扳机"
        hudLayer.addView(trigger, FrameLayout.LayoutParams((100f * d).toInt(), (100f * d).toInt()))

        loading = LinearLayout(this)
        loading.orientation = LinearLayout.VERTICAL
        loading.gravity = Gravity.CENTER
        val bar = ProgressBar(this)
        bar.indeterminateTintList = android.content.res.ColorStateList.valueOf(Theme.ACCENT)
        loading.addView(bar, LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT))
        loadingText = TextView(this)
        loadingText.text = "正在装填弹药…"
        loadingText.setTextColor(Theme.TEXT_DIM)
        loadingText.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 15f)
        loadingText.typeface = Theme.condensed
        loadingText.setPadding(0, (14f * d).toInt(), 0, 0)
        loading.addView(loadingText)
        root.addView(loading, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT))

        settingsPanel = SettingsPanel(this, this)
        root.addView(settingsPanel, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT))

        layoutHud()
        applyImmersive()
        applyInsets()
        if (!effects.cameraPermissionGranted()) {
            requestPermissions(arrayOf(Manifest.permission.CAMERA), REQ_CAMERA)
        }
    }

    // ---- GunSurfaceView.Host ---------------------------------------------------------------
    override fun renderSettings(): RenderCfg = prefs.renderCfg()

    override fun gunConfig(): GunCfg = prefs.gunCfg()

    override fun onNativeReady(ok: Boolean) {
        handler.post {
            nativeReady = ok
            if (ok) {
                loading.visibility = View.GONE
                glView.runOnGl {
                    val info = try {
                        Native.nativeGlInfo()
                    } catch (_: Throwable) {
                        ""
                    }
                    handler.post { glInfoString = info }
                }
            } else {
                loadingText.text = "此设备不支持 OpenGL ES 3.0 浮点渲染目标，无法运行"
            }
        }
    }

    // ---- SettingsPanel.Host ----------------------------------------------------------------
    override val settings: Prefs get() = prefs

    override fun runOnGl(block: () -> Unit) {
        glView.runOnGl(block)
    }

    override fun onRenderSettingsChanged() {
        val cfg = prefs.renderCfg().toArray()
        glView.runOnGl { Native.nativeSetRenderSettings(cfg) }
    }

    override fun onGunSettingsChanged() {
        val cfg = prefs.gunCfg()
        hud.muzzleLeft = cfg.muzzleLeft
        layoutHud()
        val arr = cfg.toArray()
        glView.runOnGl { Native.nativeSetGun(arr) }
    }

    override fun onOtherSettingsChanged() {
        applyKeepAwake()
    }

    override fun requestCameraPermission() {
        requestPermissions(arrayOf(Manifest.permission.CAMERA), REQ_CAMERA)
    }

    override fun cameraPermissionGranted(): Boolean = effects.cameraPermissionGranted()

    override fun hasTorch(): Boolean = effects.hasTorch()

    override fun testVibration() {
        effects.vibrate(prefs.vibration)
    }

    override fun testSound(id: Int) {
        sounds.play(id, 1f)
    }

    override fun glSize(): Pair<Int, Int> = glView.width to glView.height

    override fun glInfo(): String = glInfoString

    override fun closeSettings() {
        settingsPanel.close()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            try {
                backCallback?.let { onBackInvokedDispatcher.unregisterOnBackInvokedCallback(it) }
            } catch (_: IllegalArgumentException) {
            }
        }
        applyImmersive()
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == REQ_CAMERA && grantResults.isNotEmpty() && grantResults[0] == PackageManager.PERMISSION_GRANTED) {
            prefs.torch = true
        }
    }

    // ---- actions ---------------------------------------------------------------------------
    private fun fire() {
        if (!nativeReady || settingsPanel.isOpen) return
        glView.runOnGl { Native.nativeFire() }
    }

    private fun openSettings() {
        if (!nativeReady) return
        settingsPanel.open()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            // predictive back: while the panel is open the back gesture closes it
            backCallback?.let { onBackInvokedDispatcher.registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, it) }
        }
    }

    private fun layoutHud() {
        val d = Theme.dp(this, 1f)
        val left = prefs.muzzleLeft
        val lp = trigger.layoutParams as FrameLayout.LayoutParams
        lp.gravity = Gravity.BOTTOM or (if (left) Gravity.START else Gravity.END)
        lp.setMargins((22f * d).toInt(), 0, (22f * d).toInt(), (20f * d).toInt())
        trigger.layoutParams = lp
        laserButton.visibility = if (prefs.accessory == 1) View.VISIBLE else View.GONE
        laserButton.active = prefs.laserOn
    }

    private fun applyKeepAwake() {
        if (prefs.keepAwake) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        else window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    }

    private fun applyImmersive() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            window.setDecorFitsSystemWindows(false)
            window.insetsController?.let {
                it.hide(WindowInsets.Type.statusBars() or WindowInsets.Type.navigationBars())
                it.systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            }
        } else {
            @Suppress("DEPRECATION")
            window.decorView.systemUiVisibility = (View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                or View.SYSTEM_UI_FLAG_FULLSCREEN
                or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                or View.SYSTEM_UI_FLAG_LAYOUT_STABLE)
        }
    }

    /** Keeps the HUD clear of the display cutout in landscape. */
    private fun applyInsets() {
        root.setOnApplyWindowInsetsListener { _, insets ->
            var l = 0
            var r = 0
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                val cut = insets.displayCutout
                if (cut != null) {
                    l = cut.safeInsetLeft
                    r = cut.safeInsetRight
                }
            }
            hudLayer.setPadding(l, 0, r, 0)
            insets
        }
        root.requestApplyInsets()
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent?): Boolean {
        if (keyCode == KeyEvent.KEYCODE_VOLUME_DOWN && prefs.volumeKeyFire) {
            if (event == null || event.repeatCount == 0) fire()
            return true
        }
        return super.onKeyDown(keyCode, event)
    }

    override fun onKeyUp(keyCode: Int, event: KeyEvent?): Boolean {
        if (keyCode == KeyEvent.KEYCODE_VOLUME_DOWN && prefs.volumeKeyFire) return true
        return super.onKeyUp(keyCode, event)
    }

    @Deprecated("Deprecated in Activity")
    @SuppressLint("GestureBackNavigation")
    override fun onBackPressed() {
        if (settingsPanel.isOpen) closeSettings() else super.onBackPressed()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) applyImmersive()
    }

    override fun onResume() {
        super.onResume()
        glView.onResume()
        applyImmersive()
    }

    override fun onPause() {
        effects.cancel()
        glView.onPause()
        super.onPause()
    }

    override fun onDestroy() {
        glView.runOnGl { Native.nativeShutdown() }
        sounds.release()
        super.onDestroy()
    }

    companion object {
        private const val REQ_CAMERA = 101
    }
}
