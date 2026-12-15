package com.gunsim.app

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.pm.PackageManager
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraManager
import android.media.AudioAttributes
import android.media.SoundPool
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.util.Log
import android.view.View
import android.view.animation.DecelerateInterpolator
import java.io.File
import kotlin.random.Random

/** Plays the synthesised sound effects through a SoundPool. */
class SoundBank(private val context: Context, private val prefs: Prefs) {
    private val pool: SoundPool
    private val samples = HashMap<String, Int>()
    private val loaded = HashSet<Int>()
    private val rnd = Random(System.nanoTime())

    init {
        val attrs = AudioAttributes.Builder()
            .setUsage(AudioAttributes.USAGE_GAME)
            .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
            .build()
        pool = SoundPool.Builder().setMaxStreams(10).setAudioAttributes(attrs).build()
        pool.setOnLoadCompleteListener { _, sampleId, status ->
            if (status == 0) synchronized(loaded) { loaded.add(sampleId) }
        }
        val names = listOf(
            "fire1", "fire2", "fire3", "dry", "slide_back", "slide_fwd", "mag_out", "mag_in",
            "casing1", "casing2", "casing3", "casing_roll", "trigger"
        )
        for (n in names) load(n)
    }

    private fun load(name: String) {
        val path = "sounds/$name.wav"
        try {
            context.assets.openFd(path).use { fd ->
                samples[name] = pool.load(fd, 1)
                return
            }
        } catch (_: Exception) {
            // stored compressed: fall back to a private copy
        }
        try {
            val tmp = File(context.cacheDir, "$name.wav")
            if (!tmp.exists()) context.assets.open(path).use { input -> tmp.outputStream().use { input.copyTo(it) } }
            samples[name] = pool.load(tmp.absolutePath, 1)
        } catch (e: Exception) {
            Log.w("GunSim", "sound $name unavailable", e)
        }
    }

    fun play(id: Int, intensity: Float) {
        val name: String
        val group: Int
        when (id) {
            Native.SND_FIRE -> { name = "fire${1 + rnd.nextInt(3)}"; group = 0 }
            Native.SND_DRY -> { name = "dry"; group = 1 }
            Native.SND_SLIDE_BACK -> { name = "slide_back"; group = 1 }
            Native.SND_SLIDE_FWD -> { name = "slide_fwd"; group = 1 }
            Native.SND_MAG_OUT -> { name = "mag_out"; group = 1 }
            Native.SND_MAG_IN -> { name = "mag_in"; group = 1 }
            Native.SND_TRIGGER -> { name = "trigger"; group = 1 }
            Native.SND_CASING -> { name = "casing${1 + rnd.nextInt(3)}"; group = 2 }
            Native.SND_CASING_ROLL -> { name = "casing_roll"; group = 2 }
            else -> return
        }
        val sid = samples[name] ?: return
        if (!synchronized(loaded) { loaded.contains(sid) }) return
        val groupVol = when (group) {
            0 -> prefs.shotVolume
            1 -> prefs.mechVolume
            else -> prefs.casingVolume
        }
        val v = (prefs.masterVolume * groupVol * intensity).coerceIn(0f, 1f)
        if (v <= 0.001f) return
        val rate = 1f + (rnd.nextFloat() - 0.5f) * if (group == 0) 0.04f else 0.08f
        pool.play(sid, v, v, if (group == 0) 3 else 1, 0, rate)
    }

    fun release() {
        pool.release()
    }
}

/** Flashlight blink, vibration, brightness burst and the full-screen white flash. */
class Effects(private val activity: Activity, private val prefs: Prefs, private val whiteOverlay: View) {
    private val handler = Handler(Looper.getMainLooper())
    private val camera = activity.getSystemService(Context.CAMERA_SERVICE) as? CameraManager
    private var torchId: String? = null
    private var baseBrightness = -1f
    private val vibrator: Vibrator? = try {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            (activity.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager)?.defaultVibrator
        } else {
            @Suppress("DEPRECATION")
            activity.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
        }
    } catch (_: Exception) {
        null
    }

    private val torchOff = Runnable {
        try {
            torchId?.let { camera?.setTorchMode(it, false) }
        } catch (_: Exception) {
        }
    }
    private val restoreBrightness = Runnable { setBrightness(baseBrightness) }

    init {
        baseBrightness = activity.window.attributes.screenBrightness
        findTorchCamera()
    }

    private fun findTorchCamera() {
        torchId = null
        val cm = camera ?: return
        try {
            var fallback: String? = null
            for (id in cm.cameraIdList) {
                val ch = cm.getCameraCharacteristics(id)
                if (ch.get(CameraCharacteristics.FLASH_INFO_AVAILABLE) != true) continue
                if (ch.get(CameraCharacteristics.LENS_FACING) == CameraCharacteristics.LENS_FACING_BACK) {
                    torchId = id
                    return
                }
                if (fallback == null) fallback = id
            }
            torchId = fallback
        } catch (e: Exception) {
            Log.w("GunSim", "no torch camera", e)
        }
    }

    fun hasTorch(): Boolean = torchId != null

    fun cameraPermissionGranted(): Boolean =
        activity.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED

    fun canUseTorch(): Boolean = hasTorch() && cameraPermissionGranted()

    private fun blinkTorch() {
        val id = torchId ?: return
        if (!cameraPermissionGranted()) return
        try {
            camera?.setTorchMode(id, true)
            handler.removeCallbacks(torchOff)
            handler.postDelayed(torchOff, 110)
        } catch (e: Exception) {
            Log.w("GunSim", "torch failed", e)
            torchId = null
        }
    }

    fun vibrate(strength: Int) {
        val v = vibrator ?: return
        if (strength <= 0 || !v.hasVibrator()) return
        val amp = (strength * 255 / 100).coerceIn(1, 255)
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                v.vibrate(VibrationEffect.createWaveform(longArrayOf(0, 45, 30, 28), intArrayOf(0, amp, 0, amp * 6 / 10), -1))
            } else {
                @Suppress("DEPRECATION")
                v.vibrate(longArrayOf(0, 45, 30, 28), -1)
            }
        } catch (e: Exception) {
            Log.w("GunSim", "vibrate failed", e)
        }
    }

    private fun setBrightness(value: Float) {
        try {
            val lp = activity.window.attributes
            lp.screenBrightness = value
            activity.window.attributes = lp
        } catch (_: Exception) {
        }
    }

    /** Runs on the UI thread at the instant a round is fired. */
    fun onFire() {
        if (prefs.torch) blinkTorch()
        vibrate(prefs.vibration)
        if (prefs.flashBright) {
            handler.removeCallbacks(restoreBrightness)
            setBrightness(1.0f)
            handler.postDelayed(restoreBrightness, 320)
        }
        if (prefs.flashWhite) {
            whiteOverlay.animate().cancel()
            whiteOverlay.visibility = View.VISIBLE
            whiteOverlay.alpha = 1f
            whiteOverlay.animate().alpha(0f).setDuration(300).setInterpolator(DecelerateInterpolator())
                .withEndAction { whiteOverlay.visibility = View.GONE }.start()
        }
    }

    fun cancel() {
        handler.removeCallbacks(torchOff)
        handler.removeCallbacks(restoreBrightness)
        torchOff.run()
        setBrightness(baseBrightness)
        whiteOverlay.animate().cancel()
        whiteOverlay.visibility = View.GONE
    }
}
