package com.notk50bml.sonorous.ui

import android.content.Intent
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import com.notk50bml.sonorous.engine.EqEngineHolder
import com.notk50bml.sonorous.service.SonorousService

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            SonorousScreen(
                onToggle = { startOrStopService(it) },
                engine = EqEngineHolder.engine
            )
        }
    }

    private fun startOrStopService(on: Boolean) {
        val intent = Intent(this, SonorousService::class.java)
        if (on) {
            if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.O) {
                startForegroundService(intent)
            } else {
                startService(intent)
            }
        } else {
            stopService(intent)
        }
    }
}
