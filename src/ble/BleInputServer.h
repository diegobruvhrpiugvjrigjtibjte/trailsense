/**
 * @file BleInputServer.h
 * @brief Bluetooth LE remote control: a phone app as a sixth, wireless input
 *        device standing in for the five physical buttons.
 *
 * ---------------------------------------------------------------------------
 *  WHY ALWAYS ON, UNLIKE THE WIFI HOTSPOT
 * ---------------------------------------------------------------------------
 *  web/LocalWebServer.h is opt-in, toggled by a long-press on a physical
 *  button, because a physical button is always there to press. This class
 *  exists specifically for a build with no physical buttons wired at all
 *  (see BoardConfig.h) - there is no button left to press to turn it on, so
 *  it has to already be running from the moment the firmware boots.
 *
 * ---------------------------------------------------------------------------
 *  WHAT IT ACTUALLY DOES
 * ---------------------------------------------------------------------------
 *  A GATT server with two characteristics:
 *
 *    CONTROL (write)  - the phone writes one byte per button press. Upper
 *                        case = short press, lower case = long press:
 *                        U/u=Up  D/d=Down  L/l=Left  R/r=Right  O/o=Ok
 *                        A=accept keyboard   C=cancel keyboard
 *                        Each byte is translated straight into an
 *                        input::InputEvent and pushed into the same queue
 *                        ButtonManager feeds - every screen already knows
 *                        how to handle it, nothing downstream needs to know
 *                        the event came over the air.
 *
 *    TEXT (write + notify) - the raw UTF-8 buffer for whatever KeyboardScreen
 *                        currently holds, kept in sync in both directions:
 *                        the phone writes as the user types, the device
 *                        notifies when the buffer changes from a physical
 *                        edit or when a new keyboard request opens. No
 *                        title/mask/length metadata rides along, unlike the
 *                        web keyboard's JSON - deliberately the simplest
 *                        thing that lets a phone mirror a text field.
 *
 *    TRACKS (read + write) - a phone-side track list/delete, independent of
 *                        anything on screen. A plain read returns whatever
 *                        list was last cached here, tab-separated lines of
 *                        id / name / duration (s) / distance (m). A write of
 *                        "D" followed by a decimal id queues a delete. Both
 *                        the initial build and every delete go through
 *                        storage::TrackStorage - the same calls
 *                        TrackListScreen itself makes - but never directly
 *                        from a BLE callback: those run on Bluedroid's own
 *                        BTC_TASK, whose stack is sized for short protocol
 *                        handling, not for a stack-local TrackInfo array
 *                        plus a LittleFS directory walk (this crashed with
 *                        "Stack canary watchpoint triggered (BTC_TASK)" the
 *                        first time it was wired straight into onRead()).
 *                        Instead onRead() is left at the library default (it
 *                        just serves the characteristic's current value) and
 *                        onWrite() only records which id to delete; tick(),
 *                        called once per UI frame from a task with a normal
 *                        stack, does the actual delete and rebuild.
 *
 *    SCRIPT (write)    - source text for ui::ScriptScreen's little
 *                        interpreter (see script/), saved to
 *                        config::PATH_SCRIPT. Chunked, application-level
 *                        protocol - one ATT write is too small for a real
 *                        script - documented in full in SCRIPTING.md
 *                        "Loading a script over BLE". Same reasoning as
 *                        TRACKS either way: onWrite() only appends to an
 *                        in-memory accumulator, tick() does the actual
 *                        LittleFS write.
 *
 * ---------------------------------------------------------------------------
 *  TWO CONTEXTS TOUCH THIS
 * ---------------------------------------------------------------------------
 *  BLE callbacks run on the Bluedroid host task, not any task this firmware
 *  created. Control bytes are safe to forward straight into the input queue
 *  (a FreeRTOS queue send is safe from any task context), but the text
 *  buffer and connection flag are read from the UI task too, so those go
 *  through the same short-mutex pattern as SystemState and LocalWebServer.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "Config.h"

namespace ts {
namespace ble {

class BleInputServer {
public:
    static BleInputServer& instance();

    /// Starts advertising. Called once at boot and never stopped - see the
    /// file comment for why this one has no on/off switch.
    void begin();

    bool isConnected() const;

    /// Call once per frame from the UI task. Applies any pending track
    /// delete and rebuilds the TRACKS characteristic's value when needed -
    /// see the file comment for why this cannot happen inside a BLE
    /// callback. A no-op the vast majority of ticks (nothing pending, not
    /// marked dirty).
    void tick();

    /// Marks the TRACKS characteristic's cached value stale, so the next
    /// tick() rebuilds it. Call after any change that should show up on the
    /// phone without waiting for a reconnect - e.g. a recording finishing.
    void markTracksDirty();

    // --- Device state -> phone -------------------------------------------
    /// Call whenever KeyboardScreen's own buffer changes, from any source,
    /// so a connected phone's text field stays in sync. A no-op when no
    /// phone is connected.
    void publishText(const char* text);

    // --- Phone -> device, one-shot flags -----------------------------------
    /// True at most once per edit; call once per tick from
    /// KeyboardScreen::update() and act immediately on a true result.
    bool takeTextEdit(char* outText, size_t outSize);
    bool takeAccept();
    bool takeCancel();

private:
    BleInputServer() = default;

    bool lock() const;
    void unlock() const;

    /// Rebuilds the TRACKS characteristic from storage::TrackStorage. Only
    /// ever called from tick(), never from a BLE callback - see the file
    /// comment.
    void refreshTracks();

    /// Writes @p script to config::PATH_SCRIPT. Only ever called from
    /// tick() - LittleFS access from a BLE callback is exactly the mistake
    /// the file comment warns about, same reasoning as the TRACKS delete
    /// this mirrors.
    void saveScriptPending(const std::string& script);

    void* server_       = nullptr;   ///< BLEServer*, kept opaque here.
    void* controlChar_   = nullptr;  ///< BLECharacteristic*
    void* textChar_       = nullptr; ///< BLECharacteristic*
    void* tracksChar_     = nullptr; ///< BLECharacteristic*
    void* scriptChar_     = nullptr; ///< BLECharacteristic*
    void* mutex_         = nullptr;  ///< SemaphoreHandle_t

    bool connected_ = false;

    // 64 to match ui::KEYBOARD_BUFFER_SIZE - 1; see LocalWebServer.h for why
    // this module cannot include that header to reference the constant
    // directly.
    char kbText_[65]        = {0};
    char kbPendingEdit_[65] = {0};
    bool editPending_       = false;
    bool acceptPending_     = false;
    bool cancelPending_     = false;

    bool     tracksDirty_          = true;  ///< set true to force a rebuild
    bool     trackDeletePending_   = false;
    uint32_t pendingDeleteTrackId_ = 0;

    /// Chunked upload accumulator - see SCRIPTING.md "Loading a script over
    /// BLE" for the wire protocol this implements. Grows with std::string
    /// rather than a fixed buffer on purpose: a single ATT write is capped
    /// by the negotiated MTU (commonly well under 500 bytes), so a script
    /// of any real length has to arrive as several writes, and a fixed
    /// buffer sized for "any real length" would just be an arbitrary limit
    /// wearing a different hat. config::SCRIPT_MAX_BYTES still applies, as
    /// a total-size ceiling enforced while accumulating - a runaway or
    /// malicious client cannot grow this without bound.
    std::string scriptAccum_;
    /// Set by a committing ('E') write, consumed by tick() - see
    /// saveScriptPending(). Moved out of, not copied, when tick() picks it
    /// up, so a multi-KB script does not get duplicated in memory for the
    /// length of the save.
    std::string scriptCommitted_;
    bool        scriptPending_ = false;

    friend class BleServerCallbacksImpl;
    friend class BleControlCallbacksImpl;
    friend class BleTextCallbacksImpl;
    friend class BleTracksCallbacksImpl;
    friend class BleScriptCallbacksImpl;
};

}  // namespace ble
}  // namespace ts
