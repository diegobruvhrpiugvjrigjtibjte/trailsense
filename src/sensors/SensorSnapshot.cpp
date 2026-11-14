#include "sensors/SensorSnapshot.h"

namespace ts {
namespace sensors {

const char* sensorStatusName(SensorStatus status) {
    switch (status) {
        case SensorStatus::Ok:          return "OK";
        case SensorStatus::Degraded:    return "DEGRADATO";
        case SensorStatus::Fault:       return "GUASTO";
        case SensorStatus::Calibrating: return "CALIBRAZ.";
        case SensorStatus::Absent:
        default:                        return "ASSENTE";
    }
}

const char* headingQualityName(HeadingQuality quality) {
    switch (quality) {
        case HeadingQuality::Good:    return "BUONA";
        case HeadingQuality::Coarse:  return "APPROSS.";
        case HeadingQuality::Stale:   return "SCADUTA";
        case HeadingQuality::Unavailable:
        default:                      return "N/D";
    }
}

}  // namespace sensors
}  // namespace ts
