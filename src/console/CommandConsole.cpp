#include "console/CommandConsole.h"

#include <Arduino.h>

#include <cstdlib>
#include <cstring>

#include "Config.h"
#include "board/BoardDiagnostics.h"
#include "core/SystemState.h"
#include "navigation/TrackRecorder.h"
#include "storage/ExperimentStorage.h"
#include "storage/StorageManager.h"
#include "storage/TrackStorage.h"
#include "utils/Logger.h"
#include "utils/MemoryUtils.h"
#include "utils/TimeUtils.h"

namespace ts {
namespace console {
namespace {

constexpr const char* kTag = "CON";

/// Case-insensitive prefix test that also confirms the match ends on a word
/// boundary, so "list" does not match "listen".
bool matches(const char* line, const char* command, const char** rest) {
    const size_t len = std::strlen(command);
    if (strncasecmp(line, command, len) != 0) {
        return false;
    }
    if (line[len] != '\0' && line[len] != ' ') {
        return false;
    }
    if (rest != nullptr) {
        const char* p = line + len;
        while (*p == ' ') {
            ++p;
        }
        *rest = p;
    }
    return true;
}

uint32_t parseId(const char* text, bool& ok) {
    ok = false;
    if (text == nullptr || text[0] == '\0') {
        return 0;
    }
    char* end = nullptr;
    const unsigned long value = std::strtoul(text, &end, 10);
    if (end == text) {
        return 0;
    }
    ok = true;
    return static_cast<uint32_t>(value);
}

}  // namespace

CommandConsole& CommandConsole::instance() {
    static CommandConsole inst;
    return inst;
}

bool CommandConsole::begin() {
    length_   = 0;
    overflow_ = false;
    busy_     = false;
    return true;
}

void CommandConsole::printBanner() {
    Serial.println();
    Serial.printf("%s v%s - console USB\r\n", config::FIRMWARE_NAME,
                  config::FIRMWARE_VERSION);
    Serial.println("Scrivi 'help' per l'elenco dei comandi.");
    Serial.print("> ");
}

void CommandConsole::tick() {
    if (!greeted_ && Serial) {
        // Wait for the host to actually open the port before greeting it,
        // otherwise the banner is written into the void.
        greeted_ = true;
        printBanner();
    }

    while (Serial.available() > 0) {
        const int c = Serial.read();
        if (c < 0) {
            break;
        }

        if (c == '\r') {
            continue;   // handled on the \n
        }
        if (c == '\n') {
            Serial.println();
            if (overflow_) {
                Serial.println("ERRORE: comando troppo lungo");
                overflow_ = false;
            } else {
                buffer_[length_] = '\0';
                if (length_ > 0) {
                    execute(buffer_);
                    ++commandsExecuted_;
                }
            }
            length_ = 0;
            Serial.print("> ");
            continue;
        }

        if (c == 8 || c == 127) {   // backspace or delete
            if (length_ > 0) {
                --length_;
                Serial.print("\b \b");
            }
            continue;
        }

        if (length_ + 1 >= COMMAND_BUFFER_SIZE) {
            // Mark and keep draining until the newline, so the tail of an
            // over-long line is never interpreted as a fresh command.
            overflow_ = true;
            continue;
        }
        buffer_[length_++] = static_cast<char>(c);
        Serial.write(static_cast<char>(c));   // local echo
    }
}

// -----------------------------------------------------------------------------
// Dispatch
// -----------------------------------------------------------------------------

void CommandConsole::execute(char* line) {
    // Trim leading spaces.
    while (*line == ' ') {
        ++line;
    }
    const char* rest = nullptr;

    if (matches(line, "help", nullptr) || matches(line, "?", nullptr)) {
        printHelp();
    } else if (matches(line, "list tracks", nullptr)) {
        cmdListTracks();
    } else if (matches(line, "list experiments", nullptr)) {
        cmdListExperiments();
    } else if (matches(line, "export track", &rest)) {
        bool ok = false;
        const uint32_t id = parseId(rest, ok);
        if (ok) {
            cmdExportTrack(id);
        } else {
            Serial.println("Uso: export track <id>");
        }
    } else if (matches(line, "export experiment", &rest)) {
        bool ok = false;
        const uint32_t id = parseId(rest, ok);
        if (ok) {
            cmdExportExperiment(id);
        } else {
            Serial.println("Uso: export experiment <id>");
        }
    } else if (matches(line, "track info", &rest)) {
        bool ok = false;
        const uint32_t id = parseId(rest, ok);
        if (ok) {
            cmdTrackInfo(id);
        } else {
            Serial.println("Uso: track info <id>");
        }
    } else if (matches(line, "verify track", &rest)) {
        bool ok = false;
        const uint32_t id = parseId(rest, ok);
        if (ok) {
            cmdVerifyTrack(id);
        } else {
            Serial.println("Uso: verify track <id>");
        }
    } else if (matches(line, "delete track", &rest)) {
        bool ok = false;
        const uint32_t id = parseId(rest, ok);
        if (ok) {
            cmdDeleteTrack(id);
        } else {
            Serial.println("Uso: delete track <id>");
        }
    } else if (matches(line, "format storage", &rest)) {
        cmdFormatStorage(matches(rest, "confirm", nullptr));
    } else if (matches(line, "system info", nullptr)) {
        cmdSystemInfo();
    } else if (matches(line, "diag", nullptr)) {
        cmdDiagnostics();
    } else if (matches(line, "log", nullptr)) {
        cmdLogDump();
    } else if (matches(line, "status", nullptr)) {
        cmdStatus();
    } else if (matches(line, "reboot", nullptr)) {
        Serial.println("Riavvio...");
        Serial.flush();
        vTaskDelay(pdMS_TO_TICKS(200));
        ESP.restart();
    } else {
        Serial.printf("Comando sconosciuto: '%s'. Scrivi 'help'.\r\n", line);
    }
}

void CommandConsole::printHelp() {
    Serial.println();
    Serial.println("Comandi disponibili");
    Serial.println("-------------------");
    Serial.println("  help                     questo elenco");
    Serial.println("  status                   stato attuale in una riga");
    Serial.println("  list tracks              elenco percorsi salvati");
    Serial.println("  track info <id>          dettagli di un percorso");
    Serial.println("  verify track <id>        controllo integrita' CRC");
    Serial.println("  export track <id>        esporta il percorso in CSV");
    Serial.println("  delete track <id>        elimina un percorso");
    Serial.println("  format storage confirm   CANCELLA tutto e riformatta");
    Serial.println("  list experiments         elenco esperimenti pressione");
    Serial.println("  export experiment <id>   esporta un esperimento in CSV");
    Serial.println("  system info              hardware, memoria, firmware");
    Serial.println("  diag                     diagnostica completa");
    Serial.println("  log                      ultime righe di log");
    Serial.println("  reboot                   riavvia il dispositivo");
    Serial.println();
    Serial.println("Per salvare un CSV: avvia la cattura del terminale, poi");
    Serial.println("lancia 'export track <id>'.");
}

bool CommandConsole::refuseIfRecording() {
    if (nav::TrackRecorder::instance().isActive()) {
        Serial.println("Registrazione in corso: esportazione non consentita.");
        Serial.println("Ferma la registrazione e riprova.");
        return true;
    }
    return false;
}

// -----------------------------------------------------------------------------
// Tracks
// -----------------------------------------------------------------------------

void CommandConsole::cmdListTracks() {
    storage::TrackInfo* tracks = trackListBuffer_;
    const uint8_t count =
        storage::TrackStorage::instance().listTracks(tracks, config::TRACK_MAX_TRACKS);

    if (count == 0) {
        Serial.println("Nessun percorso salvato.");
        return;
    }

    Serial.printf("%-6s %-24s %8s %8s %7s %s\r\n", "ID", "NOME", "PUNTI", "DIST(m)",
                  "DURATA", "STATO");
    char isoBuf[24];
    for (uint8_t i = 0; i < count; ++i) {
        const storage::TrackInfo& t = tracks[i];
        const char* statusText = "?";
        switch (t.status) {
            case storage::TrackStatus::Complete:   statusText = "completo"; break;
            case storage::TrackStatus::Recovered:  statusText = "recuperato"; break;
            case storage::TrackStatus::Incomplete: statusText = "incompleto"; break;
        }
        timeutil::formatIsoUtc(isoBuf, sizeof(isoBuf), static_cast<time_t>(t.startUtc));
        Serial.printf("%-6lu %-24s %8lu %8.0f %7lu %s  %s\r\n",
                      static_cast<unsigned long>(t.id), t.name,
                      static_cast<unsigned long>(t.pointCount),
                      static_cast<double>(t.distanceM),
                      static_cast<unsigned long>(t.durationSec), statusText, isoBuf);
    }
    Serial.printf("%u percorso/i.\r\n", count);
}

void CommandConsole::cmdTrackInfo(uint32_t id) {
    storage::TrackInfo t;
    if (!storage::TrackStorage::instance().findTrack(id, t)) {
        Serial.printf("Percorso %lu non trovato.\r\n", static_cast<unsigned long>(id));
        return;
    }

    char isoStart[24];
    char isoEnd[24];
    timeutil::formatIsoUtc(isoStart, sizeof(isoStart), static_cast<time_t>(t.startUtc));
    timeutil::formatIsoUtc(isoEnd, sizeof(isoEnd), static_cast<time_t>(t.endUtc));

    Serial.printf("ID           : %lu\r\n", static_cast<unsigned long>(t.id));
    Serial.printf("Nome         : %s\r\n", t.name);
    Serial.printf("File         : %s (%lu byte)\r\n", t.path,
                  static_cast<unsigned long>(t.fileSize));
    Serial.printf("Inizio       : %s\r\n", isoStart);
    Serial.printf("Fine         : %s\r\n", isoEnd);
    Serial.printf("Durata       : %lu s\r\n", static_cast<unsigned long>(t.durationSec));
    Serial.printf("Punti        : %lu\r\n", static_cast<unsigned long>(t.pointCount));
    Serial.printf("Distanza     : %.1f m\r\n", static_cast<double>(t.distanceM));
    Serial.printf("Quota min/max: %.0f / %.0f m\r\n", static_cast<double>(t.altMinM),
                  static_cast<double>(t.altMaxM));
    Serial.printf("Vel media/max: %.2f / %.2f m/s\r\n",
                  static_cast<double>(t.speedAvgMs), static_cast<double>(t.speedMaxMs));
    Serial.printf("Partenza     : %.7f, %.7f\r\n", t.startLat, t.startLon);
    Serial.printf("Arrivo       : %.7f, %.7f\r\n", t.endLat, t.endLon);
}

void CommandConsole::cmdExportTrack(uint32_t id) {
    if (refuseIfRecording()) {
        return;
    }
    busy_ = true;
    Serial.printf("--- inizio export percorso %lu ---\r\n",
                  static_cast<unsigned long>(id));
    const bool ok = storage::TrackStorage::instance().exportCsv(id, Serial);
    busy_ = false;

    if (!ok) {
        Serial.printf("Export fallito per il percorso %lu.\r\n",
                      static_cast<unsigned long>(id));
    }
    Serial.println("--- fine export ---");
}

void CommandConsole::cmdVerifyTrack(uint32_t id) {
    if (refuseIfRecording()) {
        return;
    }
    char path[40];
    storage::TrackStorage::buildPath(id, path, sizeof(path));

    Serial.printf("Verifica %s...\r\n", path);
    if (storage::TrackStorage::instance().verifyTrack(path)) {
        Serial.println("OK: intestazione e CRC del payload corrispondono.");
    } else {
        Serial.println("FALLITA: file mancante, danneggiato o incompleto.");
    }
}

void CommandConsole::cmdDeleteTrack(uint32_t id) {
    if (refuseIfRecording()) {
        return;
    }
    if (storage::TrackStorage::instance().deleteTrack(id)) {
        Serial.printf("Percorso %lu eliminato.\r\n", static_cast<unsigned long>(id));
    } else {
        Serial.printf("Impossibile eliminare il percorso %lu.\r\n",
                      static_cast<unsigned long>(id));
    }
}

/// Same StorageManager::formatAndMount() the on-device "FORMATTA memoria"
/// diagnostic runs - this is the serial-console door to the exact same
/// operation, useful when the on-screen confirm dialog is hard to reach (no
/// physical buttons on this build) or when the result needs to be read back
/// verbatim rather than guessed from a toast. Requires the literal word
/// "confirm" as an argument, same spirit as the on-screen Su/Giu + OK dialog.
void CommandConsole::cmdFormatStorage(bool confirmed) {
    if (refuseIfRecording()) {
        return;
    }
    if (!confirmed) {
        Serial.println("Cancella TUTTI i percorsi e i dati salvati.");
        Serial.println("Uso: format storage confirm");
        return;
    }
    Serial.println("Formattazione in corso...");
    Serial.flush();
    if (storage::StorageManager::instance().formatAndMount()) {
        auto& sm = storage::StorageManager::instance();
        Serial.printf("Memoria formattata. %lu KB liberi su %lu KB.\r\n",
                      static_cast<unsigned long>(sm.freeBytes() / 1024),
                      static_cast<unsigned long>(sm.totalBytes() / 1024));
    } else {
        Serial.println("Formattazione FALLITA.");
    }
}

// -----------------------------------------------------------------------------
// Experiments
// -----------------------------------------------------------------------------

void CommandConsole::cmdListExperiments() {
    storage::ExperimentInfo items[32];
    const uint8_t count = storage::ExperimentStorage::instance().listExperiments(items, 32);

    if (count == 0) {
        Serial.println("Nessun esperimento salvato.");
        return;
    }

    Serial.printf("%-6s %-24s %6s %10s %s\r\n", "ID", "NOME", "MISURE", "QNH(hPa)",
                  "RIFERIMENTO");
    for (uint8_t i = 0; i < count; ++i) {
        const storage::ExperimentInfo& e = items[i];
        Serial.printf("%-6lu %-24s %6lu %10.2f %s\r\n",
                      static_cast<unsigned long>(e.id), e.name,
                      static_cast<unsigned long>(e.measurementCount),
                      static_cast<double>(e.seaLevelPa) / 100.0,
                      storage::referenceModeName(e.referenceMode));
    }
    Serial.printf("%u esperimento/i.\r\n", count);
}

void CommandConsole::cmdExportExperiment(uint32_t id) {
    busy_ = true;
    Serial.printf("--- inizio export esperimento %lu ---\r\n",
                  static_cast<unsigned long>(id));
    const bool ok = storage::ExperimentStorage::instance().exportCsv(id, Serial);
    busy_ = false;

    if (!ok) {
        Serial.printf("Export fallito per l'esperimento %lu.\r\n",
                      static_cast<unsigned long>(id));
    }
    Serial.println("--- fine export ---");
}

// -----------------------------------------------------------------------------
// System
// -----------------------------------------------------------------------------

void CommandConsole::cmdSystemInfo() {
    const board::BootReport& r = board::BoardDiagnostics::report();
    const mem::MemoryStats m = mem::snapshot();

    Serial.printf("Firmware   : %s v%s (%s)\r\n", config::FIRMWARE_NAME,
                  r.firmwareVersion, r.buildTimestamp);
    Serial.printf("SoC        : %s rev%u, %u core @ %lu MHz\r\n", r.chipModel,
                  r.chipRevision, r.chipCores, static_cast<unsigned long>(r.cpuFreqMhz));
    Serial.printf("SDK        : %s\r\n", r.sdkVersion);
    Serial.printf("Flash      : %lu MB\r\n",
                  static_cast<unsigned long>(r.flashSizeBytes / (1024 * 1024)));
    Serial.printf("SRAM       : %lu / %lu KB liberi (minimo %lu KB)\r\n",
                  static_cast<unsigned long>(m.heapFree / 1024),
                  static_cast<unsigned long>(m.heapTotal / 1024),
                  static_cast<unsigned long>(m.heapMinFree / 1024));
    if (m.psramPresent) {
        Serial.printf("PSRAM      : %lu / %lu KB liberi\r\n",
                      static_cast<unsigned long>(m.psramFree / 1024),
                      static_cast<unsigned long>(m.psramTotal / 1024));
    } else {
        Serial.println("PSRAM      : assente (modalita' ridotta)");
    }
    Serial.printf("Frammenta. : %u%%\r\n", mem::heapFragmentationPercent(m));
    Serial.printf("Firmware   : %lu KB usati, %lu KB liberi nello slot OTA\r\n",
                  static_cast<unsigned long>(m.sketchSize / 1024),
                  static_cast<unsigned long>(m.freeSketchSpace / 1024));

    auto& sm = storage::StorageManager::instance();
    if (sm.isMounted()) {
        Serial.printf("LittleFS   : %llu / %llu KB usati (%u%%)\r\n",
                      static_cast<unsigned long long>(sm.usedBytes() / 1024),
                      static_cast<unsigned long long>(sm.totalBytes() / 1024),
                      sm.usedPercent());
    } else {
        Serial.println("LittleFS   : NON MONTATO");
    }
    Serial.printf("Uptime     : %lu s\r\n", static_cast<unsigned long>(millis() / 1000));
    Serial.printf("Reset      : %s\r\n", r.resetReasonName);
    Serial.printf("Ora        : sorgente %s\r\n",
                  timeutil::sourceName(timeutil::status().source));
}

void CommandConsole::cmdDiagnostics() {
    const board::BootReport& r = board::BoardDiagnostics::report();
    const core::SystemHealth h = core::SystemState::instance().health();

    Serial.println("--- Periferiche ---");
    Serial.printf("Display    : %s\r\n", r.displayOk ? "OK" : "GUASTO");
    Serial.printf("Ambientale : %s", r.envOk ? r.envChipName : "ASSENTE");
    if (r.envOk) {
        Serial.printf(" @ 0x%02X", r.envAddress);
    }
    Serial.println();
    Serial.printf("IMU        : %s", r.imuOk ? "MPU6050" : "ASSENTE");
    if (r.imuOk) {
        Serial.printf(" @ 0x%02X", r.imuAddress);
    }
    Serial.println();
    Serial.printf("GPS        : %s\r\n", r.gpsOk ? "UART aperta" : "GUASTO");
    Serial.printf("Pulsanti   : %s\r\n", r.buttonsOk ? "OK" : "GUASTO");
    Serial.printf("Batteria   : %s\r\n",
                  (TS_ENABLE_BATTERY_MONITOR) ? "monitor attivo"
                                              : "nessun circuito di misura");

    Serial.print("I2C        : ");
    if (r.i2cDeviceCount == 0) {
        Serial.println("nessun dispositivo");
    } else {
        for (uint8_t i = 0; i < r.i2cDeviceCount && i < board::MAX_I2C_DEVICES; ++i) {
            Serial.printf("0x%02X ", r.i2cAddresses[i]);
        }
        Serial.println();
    }

    Serial.println("--- Task ---");
    Serial.printf("%-12s %10s %10s\r\n", "NOME", "STACK LIB", "STACK TOT");
    for (uint8_t i = 0; i < h.taskCount && i < core::MAX_TRACKED_TASKS; ++i) {
        Serial.printf("%-12s %10lu %10lu\r\n", h.tasks[i].name,
                      static_cast<unsigned long>(h.tasks[i].stackFreeBytes),
                      static_cast<unsigned long>(h.tasks[i].stackSizeBytes));
    }

    Serial.println("--- Contatori ---");
    Serial.printf("Errori I2C       : %lu\r\n", static_cast<unsigned long>(h.i2cErrors));
    Serial.printf("Errori memoria   : %lu\r\n",
                  static_cast<unsigned long>(h.storageErrors));
    Serial.printf("Eventi input persi: %lu\r\n",
                  static_cast<unsigned long>(h.inputDropped));
    Serial.printf("FPS interfaccia  : %.1f\r\n", static_cast<double>(h.fps));
    if (h.chipTemperatureValid) {
        Serial.printf("Temp. chip       : %.1f C (non e' la temperatura ambiente)\r\n",
                      static_cast<double>(h.chipTemperatureC));
    }
}

void CommandConsole::cmdLogDump() {
    const size_t count = log::recentCount();
    if (count == 0) {
        Serial.println("Nessuna riga di log in memoria.");
        return;
    }
    char line[log::LINE_MAX_LENGTH];
    for (size_t i = 0; i < count; ++i) {
        if (log::recentLine(i, line, sizeof(line))) {
            Serial.println(line);
        }
    }
}

void CommandConsole::cmdStatus() {
    auto& state = core::SystemState::instance();
    const gps::GPSFix fix = state.gpsFix();
    const sensors::EnvironmentData env = state.environment();
    const sensors::AttitudeData att = state.attitude();
    const nav::RecordingStatus rec = state.recording();

    Serial.printf("GPS %s sat=%u hdop=%.1f", gps::gpsStatusName(fix.status),
                  fix.satellites, static_cast<double>(fix.hdop));
    if (fix.valid) {
        Serial.printf(" pos=%.6f,%.6f alt=%.0fm v=%.1fm/s", fix.latitude,
                      fix.longitude, static_cast<double>(fix.altitudeM),
                      static_cast<double>(fix.speedMs));
    }
    Serial.println();

    if (env.valid) {
        Serial.printf("AMB %.2fC %.1f%%RH %.2fhPa", static_cast<double>(env.temperatureC),
                      static_cast<double>(env.humidityPct),
                      static_cast<double>(env.pressurePa) / 100.0);
        if (env.baroCalibrated) {
            Serial.printf(" quota=%.1fm", static_cast<double>(env.altitudeBaroM));
        } else {
            Serial.print(" (barometro non calibrato)");
        }
        Serial.println();
    } else {
        Serial.println("AMB non disponibile");
    }

    Serial.printf("IMU roll=%.1f pitch=%.1f heading=%.0f qualita=%s\r\n",
                  static_cast<double>(att.rollDeg), static_cast<double>(att.pitchDeg),
                  static_cast<double>(att.headingDeg),
                  sensors::headingQualityName(att.quality));

    Serial.printf("REC %s punti=%lu dist=%.0fm\r\n",
                  nav::recordingStateName(rec.state),
                  static_cast<unsigned long>(rec.pointsWritten),
                  static_cast<double>(rec.distanceM));
}

}  // namespace console
}  // namespace ts
