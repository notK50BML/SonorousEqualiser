package com.notk50bml.sonorous.service

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.IBinder
import androidx.core.app.NotificationCompat
import com.notk50bml.sonorous.R
import com.notk50bml.sonorous.engine.EqEngine
import com.notk50bml.sonorous.engine.EqEngineHolder
import com.notk50bml.sonorous.ui.MainActivity

/*
 * Keeps the session-0 Equalizer alive while other apps play audio.
 * Started from MainActivity; runs as a foreground service so the system
 * doesn't kill the EQ behind the user's back.
 *
 * M4 limitation: targetSdk 33, so no API-34 special-use type mandate.
 * The EQ may be killed under heavy memory pressure until capture mode lands.
 */
class SonorousService : Service() {
    private lateinit var notificationManager: NotificationManager
    private val channelId = "sonorous_eq"
    private val notificationId = 1

    override fun onCreate() {
        super.onCreate()
        notificationManager = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        createChannel()
        EqEngineHolder.engine = EqEngine(applicationContext)

        val openIntent = Intent(this, MainActivity::class.java).apply {
            flags = Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP
        }
        val pendingIntent =
            PendingIntent.getActivity(this, 0, openIntent, PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)

        val notification = NotificationCompat.Builder(this, channelId)
            .setSmallIcon(android.R.drawable.ic_media_play)
            .setContentTitle(getString(R.string.app_name))
            .setContentText(if (EqEngineHolder.engine?.session0Available == true) {
                getString(R.string.session0_on)
            } else {
                getString(R.string.session0_off)
            })
            .setContentIntent(pendingIntent)
            .setOngoing(true)
            .build()

        startForeground(notificationId, notification)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        return START_STICKY
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onDestroy() {
        EqEngineHolder.engine?.release()
        EqEngineHolder.engine = null
        super.onDestroy()
    }

    private fun createChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            notificationManager.createNotificationChannel(
                NotificationChannel(
                    channelId,
                    getString(R.string.notification_channel),
                    NotificationManager.IMPORTANCE_LOW
                ).apply {
                    description = getString(R.string.notification_channel_description)
                }
            )
        }
    }
}
