/**
 * @file GPSManager.h
 * @brief Non-blocking NMEA reader and fix validator for the u-blox NEO-6M.
 *
 * ---------------------------------------------------------------------------
 *  NEVER BLOCKS
 * ---------------------------------------------------------------------------
 *  poll() drains whatever bytes are already in the UART FIFO and returns. It
 *  never waits for a sentence to complete. The GPS task calls it every 20 ms,
 *  which at 9600 baud (~1 byte per ms) keeps the 2 KB driver buffer far from
 *  full even if the task is delayed.
 *
 * ---------------------------------------------------------------------------
 *  WHAT MAKES A FIX "VALID"
 * ---------------------------------------------------------------------------
 *  TinyGPSPlus reporting a location is not enough. A fix is only accepted when
 *  all of these hold:
 *
 *    - the coordinates are inside the WGS84 domain and are not exactly 0/0;
 *    - at least GPS_MIN_SATELLITES satellites are in the solution;
 *    - HDOP is at or below GPS_MAX_HDOP;
 *    - the sentence is younger than GPS_FIX_MAX_AGE_MS;
 *    - the implied speed since the previous accepted fix is physically
 *      possible (a receiver emerging from a tunnel can otherwise "teleport"
 *      hundreds of metres, which would put a straight line across the map and
 *      a false kilometre into the track).
 *
 * ---------------------------------------------------------------------------
 *  UPDATE RATE
 * ---------------------------------------------------------------------------
 *  The module is left at its factory 1 Hz. trySetUpdateRate() can request
 *  faster, but only applies the change if the module acknowledges the UBX
 *  command; a NEO-6M clone that silently ignores CFG-RATE will keep working at
 *  1 Hz rather than being assumed to have changed.
 */

#pragma once

#include <cstdint>

#include "Config.h"
#include "gps/GPSFix.h"

namespace ts {
namespace gps {

class GPSManager {
public:
    GPSManager() = default;

    /// Open the UART and reset the parser state.
    bool begin(uint32_t baud = 0);

    /// Drain the receive FIFO into the parser and update the cached fix.
    /// @return true if a new complete fix was accepted during this call.
    bool poll();

    /// The most recent accepted fix, with ageMs filled in as of now.
    GPSFix fix() const;

    /// The last parsed position even if it failed the validity gates. Used by
    /// the GPS screen so the user can see "we have a position but HDOP is 8".
    GPSFix lastRawFix() const;

    GPSStatus status() const;
    GPSStats  stats() const { return stats_; }

    /// True if any NMEA byte arrived within GPS_NO_DATA_TIMEOUT_MS.
    bool hasSerialActivity() const;

    /// Milliseconds since the last accepted fix, or UINT32_MAX if never.
    uint32_t timeSinceFixMs() const;

    /**
     * @brief Ask the module for a faster navigation rate.
     *
     * Sends UBX-CFG-RATE and waits for UBX-ACK-ACK. On any other outcome the
     * module is left alone and false is returned.
     *
     * @param hz 1, 2 or 5. Values above 5 are refused: a NEO-6M cannot sustain
     *           them on all constellations and the extra fixes are correlated
     *           noise rather than new information.
     */
    bool trySetUpdateRate(uint8_t hz);

    /// Current believed navigation rate, Hz.
    uint8_t updateRateHz() const { return updateRateHz_; }

    /// Forget the previous fix so the jump filter does not reject the first fix
    /// after a long gap. Called when recording starts.
    void resetJumpFilter();

    /// Speed, in m/s, below which course-over-ground is treated as noise and
    /// courseValid is left false. Defaults to config::HEADING_GPS_MIN_SPEED_MS;
    /// overridden from Settings at boot (see AppController::initGps()).
    void setHeadingMinSpeedMs(float mps) { headingMinSpeedMs_ = mps; }

private:
    bool buildFixFromParser(GPSFix& out);
    bool passesGates(const GPSFix& candidate) const;
    bool isPlausibleJump(const GPSFix& candidate) const;
    void sendUbx(uint8_t classId, uint8_t msgId, const uint8_t* payload, uint16_t length);
    bool waitForUbxAck(uint8_t classId, uint8_t msgId, uint32_t timeoutMs);

    GPSFix   fix_{};        ///< Last accepted fix.
    GPSFix   rawFix_{};     ///< Last parsed fix, accepted or not.
    GPSStats stats_{};

    bool     ready_          = false;
    uint32_t baud_           = 0;
    uint8_t  updateRateHz_   = 1;
    uint32_t lastAcceptedMs_ = 0;
    bool     havePrevious_   = false;
    float    headingMinSpeedMs_ = config::HEADING_GPS_MIN_SPEED_MS;

    /// State for the speed dead-zone/smoothing applied in poll() - see
    /// GPS_SPEED_DEADZONE_MS / GPS_SPEED_FILTER_ALPHA in Config.h.
    float filteredSpeedMs_    = 0.0f;
    bool  haveSpeedFilter_    = false;
};

}  // namespace gps
}  // namespace ts
