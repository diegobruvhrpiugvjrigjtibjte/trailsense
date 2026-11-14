/**
 * @file CommandConsole.h
 * @brief Line-oriented command interpreter on the native USB CDC port.
 *
 * This is the data export path: plug the device into a computer, open any
 * serial terminal at any baud rate (USB CDC ignores it), and type commands.
 * Output is plain CSV that pastes straight into a spreadsheet.
 *
 * Chosen over a WiFi download page because it works in a field with no
 * network, needs no configuration, and cannot be half-working - if the device
 * enumerates, the export works.
 *
 * The reader is non-blocking: tick() consumes whatever bytes have arrived and
 * returns, so the console task never stalls waiting for a human to type.
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "Config.h"
#include "storage/TrackStorage.h"

namespace ts {
namespace console {

/// Longest command line accepted. Longer input is discarded with an error
/// rather than silently truncated into a different command.
constexpr size_t COMMAND_BUFFER_SIZE = 96;

class CommandConsole {
public:
    static CommandConsole& instance();

    bool begin();

    /// Consume any pending input and execute completed lines.
    void tick();

    /// True while an export is streaming, so other subsystems can hold off.
    bool isBusy() const { return busy_; }

    uint32_t commandsExecuted() const { return commandsExecuted_; }

private:
    CommandConsole() = default;

    void execute(char* line);
    void printBanner();
    void printHelp();

    void cmdListTracks();
    void cmdTrackInfo(uint32_t id);
    void cmdExportTrack(uint32_t id);
    void cmdVerifyTrack(uint32_t id);
    void cmdDeleteTrack(uint32_t id);
    void cmdFormatStorage(bool confirmed);
    void cmdListExperiments();
    void cmdExportExperiment(uint32_t id);
    void cmdSystemInfo();
    void cmdDiagnostics();
    void cmdLogDump();
    void cmdStatus();

    /// True if a recording is in progress; exports are refused meanwhile so a
    /// multi-second file read cannot starve the point flush.
    bool refuseIfRecording();

    char   buffer_[COMMAND_BUFFER_SIZE] = {0};
    size_t length_    = 0;
    bool   overflow_  = false;
    bool   busy_      = false;
    bool   greeted_   = false;
    uint32_t commandsExecuted_ = 0;

    /// storage::TrackInfo is ~160 bytes; TRACK_MAX_TRACKS of them (64) is
    /// 10 KB - more than double the whole Console task's STACK_CONSOLE
    /// budget (see Config.h). This used to be a local array inside
    /// cmdListTracks(), which reserved that 10 KB on entry regardless of how
    /// many tracks actually exist, guaranteeing a stack overflow the first
    /// time anyone typed "list tracks" - the same class of bug the BLE
    /// TRACKS characteristic hit against BTC_TASK's stack. As a member it
    /// lives in .bss instead. The console is single-threaded (one command
    /// runs to completion before the next byte is even read in tick()), so
    /// reusing this buffer across calls needs no lock.
    storage::TrackInfo trackListBuffer_[config::TRACK_MAX_TRACKS];
};

}  // namespace console
}  // namespace ts
