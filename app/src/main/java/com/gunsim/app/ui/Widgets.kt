package com.gunsim.app.ui

import android.animation.ValueAnimator
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RadialGradient
import android.graphics.RectF
import android.graphics.Shader
import android.view.MotionEvent
import android.view.View
import android.view.animation.DecelerateInterpolator
import com.gunsim.app.Native
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.min
import kotlin.math.sin

/** Heads-up display: ammunition counter, weapon state and the contextual hint line. */
class HudView(context: Context) : View(context) {
    private var rounds = 7
    private var chambered = true
    private var locked = false
    private var magIn = true
    private var needRack = false
    private var hint = Native.HINT_READY

    var muzzleLeft = false
        set(v) { field = v; invalidate() }
    var insetLeft = 0
        set(v) { field = v; invalidate() }
    var insetRight = 0
        set(v) { field = v; invalidate() }

    private var hintText = ""
    private var hintColor = Theme.TEXT
    private var hintStart = 0L
    private var lastDraw = 0L
    private val panel = PanelDrawable(Theme.PANEL_TOP, Theme.PANEL_BOTTOM, Theme.STROKE, Theme.dp(context, 1f), cut = Theme.dp(context, 14f))
    private val hintPanel = PanelDrawable(0xD8101318.toInt(), 0xD80A0C10.toInt(), Theme.STROKE, Theme.dp(context, 1f), radius = Theme.dp(context, 6f))
    private val pText = Paint(Paint.ANTI_ALIAS_FLAG)
    private val pFill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val pLine = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
    }
    private val pipPath = Path()
    private val barRect = RectF()

    init {
        setWillNotDraw(false)
        isClickable = false
        updateHint()
    }

    fun setState(rounds: Int, chambered: Boolean, locked: Boolean, magIn: Boolean, needRack: Boolean, hint: Int) {
        val changed = this.rounds != rounds || this.chambered != chambered || this.locked != locked ||
            this.magIn != magIn || this.needRack != needRack || this.hint != hint
        if (!changed) return
        val hintChanged = this.hint != hint
        this.rounds = rounds
        this.chambered = chambered
        this.locked = locked
        this.magIn = magIn
        this.needRack = needRack
        this.hint = hint
        if (hintChanged) {
            updateHint()
            hintStart = System.nanoTime()
        }
        invalidate()
    }

    private fun updateHint() {
        when (hint) {
            Native.HINT_RELOAD -> { hintText = "换弹中　把新弹匣拖到握把底部的弹匣口"; hintColor = Theme.ACCENT }
            Native.HINT_RACK -> { hintText = "拖动套筒向后再松开（或点击套筒）完成上膛"; hintColor = Theme.ACCENT }
            Native.HINT_EMPTY -> { hintText = "弹匣已空　点击弹匣自动换弹　拖动弹匣手动换弹"; hintColor = Theme.WARN }
            else -> { hintText = "点击扳机开枪 · 点击弹匣自动换弹 · 拖动弹匣手动换弹"; hintColor = Theme.TEXT }
        }
    }

    override fun onDraw(canvas: Canvas) {
        val d = Theme.dp(context, 1f)
        val now = System.nanoTime()
        val dt = if (lastDraw == 0L) 0f else ((now - lastDraw) * 1e-9f).coerceIn(0f, 0.1f)
        lastDraw = now
        drawAmmo(canvas, d)
        val animating = drawHint(canvas, d, ((now - hintStart) * 1e-9f).coerceIn(0f, 10f))
        if (animating && dt >= 0f) postInvalidateOnAnimation()
    }

    private fun drawAmmo(canvas: Canvas, d: Float) {
        val pw = 204f * d
        val ph = 86f * d
        val left = width - insetRight - 14f * d - pw
        val top = 12f * d
        canvas.save()
        canvas.translate(left, top)
        panel.setBounds(0, 0, pw.toInt(), ph.toInt())
        panel.draw(canvas)

        pText.typeface = Theme.condensedBold
        pText.textSize = Theme.sp(context, 10.5f)
        pText.color = Theme.TEXT_DIM
        pText.letterSpacing = 0.18f
        canvas.drawText("弹药 AMMO", 14f * d, 19f * d, pText)
        pText.letterSpacing = 0f

        pText.textSize = Theme.sp(context, 46f)
        pText.color = if (rounds == 0 && !chambered) Theme.WARN else Theme.TEXT
        val num = rounds.toString()
        canvas.drawText(num, 12f * d, 62f * d, pText)
        val nw = pText.measureText(num)
        pText.textSize = Theme.sp(context, 15f)
        pText.color = Theme.TEXT_FAINT
        canvas.drawText("/ 7", 12f * d + nw + 6f * d, 62f * d, pText)

        // cartridge pips: one for the chamber, seven for the magazine
        val pipW = 7f * d
        val pipH = 22f * d
        val gap = 4f * d
        var x = pw - 14f * d - (8 * pipW + 6 * gap + 6f * d)
        val y = 30f * d
        for (i in 0 until 8) {
            val present = if (i == 0) chambered else (magIn && i <= rounds)
            pipPath.reset()
            val r = pipW / 2f
            pipPath.moveTo(x, y + pipH)
            pipPath.lineTo(x, y + r + 3f * d)
            pipPath.quadTo(x, y + 2f * d, x + r, y)
            pipPath.quadTo(x + pipW, y + 2f * d, x + pipW, y + r + 3f * d)
            pipPath.lineTo(x + pipW, y + pipH)
            pipPath.close()
            if (present) {
                pFill.shader = null
                pFill.color = if (i == 0) Theme.ACCENT else Theme.BRASS
                canvas.drawPath(pipPath, pFill)
            } else {
                pLine.color = Theme.BRASS_DARK
                pLine.strokeWidth = 1.2f * d
                canvas.drawPath(pipPath, pLine)
            }
            x += pipW + gap + if (i == 0) 6f * d else 0f
        }

        val (status, color) = when {
            hint == Native.HINT_RELOAD -> "换弹中" to Theme.ACCENT
            locked && rounds == 0 -> "空仓挂机" to Theme.WARN
            needRack || locked -> "待上膛" to Theme.ACCENT
            chambered -> "已上膛 · 待击发" to Theme.OK
            else -> "击发中" to Theme.TEXT_DIM
        }
        pText.typeface = Theme.condensed
        pText.textSize = Theme.sp(context, 12f)
        pText.color = color
        canvas.drawText(status, 14f * d, 78f * d, pText)
        pFill.color = color
        canvas.drawCircle(pw - 18f * d, 74f * d, 3f * d, pFill)
        canvas.restore()
    }

    private fun drawHint(canvas: Canvas, d: Float, age: Float): Boolean {
        pText.typeface = Theme.condensed
        pText.textSize = Theme.sp(context, 13.5f)
        val tw = pText.measureText(hintText)
        val padH = 14f * d
        val h = 36f * d
        val w = tw + padH * 2 + 6f * d
        val left = if (muzzleLeft) width - insetRight - 16f * d - w else insetLeft + 16f * d
        val top = height - 16f * d - h
        val a = (age / 0.25f).coerceIn(0f, 1f)
        canvas.save()
        canvas.translate(left, top + (1f - a) * 6f * d)
        hintPanel.setBounds(0, 0, w.toInt(), h.toInt())
        hintPanel.alpha = (255 * a).toInt()
        hintPanel.draw(canvas)
        pFill.color = Theme.withAlpha(hintColor, a)
        barRect.set(0f, 0f, 3f * d, h)
        canvas.drawRoundRect(barRect, 1.5f * d, 1.5f * d, pFill)
        pText.color = Theme.withAlpha(Theme.TEXT, a)
        canvas.drawText(hintText, padH + 4f * d, h * 0.5f + Theme.sp(context, 4.6f), pText)
        canvas.restore()
        return a < 1f
    }
}

/** The on-screen trigger: fires on press. */
class TriggerButton(context: Context) : View(context) {
    var onFire: (() -> Unit)? = null
    private var down = false
    private var scale = 1f
    private var pulse = 0f
    private val pFill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val pLine = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
    }
    private val pText = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Theme.condensedBold
        textAlign = Paint.Align.CENTER
    }
    private var scaleAnim: ValueAnimator? = null
    private var pulseAnim: ValueAnimator? = null
    private var glow: RadialGradient? = null
    private var disc: RadialGradient? = null
    private var shaderR = -1f
    private var shaderPulse = -1f

    init {
        isClickable = true
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                down = true
                animateScale(0.92f)
                pulse = 1f
                pulseAnim?.cancel()
                pulseAnim = ValueAnimator.ofFloat(1f, 0f).apply {
                    duration = 320
                    interpolator = DecelerateInterpolator()
                    addUpdateListener { pulse = it.animatedValue as Float; invalidate() }
                    start()
                }
                onFire?.invoke()
                return true
            }
            MotionEvent.ACTION_UP -> {
                down = false
                animateScale(1f)
                performClick()
                return true
            }
            MotionEvent.ACTION_CANCEL -> {
                down = false
                animateScale(1f)
                return true
            }
        }
        return super.onTouchEvent(event)
    }

    override fun performClick(): Boolean = super.performClick()

    private fun animateScale(target: Float) {
        scaleAnim?.cancel()
        scaleAnim = ValueAnimator.ofFloat(scale, target).apply {
            duration = 90
            addUpdateListener { scale = it.animatedValue as Float; invalidate() }
            start()
        }
    }

    override fun onDraw(canvas: Canvas) {
        val d = Theme.dp(context, 1f)
        val cx = width / 2f
        val cy = height / 2f
        val r = (min(width, height) / 2f - 5f * d) * scale
        if (abs(r - shaderR) > 0.01f || abs(pulse - shaderPulse) > 0.02f) {
            // gradients only depend on the radius and the pulse, so they are rebuilt when one changes
            shaderR = r
            shaderPulse = pulse
            glow = RadialGradient(cx, cy, r * 1.22f, intArrayOf(
                Theme.withAlpha(Theme.ACCENT, 0.22f + 0.5f * pulse), Theme.withAlpha(Theme.ACCENT, 0.0f)
            ), floatArrayOf(0.72f, 1f), Shader.TileMode.CLAMP)
            disc = RadialGradient(cx - r * 0.25f, cy - r * 0.3f, r * 1.25f, intArrayOf(
                Theme.mix(0xFF3A414C.toInt(), Theme.ACCENT, pulse * 0.55f), Theme.mix(0xFF14171C.toInt(), Theme.ACCENT_HOT, pulse * 0.4f)
            ), null, Shader.TileMode.CLAMP)
        }
        // glow behind the button
        pFill.shader = glow
        canvas.drawCircle(cx, cy, r * 1.22f, pFill)
        // outer ring
        pLine.color = Theme.mix(Theme.ACCENT, 0xFFFFFFFF.toInt(), pulse * 0.7f)
        pLine.strokeWidth = 2.2f * d
        canvas.drawCircle(cx, cy, r, pLine)
        // inner disc
        pFill.shader = disc
        canvas.drawCircle(cx, cy, r * 0.80f, pFill)
        pLine.color = Theme.withAlpha(0xFFFFFFFF.toInt(), 0.10f)
        pLine.strokeWidth = 1f * d
        canvas.drawCircle(cx, cy, r * 0.80f, pLine)
        // reticle ticks
        pLine.color = Theme.withAlpha(Theme.ACCENT, 0.9f)
        pLine.strokeWidth = 2f * d
        for (i in 0 until 4) {
            val a = i * Math.PI / 2.0
            val c = cos(a).toFloat()
            val s = sin(a).toFloat()
            canvas.drawLine(cx + c * r * 0.56f, cy + s * r * 0.56f, cx + c * r * 0.72f, cy + s * r * 0.72f, pLine)
        }
        pFill.shader = null
        pFill.color = Theme.ACCENT
        canvas.drawCircle(cx, cy - r * 0.20f, 2.6f * d, pFill)
        pText.textSize = Theme.sp(context, 15f)
        pText.color = Theme.TEXT
        pText.letterSpacing = 0.25f
        canvas.drawText("扳机", cx, cy + r * 0.36f, pText)
        pText.letterSpacing = 0f
    }
}

/** Square icon button with a chamfered panel (settings gear, close, ...). */
class IconButton(context: Context, private val kind: Int) : View(context) {
    var onClick: (() -> Unit)? = null
    private var down = false
    private val bg = PanelDrawable(Theme.PANEL_TOP, Theme.PANEL_BOTTOM, Theme.STROKE, Theme.dp(context, 1f), cut = Theme.dp(context, 10f))
    private val bgDown = PanelDrawable(0xF02A2F38.toInt(), 0xF01A1D23.toInt(), Theme.ACCENT, Theme.dp(context, 1.5f), cut = Theme.dp(context, 10f))
    private val pLine = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
    }
    private val pFill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val tooth = RectF()

    companion object {
        const val GEAR = 0
        const val CLOSE = 1
    }

    init {
        isClickable = true
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> { down = true; invalidate(); return true }
            MotionEvent.ACTION_UP -> {
                down = false
                invalidate()
                if (event.x >= 0 && event.y >= 0 && event.x <= width && event.y <= height) {
                    performClick()
                    onClick?.invoke()
                }
                return true
            }
            MotionEvent.ACTION_CANCEL -> { down = false; invalidate(); return true }
        }
        return super.onTouchEvent(event)
    }

    override fun performClick(): Boolean = super.performClick()

    override fun onDraw(canvas: Canvas) {
        val d = Theme.dp(context, 1f)
        val b = (if (down) bgDown else bg)
        b.setBounds(0, 0, width, height)
        b.draw(canvas)
        val cx = width / 2f
        val cy = height / 2f
        val s = min(width, height) * 0.5f
        pLine.color = if (down) Theme.ACCENT else Theme.TEXT
        pLine.strokeWidth = 2f * d
        if (kind == GEAR) {
            val r = s * 0.42f
            canvas.drawCircle(cx, cy, r, pLine)
            canvas.drawCircle(cx, cy, r * 0.32f, pLine)
            pFill.color = pLine.color
            tooth.set(cx - 1.9f * d, cy - r - 3.6f * d, cx + 1.9f * d, cy - r + 1f * d)
            for (i in 0 until 8) {
                canvas.save()
                canvas.rotate(i * 45f, cx, cy)
                canvas.drawRoundRect(tooth, d, d, pFill)
                canvas.restore()
            }
        } else {
            val k = s * 0.36f
            canvas.drawLine(cx - k, cy - k, cx + k, cy + k, pLine)
            canvas.drawLine(cx + k, cy - k, cx - k, cy + k, pLine)
        }
    }
}

/** Small pill button with a status dot (laser on/off). */
class PillButton(context: Context) : View(context) {
    var onClick: (() -> Unit)? = null
    var label = ""
        set(v) { field = v; invalidate() }
    var active = false
        set(v) { field = v; invalidate() }
    var dotColor = Theme.LASER
    private var down = false
    private val pFill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val pText = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Theme.condensedBold }
    private val rect = RectF()

    init {
        isClickable = true
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> { down = true; invalidate(); return true }
            MotionEvent.ACTION_UP -> {
                down = false
                invalidate()
                if (abs(event.x - width / 2f) <= width / 2f && abs(event.y - height / 2f) <= height / 2f) {
                    performClick()
                    onClick?.invoke()
                }
                return true
            }
            MotionEvent.ACTION_CANCEL -> { down = false; invalidate(); return true }
        }
        return super.onTouchEvent(event)
    }

    override fun performClick(): Boolean = super.performClick()

    override fun onDraw(canvas: Canvas) {
        val d = Theme.dp(context, 1f)
        val r = height / 2f
        pFill.color = when {
            down -> 0xF02A2F38.toInt()
            active -> 0xE6161A20.toInt()
            else -> 0xC0101318.toInt()
        }
        rect.set(0f, 0f, width.toFloat(), height.toFloat())
        canvas.drawRoundRect(rect, r, r, pFill)
        pFill.color = if (active) Theme.withAlpha(dotColor, 0.9f) else Theme.STROKE
        pFill.style = Paint.Style.STROKE
        pFill.strokeWidth = d
        rect.set(0.5f * d, 0.5f * d, width - 0.5f * d, height - 0.5f * d)
        canvas.drawRoundRect(rect, r, r, pFill)
        pFill.style = Paint.Style.FILL
        pFill.color = if (active) dotColor else Theme.TEXT_FAINT
        canvas.drawCircle(14f * d, r, 4f * d, pFill)
        pText.textSize = Theme.sp(context, 13f)
        pText.color = if (active) Theme.TEXT else Theme.TEXT_DIM
        canvas.drawText(label, 24f * d, r + Theme.sp(context, 4.6f), pText)
    }
}
