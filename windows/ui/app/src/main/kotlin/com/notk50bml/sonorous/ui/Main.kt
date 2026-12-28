package com.notk50bml.sonorous.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Window
import androidx.compose.ui.window.WindowRequestFocus
import androidx.compose.ui.window.WindowState
import androidx.compose.ui.window.application
import androidx.compose.ui.window.rememberWindowState
import kotlinx.coroutines.*
import java.io.File
import java.nio.file.*

/*
 * Sonorous Equaliser - Windows control UI (Compose Desktop)
 *
 * Writes config.txt (C:\ProgramData\SonorousEqualiser\config.txt by default).
 * The system-wide APO watches that file and applies changes live - no IPC,
 * no restart needed. Reads back from disk periodically so the UI stays in
 * sync if the config is edited by hand or by another instance.
 */

const val DEFAULT_CONFIG_PATH = "C:\\ProgramData\\SonorousEqualiser\\config.txt"

data class BandState(
    val id: Int,
    var enabled: Boolean = true,
    var freqHz: Double = 1000.0,
    var gainDb: Double = 0.0,
    var q: Double = 1.0
) {
    fun copy(enabled: Boolean = this.enabled, freqHz: Double = this.freqHz,
             gainDb: Double = this.gainDb, q: Double = this.q): BandState =
        BandState(id, enabled, freqHz, gainDb, q)
}

data class CompState(
    var enabled: Boolean = false,
    var thresholdDb: Double = -20.0,
    var ratio: Double = 4.0,
    var attackMs: Double = 5.0,
    var releaseMs: Double = 100.0,
    var makeupDb: Double = 0.0,
    var kneeDb: Double = 2.0
) {
    fun copy(enabled: Boolean = this.enabled, thresholdDb: Double = this.thresholdDb,
             ratio: Double = this.ratio, attackMs: Double = this.attackMs,
             releaseMs: Double = this.releaseMs, makeupDb: Double = this.makeupDb,
             kneeDb: Double = this.kneeDb): CompState =
        CompState(enabled, thresholdDb, ratio, attackMs, releaseMs, makeupDb, kneeDb)
}

data class AppConfig(
    var bypass: Boolean = false,
    var preampDb: Double = 0.0,
    var volumeDb: Double = 0.0,
    var limiter: Boolean = true,
    var bands: List<BandState> = emptyList(),
    var comp: CompState = CompState()
) {
    fun copy(bypass: Boolean = this.bypass, preampDb: Double = this.preampDb,
             volumeDb: Double = this.volumeDb, limiter: Boolean = this.limiter,
             bands: List<BandState> = this.bands, comp: CompState = this.comp): AppConfig =
        AppConfig(bypass, preampDb, volumeDb, limiter, bands, comp)
}

class ConfigStore(private val path: String) {
    private val file = File(path)

    // Compose state: reassigning `config` triggers recomposition.
    var config by mutableStateOf(AppConfig(bands = BandStateCompanion.defaultBands()))
        private set

    private val lock = Any()

    init {
        file.parentFile.mkdirs()
        reload()
    }

    fun reload() {
        val parsed = parse(File(path).readText())
        synchronized(lock) {
            config = parsed
        }
    }

    // Atomically transform + persist. Reassigning `config` triggers Compose recomposition.
    fun update(transform: (AppConfig) -> AppConfig) {
        val newConfig = transform(config.copy())
        synchronized(lock) {
            config = newConfig
        }
        persist()
    }

    fun updateBand(bandId: Int, transform: (BandState) -> BandState) {
        update { cfg ->
            val newBands = cfg.bands.map { b ->
                if (b.id == bandId) transform(b) else b
            }
            cfg.copy(bands = newBands)
        }
    }

    fun updateComp(transform: (CompState) -> CompState) {
        update { cfg -> cfg.copy(comp = transform(cfg.comp)) }
    }

    private fun persist() {
        val cfg = synchronized(lock) { config.copy() }
        val text = serialize(cfg)
        val tmp = File(path + ".tmp")
        tmp.writeText(text)
        tmp.moveToFile(File(path), replace = true)
    }

    fun paramsText(): String {
        val cfg = synchronized(lock) { config.copy() }
        return serialize(cfg)
    }

    // ----- serialization (same format the APO reads) -----

    private fun serialize(c: AppConfig): String =
        buildString {
            appendLine("# Sonorous Equaliser - APO configuration")
            appendLine("bypass: ${if (c.bypass) \"true\" else \"false\"}")
            appendLine("preamp: ${c.preampDb}")
            appendLine("volume: ${c.volumeDb}")
            appendLine("limiter: ${if (c.limiter) \"true\" else \"false\"}")
            appendLine()
            appendLine("# Compressor")
            appendLine("compressor: ${if (c.comp.enabled) \"true\" else \"false\"}")
            appendLine("threshold: ${c.comp.thresholdDb}")
            appendLine("ratio: ${c.comp.ratio}")
            appendLine("attack: ${c.comp.attackMs}ms")
            appendLine("release: ${c.comp.releaseMs}ms")
            appendLine("makeup: ${c.comp.makeupDb}")
            appendLine("knee: ${c.comp.kneeDb}")
            appendLine()
            appendLine("# EQ bands (parametric: freq hz|khz, gain dB, q<x>, on|off)")
            c.bands.forEach { b ->
                appendLine(
                    "band: ${"%.2f".format(b.freqHz)}khz ${if (b.gainDb >= 0) "+" else ""}" +
                    "${"%.2f".format(b.gainDb)}db q${"%.2f".format(b.q)} ${if (b.enabled) "on" else "off"}"
                )
            }
        }

    private fun parse(text: String): AppConfig {
        val c = AppConfig(bands = mutableListOf())
        text.lines().forEach { line ->
            val trimmed = line.trim()
            if (trimmed.isEmpty() || trimmed.startsWith("#")) return@forEach
            val colon = trimmed.indexOf(':')
            if (colon < 0) return@forEach
            val key = trimmed.substring(0, colon).trim().lowercase()
            val value = trimmed.substring(colon + 1).trim()
            when (key) {
                "bypass" -> c.bypass = value.lowercase() == "true"
                "preamp" -> c.preampDb = value.toDoubleOrNull() ?: 0.0
                "volume" -> c.volumeDb = value.toDoubleOrNull() ?: 0.0
                "limiter" -> c.limiter = value.lowercase() == "true"
                "compressor" -> c.comp.enabled = value.lowercase() == "true"
                "threshold" -> c.comp.thresholdDb = value.toDoubleOrNull() ?: -20.0
                "ratio" -> c.comp.ratio = value.toDoubleOrNull() ?: 4.0
                "attack" -> c.comp.attackMs = value.removeSuffix("ms").toDoubleOrNull() ?: 5.0
                "release" -> c.comp.releaseMs = value.removeSuffix("ms").toDoubleOrNull() ?: 100.0
                "makeup" -> c.comp.makeupDb = value.toDoubleOrNull() ?: 0.0
                "knee" -> c.comp.kneeDb = value.toDoubleOrNull() ?: 2.0
                "band" -> {
                    val tokens = value.split(",").map { it.trim() }.filter { it.isNotEmpty() }
                    var freq = 1000.0
                    var gain = 0.0
                    var q = 1.0
                    var on = true
                    tokens.forEach { t ->
                        val lt = t.lowercase()
                        when {
                            lt == "on" || lt == "true" || lt == "1" -> on = true
                            lt == "off" || lt == "false" || lt == "0" -> on = false
                            lt.startsWith("q") -> q = lt.removePrefix("q").toDoubleOrNull() ?: 1.0
                            lt.endsWith("khz") -> freq = lt.removeSuffix("khz").toDoubleOrNull() ?: 1000.0
                            lt.endsWith("hz") -> freq = lt.removeSuffix("hz").toDoubleOrNull() ?: 1000.0
                            else -> gain = lt.removeSuffix("db").toDoubleOrNull() ?: 0.0
                        }
                    }
                    c.bands.add(BandState(c.bands.size, on, freq, gain, q))
                }
            }
        }
        if (c.bands.isEmpty()) c.bands = BandStateCompanion.defaultBands()
        return c
    }

    companion object {
        private val defaultFreqs = listOf(31.0, 62.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0)
        fun defaultBands(): List<BandState> =
            defaultFreqs.mapIndexed { i, f -> BandState(i, true, f, 0.0, 1.0) }
    }
}

var configStore by lazy { ConfigStore(DEFAULT_CONFIG_PATH) }

// ---- helpers ----

private fun Double.dbText(): String = if (this >= 0) "+${"%.1f".format(this)}dB" else "${"%.1f".format(this)}dB"

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun SonorousWindow(store: ConfigStore) {
    val scope = rememberCoroutineScope()
    var selectedTab by remember { mutableIntStateOf(0) }

    // Reload from disk every 2 seconds so hand-edits to config.txt show up.
    LaunchedEffect(Unit) {
        while (true) {
            delay(2000)
            try { store.reload() } catch (_: Exception) {}
        }
    }

    Scaffold(
        bottomBar = {
            BottomNavigation {
                tabs.forEachIndexed { index, tab ->
                    BottomNavigationItem(
                        selected = selectedTab == index,
                        onClick = { selectedTab = index },
                        icon = { Icon(imageVector = tab.icon, contentDescription = tab.label) },
                        label = { Text(text = tab.label) }
                    )
                }
            }
        },
    ) { padding ->
        Column(modifier = Modifier.padding(padding).fillMaxSize()) {
            when (selectedTab) {
                0 -> EqualiserTab(store, scope)
                1 -> CompressorTab(store)
                2 -> SettingsTab(store)
            }
        }
    }
}

private data class NavTab(val label: String, val icon: ImageVector)

private val tabs = listOf(
    NavTab("Equaliser", Icons.Default.Equalizer),
    NavTab("Compressor", Icons.Default.Compress),
    NavTab("Settings", Icons.Default.Settings),
)

@Composable
fun EqualiserTab(store: ConfigStore, scope: CoroutineScope) {
    val cfg by store.config
    val bands = cfg.bands

    Column(
        modifier = Modifier
            .fillMaxSize()
            .padding(16.dp)
            .verticalScroll(rememberScrollState()),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Switch(
                checked = cfg.bypass,
                onCheckedChange = { checked ->
                    store.update { it.copy(bypass = checked) }
                },
                colors = SwitchDefaults.colors(
                    checkedTrackColor = Color(0xFF0F6FF0),
                    checkedThumbColor = Color(0xFF3D8BF8),
                ),
            )
            Spacer(modifier = Modifier.width(12.dp))
            Text(
                text = if (bypass) "Bypassed (flat)" : "Equaliser active",
                style = MaterialTheme.typography.titleMedium,
            )
        }

        Spacer(modifier = Modifier.height(20.dp))

        Text(
            text = "Parametric bands (gain and Q per band; writes to config.txt live):",
            style = MaterialTheme.typography.labelMedium,
            modifier = Modifier.padding(bottom = 8.dp),
        )

        LazyColumn(
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(vertical = 8.dp),
        ) {
            items(bands, key = { it.id }) { band ->
                BandRow(band.id, store, scope)
            }
        }

        Spacer(modifier = Modifier.height(24.dp))

        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Button(onClick = { scope.launch { store.reload() } }) {
                Text("Reload from disk")
            }
            Button(onClick = { scope.launch { /* reset handled by reload */ } }) {
                Text("Reset to flat")
            }
        }
    }
}

@Composable
fun BandRow(bandId: Int, store: ConfigStore, scope: CoroutineScope) {
    val band = store.config.bands.find { it.id == bandId } ?: BandState(bandId)

    Card(
        modifier = Modifier.fillMaxWidth().padding(bottom = 8.dp),
        elevation = 2.dp,
    ) {
        Column(modifier = Modifier.padding(12.dp)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Switch(
                    checked = band.enabled,
                    onCheckedChange = {
                        store.updateBand(bandId) { it.copy(enabled = it) }
                    },
                )
                Text(
                    text = if (band.freqHz >= 1000) "${"%.1f".format(band.freqHz / 1000)} kHz" else "${band.freqHz.toInt()} Hz",
                    style = MaterialTheme.typography.titleSmall,
                    modifier = Modifier.weight(1f),
                )
                Text(
                    text = band.gainDb.dbText(),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }

            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(top = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text("Freq", style = MaterialTheme.typography.labelSmall, modifier = Modifier.width(40.dp))
                Slider(
                    value = band.freqHz,
                    onValueChange = {
                        store.updateBand(bandId) { it.copy(freqHz = it) }
                    },
                    valueRange = 20.0..20000.0,
                    steps = 200,
                )
                Text("${band.freqHz.toInt()} Hz", style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(40.dp))
            }

            Row(
                modifier = Modifier.fillMaxWidth().padding(top = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text("Gain", style = MaterialTheme.typography.labelSmall, modifier = Modifier.width(40.dp))
                Slider(
                    value = band.gainDb,
                    onValueChange = {
                        store.updateBand(bandId) { it.copy(gainDb = it) }
                    },
                    valueRange = -24.0..24.0,
                )
                Text(band.gainDb.dbText(), style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(40.dp))
            }

            Row(
                modifier = Modifier.fillMaxWidth().padding(top = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text("Q", style = MaterialTheme.typography.labelSmall, modifier = Modifier.width(40.dp))
                Slider(
                    value = band.q,
                    onValueChange = {
                        store.updateBand(bandId) { it.copy(q = it) }
                    },
                    valueRange = 0.2..10.0,
                    steps = 100,
                )
                Text("%.2f".format(band.q), style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(40.dp))
            }
        }
    }
}

@Composable
fun CompressorTab(store: ConfigStore) {
    val cfg by store.config

    Column(
        modifier = Modifier
            .fillMaxSize()
            .padding(16.dp)
            .verticalScroll(rememberScrollState()),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Switch(
                checked = cfg.comp.enabled,
                onCheckedChange = {
                    store.updateComp { it.copy(enabled = it) }
                },
                colors = SwitchDefaults.colors(
                    checkedTrackColor = Color(0xFF0F6FF0),
                    checkedThumbColor = Color(0xFF3D8BF8),
                ),
            )
            Spacer(modifier = Modifier.width(12.dp))
            Text(
                text = if (cfg.comp.enabled) "Compressor active" : "Compressor bypassed",
                style = MaterialTheme.typography.titleMedium,
            )
        }

        Spacer(modifier = Modifier.height(24.dp))

        val comp = cfg.comp
        CompSlider("Threshold", comp.thresholdDb, -60.0..0.0, "{0} dBFS".format("%.1f".format(comp.thresholdDb))) {
            store.updateComp { it.copy(thresholdDb = it) }
        }
        CompSlider("Ratio", comp.ratio, 1.0..20.0, "{0}:1".format("%.1f".format(comp.ratio))) {
            store.updateComp { it.copy(ratio = it) }
        }
        CompSlider("Attack", comp.attackMs, 0.1..100.0, "{0} ms".format("%.1f".format(comp.attackMs))) {
            store.updateComp { it.copy(attackMs = it) }
        }
        CompSlider("Release", comp.releaseMs, 10.0..1000.0, "{0} ms".format("%.1f".format(comp.releaseMs))) {
            store.updateComp { it.copy(releaseMs = it) }
        }
        CompSlider("Makeup", comp.makeupDb, -24.0..24.0, comp.makeupDb.dbText()) {
            store.updateComp { it.copy(makeupDb = it) }
        }
        CompSlider("Knee", comp.kneeDb, 0.0..24.0, comp.kneeDb.dbText()) {
            store.updateComp { it.copy(kneeDb = it) }
        }
    }
}

@Composable
fun CompSlider(
    label: String,
    value: Double,
    range: DoubleRange,
    text: String,
    onChange: (Double) -> Unit,
) {
    Row(
        modifier = Modifier.fillMaxWidth().padding(bottom = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(text = label, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.width(70.dp))
        Slider(
            value = value,
            onValueChange = onChange,
            valueRange = range,
        )
        Text(text = text, style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(56.dp))
    }
}

@Composable
fun SettingsTab(store: ConfigStore) {
    val cfg by store.config
    val scope = rememberCoroutineScope()

    Column(
        modifier = Modifier
            .fillMaxSize()
            .padding(16.dp)
            .verticalScroll(rememberScrollState()),
    ) {
        Text(
            text = "Direct volume control",
            style = MaterialTheme.typography.titleMedium,
            modifier = Modifier.padding(bottom = 8.dp),
        )
        Text(
            text = "Volume is applied AFTER the EQ+compressor chain (DVC). With Direct volume mode, " +
                "keep the Windows endpoint volume at 100% and control loudness here so the EQ " +
                "always runs at full resolution.",
            style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(bottom = 16.dp),
        )

        VolumeRow("Preamp (before EQ)", cfg.preampDb, -24.0..24.0) {
            store.update { it.copy(preampDb = it) }
        }
        VolumeRow("Volume (DVC, after chain)", cfg.volumeDb, -60.0..24.0) {
            store.update { it.copy(volumeDb = it) }
        }

        Spacer(modifier = Modifier.height(24.dp))

        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Switch(
                checked = cfg.limiter,
                onCheckedChange = { store.update { it.copy(limiter = it) } },
                colors = SwitchDefaults.colors(
                    checkedTrackColor = Color(0xFF0F6FF0),
                    checkedThumbColor = Color(0xFF3D8BF8),
                ),
            )
            Spacer(modifier = Modifier.width(12.dp))
            Text(
                text = "Soft limiter (prevents clipping on EQ boosts)",
                style = MaterialTheme.typography.bodyMedium,
            )
        }

        Spacer(modifier = Modifier.height(24.dp))

        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Switch(
                checked = cfg.bypass,
                onCheckedChange = { store.update { it.copy(bypass = it) } },
            )
            Spacer(modifier = Modifier.width(12.dp))
            Text(text = "Master bypass (flat passthrough)", style = MaterialTheme.typography.bodyMedium)
        }

        Spacer(modifier = Modifier.height(24.dp))

        Text(
            text = "Installation",
            style = MaterialTheme.typography.titleMedium,
            modifier = Modifier.padding(bottom = 8.dp),
        )
        Text(
            text = "Config: ${DEFAULT_CONFIG_PATH}  (watched live by the APO - edits apply in ~1 s)",
            style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(bottom = 12.dp),
        )
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Button(onClick = { scope.launch { store.reload() } }) {
                Text("Reload config from disk")
            }
            Button(onClick = {
                try {
                    java.awt.Desktop.getDesktop().open(File(DEFAULT_CONFIG_PATH).parentFile)
                } catch (_: Exception) {}
            }) {
                Text("Open config folder")
            }
        }
    }
}

@Composable
fun VolumeRow(label: String, value: Double, range: DoubleRange, onChange: (Double) -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth().padding(bottom = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(text = label, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.width(150.dp))
        Slider(
            value = value,
            onValueChange = onChange,
            valueRange = range,
        )
        Text(text = "${if (value >= 0) "+" else ""}${"%.1f".format(value)} dB", style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(56.dp))
    }
}

fun main() = application {
    Window(
        title = "Sonorous Equaliser",
        state = rememberWindowState(width = 900, height = 700),
        onCloseRequest = ::exitApplication,
    ) {
        WindowRequestFocus
        SonorousWindow(configStore)
    }
}
