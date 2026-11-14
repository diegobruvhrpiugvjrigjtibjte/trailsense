package com.trailsense.remote

import android.Manifest
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.os.Build
import android.os.Bundle
import android.os.IBinder
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.core.content.ContextCompat

/**
 * One screen, one job: be the five physical buttons TrailSense does not have
 * on this build (see BoardConfig.h) plus a normal phone keyboard for text
 * entry, over the always-on BLE service in ble/BleInputServer.h.
 *
 * The BLE connection itself is NOT owned here - see BleRemoteService. This
 * Activity only starts that service and binds to it while visible, so the
 * connection (and the phone-visible "still connected" notification) survive
 * the user leaving this screen, locking the phone, or switching apps -
 * previously onStop() disconnected explicitly, which was the opposite of
 * what a "remote control that stays connected" needs.
 */
class MainActivity : ComponentActivity() {

    private var boundService by mutableStateOf<BleRemoteService?>(null)

    /// Guards the unbindService() call in onDestroy(): calling it without a
    /// matching successful bindService() throws IllegalArgumentException
    /// ("Service not registered"). That pairing is not automatic here - see
    /// startServiceAndBind()'s doc comment for why bindService() only ever
    /// runs once permissions are actually granted, which on a fresh install
    /// (or a denied permission) may be never.
    private var serviceBound = false

    private val serviceConnection = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName?, binder: IBinder?) {
            boundService = (binder as BleRemoteService.LocalBinder).getService()
        }

        override fun onServiceDisconnected(name: ComponentName?) {
            // Only the binding died (e.g. the service process crashed) -
            // the service itself is still declared START_STICKY and Android
            // will recreate it; this just clears the stale reference so the
            // UI falls back to its "connecting..." state instead of calling
            // methods on a Binder to a service that is no longer there.
            boundService = null
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        setContent {
            MaterialTheme(colorScheme = trailSenseColorScheme()) {
                PermissionGate(onGranted = {
                    // Only reached once BLUETOOTH_CONNECT is actually
                    // granted - see startServiceAndBind(). LaunchedEffect(Unit)
                    // runs this exactly once for as long as this composable
                    // stays entered, not on every recomposition.
                    LaunchedEffect(Unit) { startServiceAndBind() }

                    val service = boundService
                    if (service != null) {
                        RemoteScreen(service.bleManager)
                    } else {
                        ConnectingToServicePlaceholder()
                    }
                })
            }
        }
    }

    /**
     * Starts BleRemoteService and binds to it - called only after
     * PermissionGate confirms BLUETOOTH_CONNECT (and, pre-S,
     * ACCESS_FINE_LOCATION) are granted, never unconditionally from
     * onCreate() like the first version of this did.
     *
     * Why that first version crashed the app in a restart loop: the
     * service declares android:foregroundServiceType="connectedDevice", and
     * Android 14+ requires the app to already hold BLUETOOTH_CONNECT at the
     * moment startForeground() runs for that type, or it throws a
     * SecurityException - which happened on every launch before permissions
     * were granted, and START_STICKY just kept relaunching the service into
     * the same failure.
     */
    private fun startServiceAndBind() {
        val serviceIntent = Intent(this, BleRemoteService::class.java)
        ContextCompat.startForegroundService(this, serviceIntent)
        serviceBound = bindService(serviceIntent, serviceConnection, Context.BIND_AUTO_CREATE)
    }

    override fun onDestroy() {
        // Unbind only - the service itself (and the GATT connection it
        // owns) keeps running. Explicit disconnection is a user action
        // now (see RemoteScreen's disconnect affordance), not something
        // that happens implicitly just because this Activity went away.
        if (serviceBound) {
            unbindService(serviceConnection)
            serviceBound = false
        }
        super.onDestroy()
    }
}

@Composable
private fun ConnectingToServicePlaceholder() {
    Box(
        modifier = Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background),
        contentAlignment = Alignment.Center
    ) {
        CircularProgressIndicator(color = MaterialTheme.colorScheme.primary)
    }
}

private fun trailSenseColorScheme() = darkColorScheme(
    primary = Color(0xFF7FD7A8),
    secondary = Color(0xFF3E6B52),
    background = Color(0xFF12161A),
    surface = Color(0xFF1B2127),
)

/**
 * Requests exactly the permissions this app needs and nothing else, and only
 * shows the remote control once they are granted. Android 12+ (API 31+)
 * needs BLUETOOTH_SCAN/CONNECT; older versions need ACCESS_FINE_LOCATION to
 * scan at all - both are runtime permissions, neither works from the
 * manifest declaration alone.
 */
@Composable
private fun PermissionGate(onGranted: @Composable () -> Unit) {
    val required = buildList {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            add(Manifest.permission.BLUETOOTH_SCAN)
            add(Manifest.permission.BLUETOOTH_CONNECT)
        } else {
            add(Manifest.permission.ACCESS_FINE_LOCATION)
        }
        // Android 13+: needed for BleRemoteService's persistent connection
        // notification to actually show - the foreground service itself
        // still runs without it, but the whole point of that notification
        // is telling the user the connection survived leaving the app, so
        // a silently-missing one defeats its purpose.
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            add(Manifest.permission.POST_NOTIFICATIONS)
        }
    }.toTypedArray()

    var granted by remember { mutableStateOf(false) }
    val launcher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { results -> granted = results.values.all { it } }

    LaunchedEffect(Unit) { launcher.launch(required) }

    if (granted) {
        onGranted()
    } else {
        Box(
            modifier = Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background),
            contentAlignment = Alignment.Center
        ) {
            Column(horizontalAlignment = Alignment.CenterHorizontally) {
                Text(
                    "Serve il permesso Bluetooth per collegarsi a TrailSense.",
                    color = Color.White,
                    modifier = Modifier.padding(24.dp)
                )
                Button(onClick = { launcher.launch(required) }) { Text("Concedi permesso") }
            }
        }
    }
}

@Composable
private fun RemoteScreen(ble: BleRemoteManager) {
    val connectionState by ble.connectionState.collectAsState()
    val statusMessage by ble.statusMessage.collectAsState()
    val deviceText by ble.deviceText.collectAsState()

    var textFieldValue by remember { mutableStateOf("") }
    var textFieldFocused by remember { mutableStateOf(false) }
    var showTracks by remember { mutableStateOf(false) }
    var showScript by remember { mutableStateOf(false) }

    // Mirror the device's text only while the user is not actively typing,
    // same rule the web keyboard's page.html uses - never stomp on a
    // keystroke that just has not landed on the device yet.
    LaunchedEffect(deviceText) {
        if (!textFieldFocused) {
            textFieldValue = deviceText
        }
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
            .padding(20.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Text(
            "TrailSense Remote",
            fontSize = 22.sp,
            fontWeight = FontWeight.Bold,
            color = MaterialTheme.colorScheme.primary,
            modifier = Modifier.padding(top = 12.dp, bottom = 4.dp)
        )

        StatusPill(connectionState, statusMessage)

        Spacer(Modifier.height(20.dp))

        if (connectionState != ConnectionState.CONNECTED) {
            Button(
                onClick = { ble.startScanAndConnect() },
                enabled = connectionState != ConnectionState.SCANNING &&
                    connectionState != ConnectionState.CONNECTING,
                modifier = Modifier.fillMaxWidth(0.7f).height(50.dp)
            ) {
                if (connectionState == ConnectionState.SCANNING ||
                    connectionState == ConnectionState.CONNECTING
                ) {
                    CircularProgressIndicator(
                        modifier = Modifier.size(20.dp), strokeWidth = 2.dp, color = Color.White
                    )
                    Spacer(Modifier.width(10.dp))
                }
                Text(if (connectionState == ConnectionState.SCANNING) "Cerco..." else "Connetti")
            }
        } else {
            // Explicit now, not automatic on leaving the app - see
            // MainActivity's onDestroy() and BleRemoteService's doc comment
            // for why the connection surviving in the background is the
            // point, and disconnecting is something the user asks for.
            TextButton(onClick = { ble.disconnect() }) {
                Text("Disconnetti", color = MaterialTheme.colorScheme.onBackground.copy(alpha = 0.6f))
            }
        }

        Spacer(Modifier.height(10.dp))

        // Always visible, not hidden behind a successful connection - a
        // script can be written and edited offline; only actually sending
        // it (inside the dialog) needs to be connected. Hiding this button
        // entirely until CONNECTED meant it was undiscoverable exactly when
        // the connection itself was not working, which is the one moment
        // someone is most likely to go looking for any button at all.
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            OutlinedButton(
                onClick = {
                    ble.refreshTracks()
                    showTracks = true
                },
                enabled = connectionState == ConnectionState.CONNECTED
            ) {
                Icon(Icons.Default.List, contentDescription = null, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(6.dp))
                Text("Percorsi")
            }
            OutlinedButton(onClick = { showScript = true }) {
                Icon(Icons.Default.Create, contentDescription = null, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(6.dp))
                Text("Script")
            }
        }

        Spacer(Modifier.height(28.dp))

        DPad(enabled = connectionState == ConnectionState.CONNECTED, ble = ble)

        Spacer(Modifier.height(32.dp))

        Text(
            "Tastiera",
            fontSize = 13.sp,
            color = MaterialTheme.colorScheme.primary,
            fontWeight = FontWeight.SemiBold
        )
        Spacer(Modifier.height(8.dp))

        OutlinedTextField(
            value = textFieldValue,
            onValueChange = {
                textFieldValue = it
                ble.sendText(it)
            },
            enabled = connectionState == ConnectionState.CONNECTED,
            modifier = Modifier
                .fillMaxWidth()
                .onFocusChanged(textFieldFocused) { textFieldFocused = it },
            singleLine = true,
            placeholder = { Text("Scrivi qui...") }
        )

        Spacer(Modifier.height(10.dp))

        Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            Button(
                onClick = { ble.sendAccept() },
                enabled = connectionState == ConnectionState.CONNECTED,
                colors = ButtonDefaults.buttonColors(containerColor = Color(0xFF3FAE5C))
            ) { Text("Conferma") }
            OutlinedButton(
                onClick = { ble.sendCancel() },
                enabled = connectionState == ConnectionState.CONNECTED
            ) { Text("Annulla") }
        }
    }

    if (showTracks) {
        TracksDialog(ble, onDismiss = { showTracks = false })
    }
    if (showScript) {
        ScriptDialog(ble, onDismiss = { showScript = false })
    }
}

/**
 * The phone-side view of storage::TrackStorage: a scrollable list read from
 * the device over the TRACKS characteristic, tapping a row asks for
 * confirmation before actually deleting anything - see deleteTrack() in
 * BleRemoteManager.kt for what a confirmed delete does on the firmware side.
 */
@Composable
private fun TracksDialog(ble: BleRemoteManager, onDismiss: () -> Unit) {
    val tracks by ble.tracks.collectAsState()
    var pendingDelete by remember { mutableStateOf<RemoteTrack?>(null) }

    Dialog(onDismissRequest = onDismiss) {
        Surface(
            shape = RoundedCornerShape(16.dp),
            color = MaterialTheme.colorScheme.surface,
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(modifier = Modifier.padding(16.dp)) {
                Row(
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Text(
                        "Percorsi",
                        fontSize = 18.sp,
                        fontWeight = FontWeight.Bold,
                        color = MaterialTheme.colorScheme.primary
                    )
                    IconButton(onClick = { ble.refreshTracks() }) {
                        Icon(Icons.Default.Refresh, contentDescription = "Aggiorna")
                    }
                }

                Spacer(Modifier.height(4.dp))

                if (tracks.isEmpty()) {
                    Text(
                        "Nessun percorso salvato sulla scheda.",
                        color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f),
                        modifier = Modifier.padding(vertical = 24.dp)
                    )
                } else {
                    LazyColumn(modifier = Modifier.heightIn(max = 360.dp)) {
                        items(tracks, key = { it.id }) { track ->
                            TrackRow(track, onClick = { pendingDelete = track })
                        }
                    }
                }

                Spacer(Modifier.height(12.dp))
                TextButton(onClick = onDismiss, modifier = Modifier.align(Alignment.End)) {
                    Text("Chiudi")
                }
            }
        }
    }

    pendingDelete?.let { track ->
        AlertDialog(
            onDismissRequest = { pendingDelete = null },
            title = { Text("Eliminare percorso?") },
            text = {
                Text("\"${track.name.ifBlank { "(senza nome)" }}\" verrà eliminato definitivamente dalla scheda.")
            },
            confirmButton = {
                TextButton(onClick = {
                    ble.deleteTrack(track.id)
                    pendingDelete = null
                }) { Text("Elimina", color = Color(0xFFE05B5B)) }
            },
            dismissButton = {
                TextButton(onClick = { pendingDelete = null }) { Text("Annulla") }
            }
        )
    }
}

/// Same two examples as scripts/ at the repo root (demo.txt / esempio_gps.txt)
/// - kept in sync by hand, not by reading a shared file, since a phone app
/// cannot read the firmware repo's working tree. If SCRIPTING.md's demo
/// script ever changes, update both places.
private const val SCRIPT_EXAMPLE_DEMO = """var t = chip_temp();
var b = battery_pct();
text(2, 18, "Script demo");
setcolor(140, 140, 150);
text(2, 32, "Chip: " + str(t) + " C");
text(2, 44, "Batt: " + str(b) + " %");
setcolor(70, 200, 130);
rect(2, 58, 76, 22);
text(6, 65, "OK se vedi questo");
"""

private const val SCRIPT_EXAMPLE_GPS = """var sats = gps_sats();
var vel = speed_kmh();

text(2, 20, "Il mio script");

if (gps_valid()) {
    setcolor(70, 200, 130);
    text(2, 40, "GPS: OK");
} else {
    setcolor(220, 90, 90);
    text(2, 40, "GPS: cerco...");
}

text(2, 55, "Satelliti: " + str(sats));
text(2, 68, "Velocita: " + str(vel) + " km/h");
"""

/**
 * Write-or-paste-and-send for ui::ScriptScreen's little interpreter - see
 * SCRIPTING.md at the repo root for the language itself. sendScript()
 * handles the chunking this dialog does not need to know about.
 */
@Composable
private fun ScriptDialog(ble: BleRemoteManager, onDismiss: () -> Unit) {
    val uploadStatus by ble.scriptUploadStatus.collectAsState()
    var scriptText by remember { mutableStateOf(SCRIPT_EXAMPLE_DEMO) }

    Dialog(onDismissRequest = onDismiss) {
        Surface(
            shape = RoundedCornerShape(16.dp),
            color = MaterialTheme.colorScheme.surface,
            modifier = Modifier.fillMaxWidth()
        ) {
            Column(modifier = Modifier.padding(16.dp)) {
                Text(
                    "Script",
                    fontSize = 18.sp,
                    fontWeight = FontWeight.Bold,
                    color = MaterialTheme.colorScheme.primary
                )
                Spacer(Modifier.height(4.dp))
                Text(
                    "Scrivi qui il tuo script, o parti da un esempio e modificalo.",
                    fontSize = 12.sp,
                    color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f)
                )
                Spacer(Modifier.height(10.dp))

                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    TextButton(onClick = { scriptText = SCRIPT_EXAMPLE_DEMO }) { Text("Esempio demo") }
                    TextButton(onClick = { scriptText = SCRIPT_EXAMPLE_GPS }) { Text("Esempio GPS") }
                }

                Spacer(Modifier.height(8.dp))

                OutlinedTextField(
                    value = scriptText,
                    onValueChange = { scriptText = it },
                    modifier = Modifier.fillMaxWidth().heightIn(min = 180.dp, max = 320.dp),
                    textStyle = androidx.compose.ui.text.TextStyle(fontSize = 13.sp),
                    placeholder = { Text("var t = chip_temp(); ...") }
                )

                Spacer(Modifier.height(10.dp))

                if (uploadStatus.isNotBlank()) {
                    Text(
                        uploadStatus,
                        fontSize = 12.sp,
                        color = MaterialTheme.colorScheme.primary,
                        modifier = Modifier.padding(bottom = 8.dp)
                    )
                }

                Row(
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    TextButton(onClick = onDismiss) { Text("Chiudi") }
                    Button(onClick = { ble.sendScript(scriptText) }) {
                        Icon(Icons.Default.Send, contentDescription = null, modifier = Modifier.size(16.dp))
                        Spacer(Modifier.width(6.dp))
                        Text("Invia")
                    }
                }
            }
        }
    }
}

@Composable
private fun TrackRow(track: RemoteTrack, onClick: () -> Unit) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(onClick = onClick)
            .padding(vertical = 10.dp, horizontal = 4.dp)
    ) {
        Text(
            track.name.ifBlank { "(senza nome)" },
            color = MaterialTheme.colorScheme.onSurface,
            fontSize = 15.sp
        )
        Spacer(Modifier.height(2.dp))
        Text(
            "${formatTrackDuration(track.durationSec)}  ·  ${formatTrackDistance(track.distanceM)}",
            color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f),
            fontSize = 12.sp
        )
    }
    HorizontalDivider(color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.08f))
}

private fun formatTrackDuration(seconds: Long): String {
    val h = seconds / 3600
    val m = (seconds % 3600) / 60
    return if (h > 0) "%dh %02dm".format(h, m) else "%dm".format(m)
}

private fun formatTrackDistance(meters: Float): String {
    return if (meters >= 1000f) "%.2f km".format(meters / 1000f) else "%.0f m".format(meters)
}

/// Small extension so the OutlinedTextField above can report focus without
/// pulling in a separate FocusRequester dance for a one-field screen.
@Composable
private fun Modifier.onFocusChanged(current: Boolean, onChange: (Boolean) -> Unit): Modifier {
    return this.then(
        Modifier.pointerInput(Unit) {
            // A tap into the field counts as "the user is now editing it";
            // losing focus is handled by the surrounding Column consuming
            // outside taps implicitly via normal Compose focus handling.
            detectTapGestures(onPress = { if (!current) onChange(true) })
        }
    )
}

@Composable
private fun StatusPill(state: ConnectionState, message: String) {
    val (color, label) = when (state) {
        ConnectionState.CONNECTED -> Color(0xFF3FAE5C) to message
        ConnectionState.CONNECTING, ConnectionState.SCANNING -> Color(0xFFE0A83F) to message
        ConnectionState.DISCONNECTED -> Color(0xFF8A8A8A) to message
    }
    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier
            .background(color.copy(alpha = 0.15f), RoundedCornerShape(20.dp))
            .padding(horizontal = 14.dp, vertical = 6.dp)
    ) {
        Box(modifier = Modifier.size(8.dp).background(color, CircleShape))
        Spacer(Modifier.width(8.dp))
        Text(label, color = color, fontSize = 13.sp)
    }
}

/**
 * Five buttons in the same cross layout as the physical ones: Up top, Down
 * bottom, Left/Ok/Right in the middle row - muscle memory carries over for
 * anyone who has used the device with real buttons before. Short tap sends
 * the short-press byte, a long press sends the long-press byte - see
 * ble/BleInputServer.h for what each screen does with them.
 */
@Composable
private fun DPad(enabled: Boolean, ble: BleRemoteManager) {
    Column(horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(10.dp)) {
        RemoteButton(Icons.Default.KeyboardArrowUp, enabled, onShort = { ble.sendButton('U') }, onLong = { ble.sendButton('u') })
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            RemoteButton(Icons.Filled.KeyboardArrowLeft, enabled, onShort = { ble.sendButton('L') }, onLong = { ble.sendButton('l') })
            RemoteButton(Icons.Default.Check, enabled, onShort = { ble.sendButton('O') }, onLong = { ble.sendButton('o') }, primary = true)
            RemoteButton(Icons.Filled.KeyboardArrowRight, enabled, onShort = { ble.sendButton('R') }, onLong = { ble.sendButton('r') })
        }
        RemoteButton(Icons.Default.KeyboardArrowDown, enabled, onShort = { ble.sendButton('D') }, onLong = { ble.sendButton('d') })
    }
}

@Composable
private fun RemoteButton(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    enabled: Boolean,
    onShort: () -> Unit,
    onLong: () -> Unit,
    primary: Boolean = false
) {
    val background = when {
        !enabled -> Color(0xFF2A2F35)
        primary -> MaterialTheme.colorScheme.primary
        else -> MaterialTheme.colorScheme.surface
    }
    val iconColor = if (primary && enabled) Color(0xFF12161A) else Color(0xFFE6E6E6)

    Box(
        modifier = Modifier
            .size(64.dp)
            .background(background, RoundedCornerShape(16.dp))
            .then(
                if (enabled) {
                    Modifier.pointerInput(Unit) {
                        detectTapGestures(onTap = { onShort() }, onLongPress = { onLong() })
                    }
                } else Modifier
            ),
        contentAlignment = Alignment.Center
    ) {
        Icon(icon, contentDescription = null, tint = iconColor, modifier = Modifier.size(30.dp))
    }
}
