/**
 * @file I2CBus.h
 * @brief Mutex-protected wrapper around the shared I2C bus.
 *
 * The BME280 and the MPU6050 sit on the same two wires but are read by two
 * different FreeRTOS tasks at very different rates (2 Hz and 100 Hz). Without
 * serialisation the two transactions would interleave and corrupt each other:
 * a register address written by one task followed by a read issued by the
 * other returns the wrong register, silently.
 *
 * Every method here takes the mutex for the whole transaction. For sequences
 * that must be atomic across several calls (read-modify-write of a config
 * register) use the Lock RAII helper instead.
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace ts {
namespace hw {

/// Outcome of a bus transaction. Mapped from the Arduino Wire error codes.
enum class I2CResult : uint8_t {
    Ok = 0,
    Timeout,        ///< Could not acquire the bus mutex in time.
    NoAck,          ///< Device did not acknowledge its address.
    DataError,      ///< NACK on data, or short read.
    NotInitialised, ///< begin() has not been called.
};

/// Singleton: there is exactly one physical bus on this board.
class I2CBus {
public:
    static I2CBus& instance();

    /// Configure and start the bus. Idempotent.
    bool begin(int sdaPin, int sclPin, uint32_t frequencyHz);

    bool isReady() const { return ready_; }

    /// True if a device acknowledges at @p address.
    bool probe(uint8_t address);

    /// Read @p length bytes starting at @p reg.
    I2CResult readRegisters(uint8_t address, uint8_t reg, uint8_t* buffer, size_t length);

    /// Read a single register into @p value.
    I2CResult readRegister(uint8_t address, uint8_t reg, uint8_t& value);

    /// Write a single register.
    I2CResult writeRegister(uint8_t address, uint8_t reg, uint8_t value);

    /// Write @p length bytes starting at @p reg.
    I2CResult writeRegisters(uint8_t address, uint8_t reg, const uint8_t* data, size_t length);

    /**
     * @brief Enumerate every responding address in the 0x08..0x77 range.
     * @param outAddresses Receives the addresses found; may be null to count only.
     * @param maxAddresses Capacity of @p outAddresses.
     * @return Number of devices found (may exceed @p maxAddresses).
     */
    uint8_t scan(uint8_t* outAddresses, uint8_t maxAddresses);

    /// Total transactions that ended in an error since boot.
    uint32_t errorCount() const { return errorCount_; }
    void     resetErrorCount() { errorCount_ = 0; }

    /**
     * @brief RAII bus lock for multi-transaction atomic sequences.
     *
     * @code
     *   I2CBus::Lock lock(bus);
     *   if (lock.held()) { ... several transactions ... }
     * @endcode
     * Nothing is unlocked twice and nothing leaks if a branch returns early.
     */
    class Lock {
    public:
        explicit Lock(I2CBus& bus, uint32_t timeoutMs = 0);
        ~Lock();
        Lock(const Lock&)            = delete;
        Lock& operator=(const Lock&) = delete;
        bool held() const { return held_; }

    private:
        I2CBus& bus_;
        bool    held_;
    };

    /// Human-readable result, for logs and the diagnostics screen.
    static const char* resultName(I2CResult r);

private:
    I2CBus() = default;

    bool takeMutex(uint32_t timeoutMs);
    void giveMutex();

    /// Unlocked transaction bodies; callers must already hold the mutex.
    I2CResult readLocked(uint8_t address, uint8_t reg, uint8_t* buffer, size_t length);
    I2CResult writeLocked(uint8_t address, uint8_t reg, const uint8_t* data, size_t length);

    void* mutex_ = nullptr;   ///< SemaphoreHandle_t, kept opaque in the header.
    bool  ready_ = false;
    uint32_t errorCount_ = 0;
};

}  // namespace hw
}  // namespace ts
