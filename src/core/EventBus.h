/**
 * @file EventBus.h
 * @brief One-way notification channel from any task to the user interface.
 *
 * SystemState carries continuous values ("the pressure is 1013 hPa"). This
 * carries discrete happenings ("the GPS just lost its fix"), which the UI
 * turns into a toast, a banner or a status-bar icon.
 *
 * Two mechanisms, because two different questions are being answered:
 *
 *  - A queue of events, for things the user should be told once. Publishing
 *    never blocks; if the UI is behind, the oldest event is dropped and
 *    counted rather than stalling a sensor task.
 *
 *  - A latched alert bitmask, for conditions that are either true or false
 *    right now ("GPS is weak", "storage is nearly full"). The status bar reads
 *    the mask every frame; nobody has to remember to clear a stale toast.
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace ts {
namespace core {

enum class EventType : uint8_t {
    None = 0,

    // Boot and hardware
    BootComplete,
    SensorFault,        ///< code = which sensor (see SensorId)
    SensorRecovered,
    StorageError,
    StorageFull,
    PsramMissing,

    // GPS
    GpsFixAcquired,
    GpsFixLost,
    GpsWeak,

    // Recording
    RecordingStarted,
    RecordingPaused,
    RecordingResumed,
    RecordingStopped,
    RecordingFailed,
    WaypointMarked,

    // Navigation
    NavigationStarted,
    NavigationArrived,
    NavigationOffTrack,
    NavigationBackOnTrack,
    NavigationStopped,

    // Heading
    HeadingLocked,
    HeadingUnreliable,

    // WiFi and time
    WifiConnected,
    WifiDisconnected,
    WifiFailed,
    TimeSynced,

    // Experiment
    MeasurementSaved,
    MeasurementRejected,

    // User actions
    CalibrationComplete,
    CalibrationFailed,
    SettingsSaved,
};

/// Which subsystem an event refers to, carried in SystemEvent::code.
enum class SensorId : uint8_t {
    None = 0,
    Environment,
    Imu,
    Gps,
    Display,
    Storage,
};

/// Latched conditions the status bar renders every frame.
enum AlertFlag : uint16_t {
    kAlertNone           = 0,
    kAlertGpsWeak        = 1 << 0,
    kAlertGpsLost        = 1 << 1,
    kAlertStorageLow     = 1 << 2,
    kAlertStorageError   = 1 << 3,
    kAlertSensorFault    = 1 << 4,
    kAlertHeadingStale   = 1 << 5,
    kAlertOffTrack       = 1 << 6,
    kAlertNoPsram        = 1 << 7,
    kAlertRecordingError = 1 << 8,
    kAlertTimeUnset      = 1 << 9,
};

constexpr size_t EVENT_MESSAGE_CAPACITY = 32;

struct SystemEvent {
    EventType type        = EventType::None;
    uint8_t   code        = 0;   ///< SensorId, or an event-specific value.
    uint32_t  timestampMs = 0;
    /// Optional short text shown to the user. Empty means "use the default
    /// wording for this event type".
    char message[EVENT_MESSAGE_CAPACITY] = {0};
};

/// Default Italian wording for an event type. Never returns null.
const char* eventText(EventType type);

/// True for events that should interrupt the user with a visible toast.
bool isUserVisible(EventType type);

class EventBus {
public:
    static EventBus& instance();

    bool begin();

    /**
     * @brief Post an event. Never blocks.
     * @return false if the queue was full and the event was dropped.
     */
    bool publish(EventType type, uint8_t code = 0, const char* message = nullptr);

    bool publish(const SystemEvent& event);

    /**
     * @brief Take the next event.
     * @param timeoutMs 0 polls without waiting.
     * @return false if nothing was available.
     */
    bool receive(SystemEvent& out, uint32_t timeoutMs = 0);

    /// Discard every queued event.
    void clear();

    // --- Latched alerts -----------------------------------------------------

    void     setAlert(AlertFlag flag, bool active);
    bool     hasAlert(AlertFlag flag) const;
    uint16_t alerts() const { return alerts_; }
    /// True if any alert at all is latched.
    bool     anyAlert() const { return alerts_ != 0; }
    /// The most severe active alert's text, or nullptr when there is none.
    const char* topAlertText() const;

    uint32_t published() const { return published_; }
    uint32_t dropped() const { return dropped_; }

private:
    EventBus() = default;

    void*    queue_    = nullptr;   ///< QueueHandle_t, kept opaque.
    uint16_t alerts_   = kAlertNone;
    uint32_t published_ = 0;
    uint32_t dropped_   = 0;
};

}  // namespace core
}  // namespace ts
