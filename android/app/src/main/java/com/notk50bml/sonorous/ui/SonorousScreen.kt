package com.notk50bml.sonorous.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.grid.*
import androidx.compose.material3.*
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import com.notk50bml.sonorous.R
import com.notk50bml.sonorous.engine.EqEngine

private val SonorousDark = darkColorScheme(
    primary = Color(0xFF0F6FF0),
    primaryContainer = Color(0xFF3D8BF8),
    surface = Color(0xFF121212),
    surfaceVariant = Color(0xFF1E1E1E),
    onSurface = Color(0xFFE1E1E1),
    onSurfaceVariant = Color(0xFFC4C4C4),
)

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun SonorousScreen(onToggle: (Boolean) -> Unit, engine: EqEngine?) {
    MaterialTheme(
        colorScheme = SonorousDark,
        content = {
            Scaffold(
                topBar = {
                    TopAppBar(
                        title = { Text(text = stringResource(id = R.string.app_name)) },
                    )
                },
            ) { padding ->
                Column(modifier = Modifier.padding(padding).fillMaxSize()) {
                    val enabled by remember { mutableStateOf(engine?.isEnabled ?: false) }
                    val sessionOk = engine?.session0Available ?: false

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Switch(
                            checked = enabled,
                            onCheckedChange = { checked ->
                                engine?.setEnabled(checked)
                            },
                            colors = SwitchDefaults.colors(
                                checkedTrackColor = SonorousDark.primary,
                                checkedThumbColor = SonorousDark.primaryContainer,
                                uncheckedTrackColor = SonorousDark.onSurfaceVariant,
                            )
                        )
                        Spacer(modifier = Modifier.width(16.dp))
                        Text(
                            text = if (enabled) stringResource(id = R.string.eq_on)
                            else stringResource(id = R.string.eq_off),
                            style = MaterialTheme.typography.titleMedium,
                        )
                    }

                    Spacer(modifier = Modifier.height(12.dp))

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        val icon = if (sessionOk) "\u2713" else "\u2219"
                        Text(
                            text = "$icon  ${stringResource(id = R.string.session0)}",
                            style = MaterialTheme.typography.labelLarge,
                            color = if (sessionOk) Color(0xFF6DB54E) else Color(0xFFEF5350),
                        )
                        Spacer(modifier = Modifier.width(8.dp))
                        Text(
                            text = if (sessionOk) stringResource(id = R.string.session0_on)
                            else stringResource(id = R.string.session0_off),
                            style = MaterialTheme.typography.bodySmall,
                            color = SonorousDark.onSurfaceVariant,
                        )
                    }

                    if (!sessionOk) {
                        Text(
                            text = "This device does not accept session 0; only your own audio is shaped. " +
                                "Per-app and capture modes are planned (M5/M6).",
                            style = MaterialTheme.typography.bodySmall,
                            color = Color(0xFFEF5350),
                            modifier = Modifier.padding(horizontal = 16.dp),
                        )
                        Spacer(modifier = Modifier.height(8.dp))
                    }

                    val minDb = (engine?.bandMinMillibel?.toFloat() ?: -1500f) / 100f
                    val maxDb = (engine?.bandMaxMillibel?.toFloat() ?: 1500f) / 100f

                    Text(
                        text = "Equaliser bands (device range: ${engine?.bandMinMillibel ?: 0}..${engine?.bandMaxMillibel ?: 0} millibels)",
                        style = MaterialTheme.typography.labelLarge,
                        modifier = Modifier.padding(horizontal = 16.dp).padding(top = 16.dp),
                    )

                    LazyVerticalGrid(
                        columns = GridCells.Fixed(2),
                        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
                    ) {
                        items(engine?.bandCount ?: 0) { band: Int ->
                            val freq = engine?.centerFreqHz(band) ?: 0
                            val millibels = remember {
                                mutableFloatStateOf((engine?.getBandMillibels(band) ?: 0).toFloat() / 100f)
                            }

                            Column(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .padding(8.dp)
                                    .clickable { millibels.value = 0f },
                            ) {
                                Text(
                                    text = "${freq / 1000}kHz",
                                    style = MaterialTheme.typography.labelMedium,
                                    color = SonorousDark.onSurfaceVariant,
                                )
                                Slider(
                                    value = millibels.value,
                                    onValueChange = { value ->
                                        engine?.setBandMillibels(band, (value * 100).toInt().toShort())
                                        millibels.value = value
                                    },
                                    valueRange = minDb..maxDb,
                                    colors = SliderDefaults.colors(
                                        activeTrackColor = SonorousDark.primary,
                                        inactiveTrackColor = SonorousDark.surfaceVariant,
                                        thumbColor = SonorousDark.primary,
                                    ),
                                    enabled = enabled && sessionOk,
                                )
                                Text(
                                    text = "%.1f dB".format(millibels.value),
                                    style = MaterialTheme.typography.bodySmall,
                                    color = SonorousDark.onSurface,
                                )
                            }
                        }
                    }

                    Spacer(modifier = Modifier.height(24.dp))

                    Row(
                        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(
                            text = stringResource(id = R.string.volume),
                            style = MaterialTheme.typography.titleMedium,
                        )
                        Spacer(modifier = Modifier.width(16.dp))
                        var volume by remember { mutableFloatStateOf(50f) }
                        Slider(
                            value = volume,
                            onValueChange = { value ->
                                volume = value
                                engine?.setVolumePercent(Math.round(value))
                            },
                            valueRange = 0f..100f,
                            colors = SliderDefaults.colors(
                                activeTrackColor = SonorousDark.primary,
                                inactiveTrackColor = SonorousDark.surfaceVariant,
                                thumbColor = SonorousDark.primary,
                            ),
                            enabled = enabled && sessionOk,
                        )
                        Text(
                            text = "${Math.round(volume)}%",
                            style = MaterialTheme.typography.bodySmall,
                            modifier = Modifier.width(32.dp),
                        )
                    }

                    Spacer(modifier = Modifier.height(32.dp))

                    Text(
                        text = "Rootless system-wide EQ: session 0 (global mix) + fine volume steps. " +
                            "Capture-based direct volume mode coming in M6.",
                        style = MaterialTheme.typography.bodySmall,
                        color = SonorousDark.onSurfaceVariant,
                        modifier = Modifier.padding(horizontal = 16.dp),
                    )
                }
            }
        }
    )
}
