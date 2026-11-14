/**
 * @file WiFiTypes.h
 * @brief Status structures published by the WiFi and time-sync managers.
 *
 * Note what is absent: there is no password field anywhere in these structs.
 * Credentials live only in NVS and in the connect call that consumes them, so
 * a password can never reach a status snapshot, a log line or the screen.
 */

#pragma once

#include <cstdint>

#include "utils/TimeUtils.h"

namespace ts {
namespace net {

constexpr size_t SSID_CAPACITY     = 33;   ///< 32 characters plus NUL.
constexpr size_t IP_CAPACITY       = 16;   ///< "255.255.255.255" plus NUL.
constexpr size_t PASSWORD_CAPACITY = 65;   ///< 64 characters plus NUL.

enum class WiFiState : uint8_t {
    Off = 0,        ///< Radio disabled to save power.
    Idle,           ///< Radio on, not connected.
    Scanning,
    Connecting,
    Connected,
    Failed,
};

const char* wifiStateName(WiFiState state);

/// One entry from a scan.
struct WiFiNetwork {
    char    ssid[SSID_CAPACITY] = {0};
    int8_t  rssi     = -127;
    uint8_t channel  = 0;
    bool    secured  = true;
    bool    saved    = false;   ///< Credentials already stored for this SSID.

    /// Signal strength as 0..4 bars.
    uint8_t bars() const;
};

struct WiFiStatus {
    WiFiState state = WiFiState::Off;

    char   ssid[SSID_CAPACITY] = {0};
    char   ip[IP_CAPACITY]     = {0};
    int8_t rssi = -127;

    uint8_t savedNetworks  = 0;
    uint8_t scanResults    = 0;
    bool    scanInProgress = false;

    /// Set true only after a successful NTP exchange this session.
    bool                 ntpSynced      = false;
    uint32_t             lastSyncUtc    = 0;
    timeutil::TimeSource timeSource     = timeutil::TimeSource::None;

    char lastError[40] = {0};

    bool isConnected() const { return state == WiFiState::Connected; }

    /// Signal strength as 0..4 bars; 0 when not connected.
    uint8_t bars() const;
};

}  // namespace net
}  // namespace ts
