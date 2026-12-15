package com.gunsim.app.ui

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.ColorFilter
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.Rect
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.graphics.drawable.Drawable
import android.util.TypedValue
import kotlin.math.min

/** Shared colours, fonts and small drawing helpers for the HUD and the settings panel. */
object Theme {
    const val BG = 0xFF07090B.toInt()
    const val PANEL_TOP = 0xF2161A20.toInt()
    const val PANEL_BOTTOM = 0xF20C0E12.toInt()
    const val PANEL_SOLID = 0xFF12151A.toInt()
    const val STROKE = 0xFF2C323B.toInt()
    const val TEXT = 0xFFECEEF1.toInt()
    const val TEXT_DIM = 0xFF8C95A1.toInt()
    const val TEXT_FAINT = 0xFF5A626D.toInt()
    const val ACCENT = 0xFFFFB23E.toInt()
    const val ACCENT_HOT = 0xFFFF7A1A.toInt()
    const val OK = 0xFF6FD68E.toInt()
    const val WARN = 0xFFFF5A4D.toInt()
    const val BRASS = 0xFFE6B450.toInt()
    const val BRASS_DARK = 0xFF4A3A1C.toInt()
    const val LASER = 0xFF4CFF7A.toInt()

    val condensed: Typeface by lazy { Typeface.create("sans-serif-condensed", Typeface.NORMAL) }
    val condensedBold: Typeface by lazy { Typeface.create("sans-serif-condensed", Typeface.BOLD) }
    val mono: Typeface by lazy { Typeface.create("monospace", Typeface.NORMAL) }

    fun dp(context: Context, v: Float): Float =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, context.resources.displayMetrics)

    fun sp(context: Context, v: Float): Float =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, v, context.resources.displayMetrics)

    fun withAlpha(color: Int, alpha: Float): Int =
        Color.argb((Color.alpha(color) * alpha.coerceIn(0f, 1f)).toInt(), Color.red(color), Color.green(color), Color.blue(color))

    /** Mixes two ARGB colours. */
    fun mix(a: Int, b: Int, t: Float): Int {
        val u = t.coerceIn(0f, 1f)
        fun ch(x: Int, y: Int) = (x + (y - x) * u).toInt()
        return Color.argb(ch(Color.alpha(a), Color.alpha(b)), ch(Color.red(a), Color.red(b)), ch(Color.green(a), Color.green(b)), ch(Color.blue(a), Color.blue(b)))
    }
}

/**
 * Panel background with an optional chamfered (cut) top-left / bottom-right corner, a vertical
 * gradient fill and a hairline stroke.
 */
class PanelDrawable(
    private val fillTop: Int,
    private val fillBottom: Int,
    private val stroke: Int = 0,
    private val strokeWidth: Float = 0f,
    private val cut: Float = 0f,
    private val radius: Float = 0f
) : Drawable() {
    private val path = Path()
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        color = stroke
        strokeWidth = this@PanelDrawable.strokeWidth
    }

    override fun onBoundsChange(bounds: Rect) {
        val l = bounds.left.toFloat()
        val t = bounds.top.toFloat()
        val r = bounds.right.toFloat()
        val b = bounds.bottom.toFloat()
        path.reset()
        if (cut > 0f) {
            val c = min(cut, min(r - l, b - t) * 0.5f)
            path.moveTo(l + c, t)
            path.lineTo(r, t)
            path.lineTo(r, b - c)
            path.lineTo(r - c, b)
            path.lineTo(l, b)
            path.lineTo(l, t + c)
            path.close()
        } else {
            path.addRoundRect(RectF(l, t, r, b), radius, radius, Path.Direction.CW)
        }
        fill.shader = LinearGradient(0f, t, 0f, b, fillTop, fillBottom, Shader.TileMode.CLAMP)
    }

    override fun draw(canvas: Canvas) {
        canvas.drawPath(path, fill)
        if (strokeWidth > 0f && Color.alpha(stroke) > 0) {
            line.color = stroke
            canvas.drawPath(path, line)
        }
    }

    override fun setAlpha(alpha: Int) {
        fill.alpha = alpha
        line.alpha = alpha
    }

    override fun setColorFilter(colorFilter: ColorFilter?) {
        fill.colorFilter = colorFilter
    }

    @Deprecated("Deprecated in Drawable")
    override fun getOpacity(): Int = PixelFormat.TRANSLUCENT
}

/** Accent bar along the bottom edge of a tab, inset on both sides. */
class BottomBarDrawable(private val color: Int, private val height: Float, private val inset: Float) : Drawable() {
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)

    override fun draw(canvas: Canvas) {
        paint.color = color
        val b = bounds
        canvas.drawRect(b.left + inset, b.bottom - height, b.right - inset, b.bottom.toFloat(), paint)
    }

    override fun setAlpha(alpha: Int) {
        paint.alpha = alpha
    }

    override fun setColorFilter(colorFilter: ColorFilter?) {
        paint.colorFilter = colorFilter
    }

    @Deprecated("Deprecated in Drawable")
    override fun getOpacity(): Int = PixelFormat.TRANSLUCENT
}
