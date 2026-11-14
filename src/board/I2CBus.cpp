#include "board/I2CBus.h"

#include <Arduino.h>
#include <Wire.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "Config.h"
#include "utils/Logger.h"

namespace ts {
namespace hw {
namespace {

constexpr const char* kTag = "I2C";

/// Wire.endTransmission() return codes.
constexpr uint8_t kWireOk           = 0;
constexpr uint8_t kWireAddressNack  = 2;
constexpr uint8_t kWireDataNack     = 3;

SemaphoreHandle_t asSem(void* p) {
    return static_cast<SemaphoreHandle_t>(p);
}

}  // namespace

I2CBus& I2CBus::instance() {
    static I2CBus bus;
    return bus;
}

bool I2CBus::begin(int sdaPin, int sclPin, uint32_t frequencyHz) {
    if (ready_) {
        return true;
    }
    if (mutex_ == nullptr) {
        mutex_ = xSemaphoreCreateMutex();
        if (mutex_ == nullptr) {
            TS_LOGE(kTag, "mutex allocation failed");
            return false;
        }
    }

    if (!Wire.begin(sdaPin, sclPin, frequencyHz)) {
        TS_LOGE(kTag, "Wire.begin failed on SDA=%d SCL=%d", sdaPin, sclPin);
        return false;
    }
    // Bound the driver's own wait so a stuck slave holding SDA low cannot hang
    // a task forever; the transaction fails and the caller retries.
    Wire.setTimeOut(50);

    ready_ = true;
    TS_LOGI(kTag, "bus up: SDA=%d SCL=%d %lu Hz", sdaPin, sclPin,
            static_cast<unsigned long>(frequencyHz));
    return true;
}

bool I2CBus::takeMutex(uint32_t timeoutMs) {
    if (mutex_ == nullptr) {
        return false;
    }
    const uint32_t ms = (timeoutMs == 0) ? config::I2C_MUTEX_TIMEOUT_MS : timeoutMs;
    return xSemaphoreTake(asSem(mutex_), pdMS_TO_TICKS(ms)) == pdTRUE;
}

void I2CBus::giveMutex() {
    if (mutex_ != nullptr) {
        xSemaphoreGive(asSem(mutex_));
    }
}

I2CResult I2CBus::readLocked(uint8_t address, uint8_t reg, uint8_t* buffer,
                             size_t length) {
    Wire.beginTransmission(address);
    Wire.write(reg);
    // endTransmission(false) issues a repeated START instead of a STOP, which
    // is what both the BME280 and the MPU6050 expect for a register read.
    const uint8_t status = Wire.endTransmission(false);
    if (status != kWireOk) {
        return (status == kWireAddressNack) ? I2CResult::NoAck : I2CResult::DataError;
    }

    const size_t got = Wire.requestFrom(address, static_cast<uint8_t>(length));
    if (got != length) {
        return I2CResult::DataError;
    }
    for (size_t i = 0; i < length; ++i) {
        buffer[i] = static_cast<uint8_t>(Wire.read());
    }
    return I2CResult::Ok;
}

I2CResult I2CBus::writeLocked(uint8_t address, uint8_t reg, const uint8_t* data,
                              size_t length) {
    Wire.beginTransmission(address);
    Wire.write(reg);
    if (data != nullptr && length > 0) {
        Wire.write(data, length);
    }
    const uint8_t status = Wire.endTransmission(true);
    switch (status) {
        case kWireOk:          return I2CResult::Ok;
        case kWireAddressNack: return I2CResult::NoAck;
        case kWireDataNack:    return I2CResult::DataError;
        default:               return I2CResult::DataError;
    }
}

I2CResult I2CBus::readRegisters(uint8_t address, uint8_t reg, uint8_t* buffer,
                                size_t length) {
    if (!ready_) {
        return I2CResult::NotInitialised;
    }
    if (buffer == nullptr || length == 0) {
        return I2CResult::DataError;
    }
    if (!takeMutex(0)) {
        ++errorCount_;
        return I2CResult::Timeout;
    }

    I2CResult result = I2CResult::DataError;
    for (uint8_t attempt = 0; attempt < config::I2C_MAX_RETRIES; ++attempt) {
        result = readLocked(address, reg, buffer, length);
        if (result == I2CResult::Ok) {
            break;
        }
    }

    giveMutex();
    if (result != I2CResult::Ok) {
        ++errorCount_;
    }
    return result;
}

I2CResult I2CBus::readRegister(uint8_t address, uint8_t reg, uint8_t& value) {
    return readRegisters(address, reg, &value, 1);
}

I2CResult I2CBus::writeRegisters(uint8_t address, uint8_t reg, const uint8_t* data,
                                 size_t length) {
    if (!ready_) {
        return I2CResult::NotInitialised;
    }
    if (!takeMutex(0)) {
        ++errorCount_;
        return I2CResult::Timeout;
    }

    I2CResult result = I2CResult::DataError;
    for (uint8_t attempt = 0; attempt < config::I2C_MAX_RETRIES; ++attempt) {
        result = writeLocked(address, reg, data, length);
        if (result == I2CResult::Ok) {
            break;
        }
    }

    giveMutex();
    if (result != I2CResult::Ok) {
        ++errorCount_;
    }
    return result;
}

I2CResult I2CBus::writeRegister(uint8_t address, uint8_t reg, uint8_t value) {
    return writeRegisters(address, reg, &value, 1);
}

bool I2CBus::probe(uint8_t address) {
    if (!ready_) {
        return false;
    }
    if (!takeMutex(0)) {
        return false;
    }
    Wire.beginTransmission(address);
    const bool ok = (Wire.endTransmission(true) == kWireOk);
    giveMutex();
    return ok;
}

uint8_t I2CBus::scan(uint8_t* outAddresses, uint8_t maxAddresses) {
    if (!ready_) {
        return 0;
    }
    uint8_t found = 0;
    // 0x00-0x07 and 0x78-0x7F are reserved by the I2C specification.
    for (uint8_t addr = 0x08; addr <= 0x77; ++addr) {
        if (!probe(addr)) {
            continue;
        }
        if (outAddresses != nullptr && found < maxAddresses) {
            outAddresses[found] = addr;
        }
        ++found;
    }
    return found;
}

const char* I2CBus::resultName(I2CResult r) {
    switch (r) {
        case I2CResult::Ok:             return "OK";
        case I2CResult::Timeout:        return "TIMEOUT";
        case I2CResult::NoAck:          return "NO-ACK";
        case I2CResult::DataError:      return "DATA-ERR";
        case I2CResult::NotInitialised: return "NO-INIT";
        default:                        return "?";
    }
}

// -----------------------------------------------------------------------------
// Lock
// -----------------------------------------------------------------------------

I2CBus::Lock::Lock(I2CBus& bus, uint32_t timeoutMs) : bus_(bus), held_(false) {
    held_ = bus_.takeMutex(timeoutMs);
}

I2CBus::Lock::~Lock() {
    if (held_) {
        bus_.giveMutex();
    }
}

}  // namespace hw
}  // namespace ts
