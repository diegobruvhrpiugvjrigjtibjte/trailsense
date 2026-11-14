#include "core/EventBus.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <cstring>

#include "Config.h"
#include "utils/Logger.h"

namespace ts {
namespace core {
namespace {

constexpr const char* kTag = "EVT";

QueueHandle_t asQueue(void* p) {
    return static_cast<QueueHandle_t>(p);
}

}  // namespace

const char* eventText(EventType type) {
    switch (type) {
        case EventType::BootComplete:        return "Avvio completato";
        case EventType::SensorFault:         return "Sensore non risponde";
        case EventType::SensorRecovered:     return "Sensore ripristinato";
        case EventType::StorageError:        return "Errore memoria";
        case EventType::StorageFull:         return "Memoria quasi piena";
        case EventType::PsramMissing:        return "PSRAM assente";

        case EventType::GpsFixAcquired:      return "Fix GPS acquisito";
        case EventType::GpsFixLost:          return "Fix GPS perso";
        case EventType::GpsWeak:             return "Segnale GPS debole";

        case EventType::RecordingStarted:    return "Registrazione avviata";
        case EventType::RecordingPaused:     return "Registrazione in pausa";
        case EventType::RecordingResumed:    return "Registrazione ripresa";
        case EventType::RecordingStopped:    return "Percorso salvato";
        case EventType::RecordingFailed:     return "Registrazione fallita";
        case EventType::WaypointMarked:      return "Waypoint aggiunto";

        case EventType::NavigationStarted:   return "Navigazione avviata";
        case EventType::NavigationArrived:   return "Arrivato";
        case EventType::NavigationOffTrack:  return "Fuori percorso";
        case EventType::NavigationBackOnTrack: return "Rientrato sul percorso";
        case EventType::NavigationStopped:   return "Navigazione terminata";

        case EventType::HeadingLocked:       return "Direzione agganciata";
        case EventType::HeadingUnreliable:   return "Direzione non affidabile";

        case EventType::WifiConnected:       return "Wi-Fi connesso";
        case EventType::WifiDisconnected:    return "Wi-Fi disconnesso";
        case EventType::WifiFailed:          return "Connessione fallita";
        case EventType::TimeSynced:          return "Ora sincronizzata";

        case EventType::MeasurementSaved:    return "Misura salvata";
        case EventType::MeasurementRejected: return "Misura scartata";

        case EventType::CalibrationComplete: return "Calibrazione OK";
        case EventType::CalibrationFailed:   return "Calibrazione fallita";
        case EventType::SettingsSaved:       return "Impostazioni salvate";

        case EventType::None:
        default:                             return "";
    }
}

bool isUserVisible(EventType type) {
    // Everything except the housekeeping events that would only add noise.
    switch (type) {
        case EventType::None:
        case EventType::BootComplete:
        case EventType::SettingsSaved:
            return false;
        default:
            return true;
    }
}

EventBus& EventBus::instance() {
    static EventBus inst;
    return inst;
}

bool EventBus::begin() {
    if (queue_ != nullptr) {
        return true;
    }
    queue_ = xQueueCreate(config::QUEUE_SYSTEM_EVENTS, sizeof(SystemEvent));
    if (queue_ == nullptr) {
        TS_LOGE(kTag, "queue allocation failed");
        return false;
    }
    return true;
}

bool EventBus::publish(EventType type, uint8_t code, const char* message) {
    SystemEvent ev;
    ev.type        = type;
    ev.code        = code;
    ev.timestampMs = millis();
    if (message != nullptr) {
        std::strncpy(ev.message, message, EVENT_MESSAGE_CAPACITY - 1);
        ev.message[EVENT_MESSAGE_CAPACITY - 1] = '\0';
    }
    return publish(ev);
}

bool EventBus::publish(const SystemEvent& event) {
    if (queue_ == nullptr) {
        return false;
    }

    // Zero timeout: a sensor task must never wait on the UI.
    if (xQueueSend(asQueue(queue_), &event, 0) == pdTRUE) {
        ++published_;
        return true;
    }

    // Queue full. Drop the oldest so the newest - which is what the user
    // actually needs to know - still gets through.
    SystemEvent discarded;
    if (xQueueReceive(asQueue(queue_), &discarded, 0) == pdTRUE) {
        ++dropped_;
        if (xQueueSend(asQueue(queue_), &event, 0) == pdTRUE) {
            ++published_;
            return true;
        }
    }
    ++dropped_;
    return false;
}

bool EventBus::receive(SystemEvent& out, uint32_t timeoutMs) {
    if (queue_ == nullptr) {
        return false;
    }
    return xQueueReceive(asQueue(queue_), &out, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

void EventBus::clear() {
    if (queue_ != nullptr) {
        xQueueReset(asQueue(queue_));
    }
}

void EventBus::setAlert(AlertFlag flag, bool active) {
    const uint16_t before = alerts_;
    if (active) {
        alerts_ |= static_cast<uint16_t>(flag);
    } else {
        alerts_ = static_cast<uint16_t>(alerts_ & ~static_cast<uint16_t>(flag));
    }
    if (alerts_ != before) {
        TS_LOGD(kTag, "alerts 0x%04X", alerts_);
    }
}

bool EventBus::hasAlert(AlertFlag flag) const {
    return (alerts_ & static_cast<uint16_t>(flag)) != 0;
}

const char* EventBus::topAlertText() const {
    // Ordered by severity: the thing most likely to end the walk badly first.
    if (hasAlert(kAlertStorageError))   return "ERRORE MEMORIA";
    if (hasAlert(kAlertRecordingError)) return "REG. INTERROTTA";
    if (hasAlert(kAlertGpsLost))        return "GPS PERSO";
    if (hasAlert(kAlertOffTrack))       return "FUORI PERCORSO";
    if (hasAlert(kAlertStorageLow))     return "MEMORIA QUASI PIENA";
    if (hasAlert(kAlertSensorFault))    return "SENSORE GUASTO";
    if (hasAlert(kAlertGpsWeak))        return "GPS DEBOLE";
    if (hasAlert(kAlertHeadingStale))   return "DIREZIONE N/D";
    if (hasAlert(kAlertNoPsram))        return "PSRAM ASSENTE";
    if (hasAlert(kAlertTimeUnset))      return "ORA NON IMPOSTATA";
    return nullptr;
}

}  // namespace core
}  // namespace ts
