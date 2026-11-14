package com.trailsense.remote

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import java.util.UUID
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow

/**
 * Mirrors ble/BleInputServer.h on the firmware side, one to one: same
 * service and characteristic UUIDs, same single-byte button protocol, same
 * "text characteristic is the whole buffer, nothing else" simplicity. If the
 * firmware's protocol ever changes, this is the other half that must change
 * with it - the two are not discovered at runtime, they are just agreed by
 * both source files.
 */
enum class ConnectionState { DISCONNECTED, SCANNING, CONNECTING, CONNECTED }

/// One line of the TRACKS characteristic's read value - see the matching
/// tab-separated format documented in ble/BleInputServer.h.
data class RemoteTrack(val id: Long, val name: String, val durationSec: Long, val distanceM: Float)

private val SERVICE_UUID: UUID = UUID.fromString("c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0001")
private val CONTROL_UUID: UUID = UUID.fromString("c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0002")
private val TEXT_UUID: UUID = UUID.fromString("c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0003")
private val TRACKS_UUID: UUID = UUID.fromString("c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0004")
private val SCRIPT_UUID: UUID = UUID.fromString("c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0005")
private val CCCD_UUID: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")

/// Requested right after connecting - see BleRemoteManager's onMtuChanged
/// and sendScript(). 517 is the practical ceiling this firmware's BLE
/// stack (ESP32 BLE Arduino / Bluedroid) supports; the phone or the
/// peripheral may still negotiate down from it, which is exactly why the
/// actual value used for chunking is read back from onMtuChanged, not
/// assumed to be this.
private const val REQUESTED_MTU = 517

private const val DEVICE_NAME = "TrailSense"
private const val TAG = "BleRemote"

@SuppressLint("MissingPermission")
// Every call in this class runs only after MainActivity has confirmed the
// runtime Bluetooth permissions - see PermissionGate in MainActivity.kt.
// The lint check has no way to see that, hence the blanket suppression.
class BleRemoteManager(private val context: Context) {

    private val bluetoothManager =
        context.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager
    private val adapter: BluetoothAdapter? = bluetoothManager.adapter
    private val mainHandler = Handler(Looper.getMainLooper())

    private var gatt: BluetoothGatt? = null
    private var controlCharacteristic: BluetoothGattCharacteristic? = null
    private var textCharacteristic: BluetoothGattCharacteristic? = null
    private var tracksCharacteristic: BluetoothGattCharacteristic? = null
    private var scriptCharacteristic: BluetoothGattCharacteristic? = null
    private var retriedDiscovery = false

    /// ATT MTU actually in effect - starts at the unnegotiated BLE default
    /// (23) until onMtuChanged reports whatever requestMtu(REQUESTED_MTU)
    /// actually got. sendScript()'s chunk size is computed from this, never
    /// from REQUESTED_MTU directly - see that constant's comment.
    private var negotiatedMtu = 23

    private val scriptChunkQueue = ArrayDeque<ByteArray>()
    private var scriptUploadInProgress = false
    private var scriptChunksTotal = 0

    private val _scriptUploadStatus = MutableStateFlow("")
    /// Human-readable progress/result of the last sendScript() call - there
    /// is no ack from the firmware itself (SCRIPT is write-only, see
    /// SCRIPTING.md "Loading a script over BLE"), so "sent" here only means
    /// the BLE write completed, not that the device accepted the script as
    /// valid - the device's own Script screen is still the place to see a
    /// parse error.
    val scriptUploadStatus: StateFlow<String> = _scriptUploadStatus.asStateFlow()

    private val _connectionState = MutableStateFlow(ConnectionState.DISCONNECTED)
    val connectionState: StateFlow<ConnectionState> = _connectionState.asStateFlow()

    /// Last text notified by the device - what a physical edit or a fresh
    /// keyboard request currently holds, mirrored here so the on-screen
    /// field can be updated without the user having typed it themselves.
    private val _deviceText = MutableStateFlow("")
    val deviceText: StateFlow<String> = _deviceText.asStateFlow()

    private val _statusMessage = MutableStateFlow("Non connesso")
    val statusMessage: StateFlow<String> = _statusMessage.asStateFlow()

    /// Most recent list returned by the TRACKS characteristic. There is no
    /// notify for this one (see ble/BleInputServer.h - the payload is too
    /// long to fit a notify packet), so this only changes after an explicit
    /// refreshTracks() call, not on its own.
    private val _tracks = MutableStateFlow<List<RemoteTrack>>(emptyList())
    val tracks: StateFlow<List<RemoteTrack>> = _tracks.asStateFlow()

    fun isBluetoothAvailable(): Boolean = adapter != null
    fun isBluetoothEnabled(): Boolean = adapter?.isEnabled == true

    fun startScanAndConnect() {
        val bleAdapter = adapter
        if (bleAdapter == null || !bleAdapter.isEnabled) {
            _statusMessage.value = "Bluetooth spento sul telefono"
            return
        }
        val scanner = bleAdapter.bluetoothLeScanner
        if (scanner == null) {
            _statusMessage.value = "Scanner BLE non disponibile"
            return
        }

        _connectionState.value = ConnectionState.SCANNING
        _statusMessage.value = "Cerco \"$DEVICE_NAME\"..."

        val settings = ScanSettings.Builder()
            .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY)
            .build()

        scanner.startScan(null, settings, scanCallback)

        // Give up after 15 s rather than draining the battery scanning forever
        // for a device that is not currently powered on or in range.
        mainHandler.postDelayed({
            if (_connectionState.value == ConnectionState.SCANNING) {
                scanner.stopScan(scanCallback)
                _connectionState.value = ConnectionState.DISCONNECTED
                _statusMessage.value = "Non trovato. La scheda è accesa e vicina?"
            }
        }, 15_000)
    }

    private val scanCallback = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            // scanRecord.deviceName is parsed fresh from this packet's own
            // advertising data; device.name can lag behind or stay null for
            // a device the phone has never seen before, since it is backed
            // by the OS's Bluetooth device cache rather than the live scan.
            val name = result.scanRecord?.deviceName ?: result.device.name ?: return
            if (name != DEVICE_NAME) {
                return
            }
            adapter?.bluetoothLeScanner?.stopScan(this)
            // Well-documented Android BLE gotcha: calling connectGatt() in the
            // same instant as stopScan(), especially from the scan callback's
            // own binder thread, makes many phones fail the connection with
            // GATT_ERROR (133) almost immediately - exactly "connects for a
            // second then drops". A short pause on the main thread avoids it.
            mainHandler.postDelayed({ connectTo(result.device) }, 400)
        }

        override fun onScanFailed(errorCode: Int) {
            Log.w(TAG, "scan failed: $errorCode")
            _connectionState.value = ConnectionState.DISCONNECTED
            _statusMessage.value = "Scansione fallita (codice $errorCode)"
        }
    }

    /// BluetoothGatt.refresh() is real and shipped, just left out of the
    /// public SDK - every BLE debugging tool (nRF Connect included) calls it
    /// the same way, via reflection. A failure here just means this Android
    /// build's internals do not expose it; discoverServices() still runs
    /// right after, so the worst case is falling back to whatever was cached.
    private fun refreshDeviceCache(g: BluetoothGatt): Boolean {
        return try {
            val method = g.javaClass.getMethod("refresh")
            method.invoke(g) as? Boolean ?: false
        } catch (e: Exception) {
            Log.w(TAG, "gatt.refresh() unavailable: $e")
            false
        }
    }

    private fun connectTo(device: BluetoothDevice) {
        retriedDiscovery = false
        _connectionState.value = ConnectionState.CONNECTING
        _statusMessage.value = "Connessione a ${device.name}..."
        gatt = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            device.connectGatt(context, false, gattCallback, BluetoothDevice.TRANSPORT_LE)
        } else {
            device.connectGatt(context, false, gattCallback)
        }
    }

    private val gattCallback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            Log.i(TAG, "onConnectionStateChange status=$status newState=$newState")
            if (newState == BluetoothProfile.STATE_CONNECTED) {
                _statusMessage.value = "Connesso, cerco i servizi..."
                // Android caches a device's GATT service table by address
                // across connections. Across this many reflashes of the
                // firmware's service definition, a stale empty/partial cache
                // for this exact address is a likely reason the service
                // "isn't there" even though the peripheral is definitely
                // offering it now. refresh() (undocumented but standard
                // practice for BLE tooling) forces the next discoverServices()
                // to ask the device instead of trusting the cache.
                refreshDeviceCache(g)
                // Requested before discoverServices() rather than after: on
                // some stacks a write already in flight when the MTU
                // changes gets split unpredictably, easiest just to settle
                // the MTU first. onMtuChanged (not this call) is what
                // actually updates negotiatedMtu - this only asks.
                g.requestMtu(REQUESTED_MTU)
                g.discoverServices()
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                _connectionState.value = ConnectionState.DISCONNECTED
                // status 0 (GATT_SUCCESS) is a clean, requested disconnect;
                // anything else is the phone-side radio/stack giving up, most
                // often 133 (GATT_ERROR, an Android catch-all) or 8
                // (connection timeout) - shown here since logcat is not
                // something the person running this app can be expected to
                // read themselves.
                _statusMessage.value =
                    if (status == 0) "Disconnesso" else "Disconnesso (errore radio $status)"
                controlCharacteristic = null
                textCharacteristic = null
                tracksCharacteristic = null
                scriptCharacteristic = null
                negotiatedMtu = 23
                scriptChunkQueue.clear()
                scriptUploadInProgress = false
                // A stale list with working-looking delete buttons for a
                // device that is no longer there would be actively
                // misleading, unlike deviceText which just goes idle.
                _tracks.value = emptyList()
                g.close()
                if (gatt === g) {
                    gatt = null
                }
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, mtu: Int, status: Int) {
            if (status == BluetoothGatt.GATT_SUCCESS) {
                negotiatedMtu = mtu
                Log.i(TAG, "MTU negotiated: $mtu")
            }
            // A failed negotiation is not fatal - negotiatedMtu just stays
            // at the default 23, which still works, only in more/smaller
            // chunks for sendScript().
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            Log.i(TAG, "onServicesDiscovered status=$status, services=${g.services.map { it.uuid }}")
            val service = g.getService(SERVICE_UUID)
            if (service == null) {
                if (!retriedDiscovery) {
                    // The very first discoverServices() right after connecting
                    // can occasionally run before the peripheral has finished
                    // exposing its service table - a second pass a moment
                    // later almost always sees it. Only one retry: a service
                    // that is genuinely absent should not loop forever.
                    retriedDiscovery = true
                    _statusMessage.value = "Servizio non ancora pronto, ritento..."
                    mainHandler.postDelayed({ g.discoverServices() }, 600)
                    return
                }
                _statusMessage.value = "Servizio TrailSense non trovato su questo dispositivo"
                g.disconnect()
                return
            }
            retriedDiscovery = false
            controlCharacteristic = service.getCharacteristic(CONTROL_UUID)
            textCharacteristic = service.getCharacteristic(TEXT_UUID)
            tracksCharacteristic = service.getCharacteristic(TRACKS_UUID)
            scriptCharacteristic = service.getCharacteristic(SCRIPT_UUID)

            textCharacteristic?.let { characteristic ->
                g.setCharacteristicNotification(characteristic, true)
                val descriptor = characteristic.getDescriptor(CCCD_UUID)
                if (descriptor != null) {
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                        g.writeDescriptor(
                            descriptor, BluetoothGattDescriptorCompatValue.ENABLE_NOTIFICATION
                        )
                    } else {
                        @Suppress("DEPRECATION")
                        descriptor.value = BluetoothGattDescriptorCompatValue.ENABLE_NOTIFICATION
                        @Suppress("DEPRECATION")
                        g.writeDescriptor(descriptor)
                    }
                }
            }

            _connectionState.value = ConnectionState.CONNECTED
            _statusMessage.value = "Connesso a $DEVICE_NAME"

            // Fetch the track list right away so it is already there the
            // first time the user opens the Percorsi dialog, instead of
            // starting from an empty list every connection.
            tracksCharacteristic?.let { g.readCharacteristic(it) }
        }

        override fun onCharacteristicRead(
            g: BluetoothGatt,
            characteristic: BluetoothGattCharacteristic,
            value: ByteArray,
            status: Int
        ) {
            if (characteristic.uuid == TRACKS_UUID && status == BluetoothGatt.GATT_SUCCESS) {
                _tracks.value = parseTracks(String(value, Charsets.UTF_8))
            }
        }

        @Suppress("DEPRECATION")
        override fun onCharacteristicRead(
            g: BluetoothGatt,
            characteristic: BluetoothGattCharacteristic,
            status: Int
        ) {
            // Pre-Tiramisu path; the ByteArray overload above is used from API 33.
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU &&
                characteristic.uuid == TRACKS_UUID && status == BluetoothGatt.GATT_SUCCESS
            ) {
                characteristic.value?.let { _tracks.value = parseTracks(String(it, Charsets.UTF_8)) }
            }
        }

        override fun onCharacteristicWrite(
            g: BluetoothGatt,
            characteristic: BluetoothGattCharacteristic,
            status: Int
        ) {
            when (characteristic.uuid) {
                TRACKS_UUID -> {
                    // A delete command just landed on the device - re-read so
                    // the list on screen reflects what storage actually has
                    // now, rather than the phone optimistically removing the
                    // row itself and risking drifting out of sync on a
                    // failed write.
                    g.readCharacteristic(characteristic)
                }
                SCRIPT_UUID -> {
                    // Chunks MUST be sent one at a time, each only after the
                    // previous write's completion callback - firing several
                    // gatt.writeCharacteristic() calls back to back is a
                    // well-known way to silently lose all but the first on
                    // Android's BLE stack, which only tracks one outstanding
                    // GATT operation. This callback is that serialisation
                    // point - see sendNextScriptChunk().
                    if (status == BluetoothGatt.GATT_SUCCESS) {
                        sendNextScriptChunk()
                    } else {
                        scriptUploadInProgress = false
                        scriptChunkQueue.clear()
                        _scriptUploadStatus.value = "Invio fallito (errore radio $status)"
                    }
                }
            }
        }

        override fun onCharacteristicChanged(
            g: BluetoothGatt,
            characteristic: BluetoothGattCharacteristic,
            value: ByteArray
        ) {
            if (characteristic.uuid == TEXT_UUID) {
                _deviceText.value = String(value, Charsets.UTF_8)
            }
        }

        @Suppress("DEPRECATION")
        override fun onCharacteristicChanged(
            g: BluetoothGatt,
            characteristic: BluetoothGattCharacteristic
        ) {
            // Pre-Tiramisu path; the ByteArray overload above is used from API 33.
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU &&
                characteristic.uuid == TEXT_UUID
            ) {
                characteristic.value?.let { _deviceText.value = String(it, Charsets.UTF_8) }
            }
        }
    }

    fun disconnect() {
        gatt?.disconnect()
    }

    /// One byte, see ble/BleInputServer.h for the full table.
    fun sendButton(code: Char) {
        writeControl(byteArrayOf(code.code.toByte()))
    }

    fun sendAccept() = writeControl(byteArrayOf('A'.code.toByte()))
    fun sendCancel() = writeControl(byteArrayOf('C'.code.toByte()))

    fun sendText(text: String) {
        val characteristic = textCharacteristic ?: return
        val bytes = text.toByteArray(Charsets.UTF_8).copyOf(64)
        writeCharacteristic(characteristic, bytes)
    }

    /// Sends @p text to the device's SCRIPT characteristic, split into as
    /// many chunks as the negotiated MTU requires - mirrors the 'C'/'E'/'R'
    /// protocol in ble/BleInputServer.h and SCRIPTING.md "Loading a script
    /// over BLE" exactly. A script short enough to fit in one write still
    /// goes through this same path as a queue of length one; there is no
    /// separate "small script" fast path; one less thing to keep in sync
    /// with the firmware side if the chunk-size math ever changes.
    fun sendScript(text: String) {
        val characteristic = scriptCharacteristic
        if (characteristic == null || gatt == null) {
            _scriptUploadStatus.value = "Non connesso"
            return
        }
        if (scriptUploadInProgress) {
            _scriptUploadStatus.value = "Invio già in corso, attendi che finisca"
            return
        }

        val payload = text.toByteArray(Charsets.UTF_8)
        // -3 for the ATT write's own header, -1 for our command byte ('C'
        // or 'E') that rides in every chunk alongside the payload.
        val chunkSize = (negotiatedMtu - 3 - 1).coerceAtLeast(1)

        scriptChunkQueue.clear()
        if (payload.isEmpty()) {
            // Still needs a commit, so the device does not sit on a
            // half-finished upload from something sent moments ago.
            scriptChunkQueue.addLast(byteArrayOf('E'.code.toByte()))
        } else {
            var offset = 0
            while (offset < payload.size) {
                val end = (offset + chunkSize).coerceAtMost(payload.size)
                val command = if (end >= payload.size) 'E' else 'C'
                scriptChunkQueue.addLast(byteArrayOf(command.code.toByte()) + payload.copyOfRange(offset, end))
                offset = end
            }
        }

        scriptChunksTotal = scriptChunkQueue.size
        scriptUploadInProgress = true
        _scriptUploadStatus.value = "Invio in corso..."
        sendNextScriptChunk()
    }

    private fun sendNextScriptChunk() {
        val characteristic = scriptCharacteristic
        val chunk = scriptChunkQueue.removeFirstOrNull()
        if (characteristic == null || chunk == null) {
            scriptUploadInProgress = false
            if (characteristic != null) {
                // Queue drained normally - see the class-level comment on
                // scriptUploadStatus for why this says "sent", not "saved".
                _scriptUploadStatus.value = "Script inviato - controlla la schermata Script sul dispositivo"
            }
            return
        }
        val remaining = scriptChunkQueue.size + 1
        if (scriptChunksTotal > 1) {
            _scriptUploadStatus.value = "Invio in corso (${scriptChunksTotal - remaining + 1}/$scriptChunksTotal)..."
        }
        writeCharacteristic(characteristic, chunk)
    }

    /// Re-reads the TRACKS characteristic. Call when the track list dialog
    /// opens, and pull-to-refresh - there is no notify to keep this current
    /// on its own (see the field comment on [tracks]).
    fun refreshTracks() {
        val characteristic = tracksCharacteristic ?: return
        gatt?.readCharacteristic(characteristic)
    }

    /// Fire-and-confirm: the actual removal happens on the device, and
    /// [tracks] only updates once onCharacteristicWrite triggers the
    /// automatic re-read above, not immediately when this returns.
    fun deleteTrack(id: Long) {
        val characteristic = tracksCharacteristic ?: return
        writeCharacteristic(characteristic, "D$id".toByteArray(Charsets.US_ASCII))
    }

    /// Mirrors the BleTracksCallbacksImpl::onRead encoding in
    /// ble/BleInputServer.cpp: one line per track, fields separated by tabs,
    /// id / name / duration seconds / distance metres, in that order.
    private fun parseTracks(raw: String): List<RemoteTrack> {
        return raw.split("\n").mapNotNull { line ->
            if (line.isBlank()) return@mapNotNull null
            val parts = line.split("\t")
            if (parts.size < 4) return@mapNotNull null
            val id = parts[0].toLongOrNull() ?: return@mapNotNull null
            RemoteTrack(
                id = id,
                name = parts[1],
                durationSec = parts[2].toLongOrNull() ?: 0L,
                distanceM = parts[3].toFloatOrNull() ?: 0f
            )
        }
    }

    private fun writeControl(bytes: ByteArray) {
        val characteristic = controlCharacteristic ?: return
        writeCharacteristic(characteristic, bytes)
    }

    private fun writeCharacteristic(characteristic: BluetoothGattCharacteristic, bytes: ByteArray) {
        val g = gatt ?: return
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            g.writeCharacteristic(
                characteristic, bytes, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
            )
        } else {
            @Suppress("DEPRECATION")
            characteristic.value = bytes
            @Suppress("DEPRECATION")
            characteristic.writeType = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
            @Suppress("DEPRECATION")
            g.writeCharacteristic(characteristic)
        }
    }
}

/// android.bluetooth.BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE, named
/// locally so the two call sites above do not repeat the raw byte array.
private object BluetoothGattDescriptorCompatValue {
    val ENABLE_NOTIFICATION: ByteArray = byteArrayOf(0x01, 0x00)
}
