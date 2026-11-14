package com.trailsense.remote

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Binder
import android.os.Build
import android.os.IBinder
import androidx.core.app.NotificationCompat
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch

/**
 * Owns the BLE connection independent of any Activity - this file is the
 * whole point of "stay connected even after leaving the app". Without it,
 * MainActivity owned [BleRemoteManager] directly and explicitly disconnected
 * in onStop(); Android also throttles/kills plain background work within
 * seconds regardless, so even removing that onStop() call alone would not
 * have been enough. A foreground service (with the persistent notification
 * Android requires for one) is the actual fix, not a workaround.
 *
 * Started AND bound: started so the connection outlives any single Activity
 * binding (a config change, or the user leaving and coming back, must not
 * tear it down); bound so MainActivity can reach the live [BleRemoteManager]
 * and observe its StateFlows while it is visible.
 */
class BleRemoteService : Service() {

    private val binder = LocalBinder()
    lateinit var bleManager: BleRemoteManager
        private set

    private val serviceScope = CoroutineScope(SupervisorJob() + Dispatchers.Main)

    inner class LocalBinder : Binder() {
        fun getService(): BleRemoteService = this@BleRemoteService
    }

    override fun onCreate() {
        super.onCreate()
        bleManager = BleRemoteManager(applicationContext)
        createNotificationChannel()
        startForegroundWithNotification(buildNotification("Non connesso"))

        serviceScope.launch {
            bleManager.connectionState.collect { state ->
                updateNotification(notificationTextFor(state))
            }
        }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        // START_STICKY: if the system kills this process under memory
        // pressure, it restarts the service (with a null Intent, nothing to
        // replay) - there is nothing worth replaying anyway, the entire
        // state that matters is the live GATT connection, and a fresh
        // BleRemoteManager reconnects from scratch regardless of how it was
        // started.
        return START_STICKY
    }

    override fun onBind(intent: Intent?): IBinder = binder

    override fun onDestroy() {
        bleManager.disconnect()
        super.onDestroy()
    }

    private fun startForegroundWithNotification(notification: Notification) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            // connectedDevice is the type this service actually is - a
            // continuous BLE peripheral connection, not general background
            // work. Declared to match AndroidManifest.xml's
            // android:foregroundServiceType on this same service; the two
            // must agree; see FOREGROUND_SERVICE_CONNECTED_DEVICE there.
            startForeground(
                NOTIFICATION_ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE
            )
        } else {
            // Foreground service types do not exist as a concept before
            // API 30 - the two-argument form is the correct one, not a
            // fallback missing a feature.
            startForeground(NOTIFICATION_ID, notification)
        }
    }

    private fun createNotificationChannel() {
        val channel = NotificationChannel(
            CHANNEL_ID, "Connessione TrailSense", NotificationManager.IMPORTANCE_LOW
        ).apply {
            description = "Stato della connessione Bluetooth con il dispositivo TrailSense"
            setShowBadge(false)
        }
        getSystemService(NotificationManager::class.java).createNotificationChannel(channel)
    }

    private fun buildNotification(text: String): Notification {
        val openApp = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
        )
        return NotificationCompat.Builder(this, CHANNEL_ID)
            .setContentTitle(getString(R.string.app_name))
            .setContentText(text)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentIntent(openApp)
            .setOngoing(true)
            .setPriority(NotificationCompat.PRIORITY_LOW)
            .build()
    }

    private fun updateNotification(text: String) {
        getSystemService(NotificationManager::class.java).notify(NOTIFICATION_ID, buildNotification(text))
    }

    private fun notificationTextFor(state: ConnectionState): String = when (state) {
        ConnectionState.CONNECTED    -> "Connesso al dispositivo"
        ConnectionState.CONNECTING   -> "Connessione in corso..."
        ConnectionState.SCANNING     -> "Ricerca del dispositivo..."
        ConnectionState.DISCONNECTED -> "Non connesso"
    }

    companion object {
        private const val CHANNEL_ID    = "trailsense_connection"
        private const val NOTIFICATION_ID = 1
    }
}
