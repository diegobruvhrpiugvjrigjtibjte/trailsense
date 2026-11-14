#include "ui/Screen.h"

#include "Config.h"
#include "display/Theme.h"

namespace ts {
namespace ui {

const char* screenName(ScreenId id) {
    switch (id) {
        case ScreenId::Home:               return "Home";
        case ScreenId::PressureExperiment: return "Pressione";
        case ScreenId::ExperimentDetail:   return "Esperimento";
        case ScreenId::Temperature:        return "Ambiente";
        case ScreenId::Gps:                return "Posizione";
        case ScreenId::Sensors:            return "Sensori";
        case ScreenId::TrackRecord:        return "Registra";
        case ScreenId::TrackList:          return "Percorsi";
        case ScreenId::TrackDetail:        return "Dettagli";
        case ScreenId::Navigation:         return "Navigazione";
        case ScreenId::Speed:              return "Velocita";
        case ScreenId::WiFi:               return "Wi-Fi";
        case ScreenId::Settings:           return "Impostazioni";
        case ScreenId::Calibration:        return "Calibrazione";
        case ScreenId::Diagnostics:        return "Diagnostica";
        case ScreenId::Keyboard:           return "Tastiera";
        case ScreenId::Script:             return "Script";
        case ScreenId::None:
        default:                           return "-";
    }
}

uint16_t Screen::accentColor() const {
    return display::theme().accent;
}

uint32_t Screen::tickIntervalMs() const {
    // Default: the idle rate. Screens with live values override this.
    return config::UI_IDLE_TICK_MS;
}

}  // namespace ui
}  // namespace ts
