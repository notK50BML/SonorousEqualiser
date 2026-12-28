package com.notk50bml.sonorous.engine

import android.content.Context
import android.media.AudioManager
import android.media.audiofx.Equalizer

/*
 * Rootless system-wide equaliser engine for Android (M4).
 *
 * Uses android.media.audiofx.Equalizer on audio session 0 (the global output mix),
 * so one instance shapes every app's audio where the device accepts session 0.
 * This is public API (since API 1) and needs no root, no Shizuku, no capture consent.
 *
 * Honest limits (see docs/ARCHITECTURE.md):
 *  - Session 0 is deprecated and phone-dependent -> session0Available reports the truth.
 *  - Volume controls the system music stream's coarse steps; true post-EQ digital
 *    volume (direct volume control for other apps' audio) needs capture mode (M6).
 */
class EqEngine(context: Context) {
    private val audioManager = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    private val equalizer: Equalizer?

    init {
        equalizer = try {
            // session 0 == global mixed output on devices that allow it
            Equalizer(0, 0)
        } catch (e: IllegalArgumentException) {
            null
        }
    }

    /** True when the device accepted session 0; every app's audio is shaped then. */
    val session0Available: Boolean get() = equalizer != null

    val bandCount: Int = equalizer?.numberOfBands?.toInt() ?: 0

    /** [0] = min millibel, [1] = max millibel. */
    val bandLevelRange: ShortArray? = equalizer?.bandLevelRange

    val bandMinMillibel: Short = bandLevelRange?.getOrNull(0) ?: (-1500).toShort()
    val bandMaxMillibel: Short = bandLevelRange?.getOrNull(1) ?: (1500).toShort()

    /** Bands above count are silently ignored. */
    fun setBandMillibels(band: Int, millibels: Short): Boolean {
        return equalizer?.let {
            val range = it.bandLevelRange
            val clamped = millibels.coerceIn(range.get(0), range.get(1))
            it.setBandLevel(band.toShort(), clamped)
            true
        } ?: false
    }

    fun getBandMillibels(band: Int): Short = equalizer?.getBandLevel(band.toShort()) ?: 0.toShort()

    fun centerFreqHz(band: Int): Int = equalizer?.getCenterFreq(band.toShort()) ?: 0

    fun setEnabled(enabled: Boolean): Boolean =
        equalizer?.let { it.enabled = enabled; true } ?: false

    val isEnabled: Boolean get() = equalizer?.enabled ?: false

    /*
     * Volume: nearest music-stream step for the requested percent.
     * Coarse system steps are all rootless Android gives us for other apps;
     * capture mode (M6) will insert real post-EQ digital gain.
     */
    fun setVolumePercent(percent: Int) {
        val max = audioManager.getStreamMaxVolume(AudioManager.STREAM_MUSIC).coerceAtLeast(1)
        val index = (percent.coerceIn(0, 100) * max / 100).coerceIn(0, max)
        audioManager.setStreamVolume(
            AudioManager.STREAM_MUSIC,
            index,
            AudioManager.FLAG_PLAY_SOUND or AudioManager.FLAG_SHOW_UI
        )
    }

    fun release() { equalizer?.release() }
}

/** Single engine instance shared by the UI activity and the foreground service (same process). */
object EqEngineHolder {
    var engine: EqEngine? = null
}
