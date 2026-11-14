#include "ble/BleInputServer.h"

#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <LittleFS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "Config.h"
#include "core/AppController.h"
#include "input/InputEvent.h"
#include "storage/StorageManager.h"
#include "storage/TrackStorage.h"
#include "utils/Logger.h"

namespace ts {
namespace ble {
namespace {

constexpr const char* kTag = "BLE";

// Random, fixed 128-bit UUIDs for this project only - see BleInputServer.h.
constexpr const char* kServiceUuid = "c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0001";
constexpr const char* kControlUuid = "c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0002";
constexpr const char* kTextUuid    = "c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0003";
constexpr const char* kTracksUuid  = "c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0004";
constexpr const char* kScriptUuid  = "c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0005";

// Keeps the encoded list comfortably inside the 512-byte ATT value ceiling
// even at the longest track names: 8 * (10 + 1 + 20 + 1 + 10 + 1 + 10 + 1)
// = 432 bytes. A phone wanting the full archive still has the device's own
// Percorsi screen; this is a quick list-and-tidy-up view, not a browser.
constexpr uint8_t  kMaxTracksOverBle  = 8;
constexpr size_t   kMaxTrackNameOverBle = 20;

constexpr uint32_t kLockTimeoutMs = 50;

SemaphoreHandle_t asSem(void* p) {
    return static_cast<SemaphoreHandle_t>(p);
}

/// One byte -> one InputEvent, injected straight into the same queue the
/// physical buttons feed. Unrecognised bytes are ignored rather than
/// asserted on: a stray byte from a flaky phone-side Bluetooth stack should
/// never be able to wedge the firmware.
void injectButton(char code) {
    input::InputEvent event;
    event.combo       = input::Combo::None;
    event.timestampMs = millis();
    event.repeatIndex = 0;

    switch (code) {
        case 'U': event.button = input::Button::Up;    event.type = input::EventType::ShortPress; break;
        case 'u': event.button = input::Button::Up;    event.type = input::EventType::LongPress;  event.heldMs = 800; break;
        case 'D': event.button = input::Button::Down;  event.type = input::EventType::ShortPress; break;
        case 'd': event.button = input::Button::Down;  event.type = input::EventType::LongPress;  event.heldMs = 800; break;
        case 'L': event.button = input::Button::Left;  event.type = input::EventType::ShortPress; break;
        case 'l': event.button = input::Button::Left;  event.type = input::EventType::LongPress;  event.heldMs = 800; break;
        case 'R': event.button = input::Button::Right; event.type = input::EventType::ShortPress; break;
        case 'r': event.button = input::Button::Right; event.type = input::EventType::LongPress;  event.heldMs = 800; break;
        case 'O': event.button = input::Button::Ok;    event.type = input::EventType::ShortPress; break;
        case 'o': event.button = input::Button::Ok;    event.type = input::EventType::LongPress;  event.heldMs = 800; break;
        default:
            return;   // 'A'/'C' (keyboard accept/cancel) are handled by the caller
    }
    core::AppController::injectInputEvent(event);
}

}  // namespace

// -----------------------------------------------------------------------------
// Callback glue - these run on the Bluedroid host task, never on our own.
// -----------------------------------------------------------------------------

class BleServerCallbacksImpl : public BLEServerCallbacks {
public:
    explicit BleServerCallbacksImpl(BleInputServer* owner) : owner_(owner) {}

    void onConnect(BLEServer* /*pServer*/) override {
        if (owner_->lock()) {
            owner_->connected_    = true;
            owner_->tracksDirty_  = true;  // rebuilt by the next tick(), not here
            owner_->unlock();
        }
        TS_LOGI(kTag, "phone connected");
    }

    void onDisconnect(BLEServer* pServer) override {
        if (owner_->lock()) {
            owner_->connected_ = false;
            owner_->unlock();
        }
        TS_LOGI(kTag, "phone disconnected, resuming advertising");
        // The library stops advertising on disconnect; without this restart
        // the phone could never reconnect without a device reboot.
        pServer->startAdvertising();
    }

private:
    BleInputServer* owner_;
};

class BleControlCallbacksImpl : public BLECharacteristicCallbacks {
public:
    explicit BleControlCallbacksImpl(BleInputServer* owner) : owner_(owner) {}

    void onWrite(BLECharacteristic* characteristic) override {
        const std::string value = characteristic->getValue();
        if (value.empty()) {
            return;
        }
        const char code = value[0];
        if (code == 'A') {
            if (owner_->lock()) {
                owner_->acceptPending_ = true;
                owner_->unlock();
            }
            return;
        }
        if (code == 'C') {
            if (owner_->lock()) {
                owner_->cancelPending_ = true;
                owner_->unlock();
            }
            return;
        }
        injectButton(code);
    }

private:
    BleInputServer* owner_;
};

class BleTextCallbacksImpl : public BLECharacteristicCallbacks {
public:
    explicit BleTextCallbacksImpl(BleInputServer* owner) : owner_(owner) {}

    void onWrite(BLECharacteristic* characteristic) override {
        const std::string value = characteristic->getValue();
        if (!owner_->lock()) {
            return;
        }
        std::strncpy(owner_->kbPendingEdit_, value.c_str(), sizeof(owner_->kbPendingEdit_) - 1);
        owner_->kbPendingEdit_[sizeof(owner_->kbPendingEdit_) - 1] = '\0';
        owner_->editPending_ = true;
        owner_->unlock();
    }

private:
    BleInputServer* owner_;
};

/// onRead() is deliberately NOT overridden here - the library default just
/// serves the characteristic's already-set value, which is exactly what is
/// wanted. Computing the list live used to happen here, straight into a
/// stack-local TrackInfo array plus a storage::TrackStorage call, all on
/// Bluedroid's own BTC_TASK - which crashed ("Stack canary watchpoint
/// triggered (BTC_TASK)") the first real phone read, because that task's
/// stack is sized for short protocol handling, not a LittleFS directory
/// walk. See BleInputServer::tick() for where that work actually happens
/// now, and the file comment for the full story.
class BleTracksCallbacksImpl : public BLECharacteristicCallbacks {
public:
    explicit BleTracksCallbacksImpl(BleInputServer* owner) : owner_(owner) {}

    void onWrite(BLECharacteristic* characteristic) override {
        // Protocol: "D" followed by a decimal track id. Anything else -
        // truncated write, a stray byte, a future command this firmware
        // does not know yet - is ignored rather than acted on halfway.
        // Only ever records which id to delete; tick() does the delete
        // itself, on a task with room on its stack for it.
        const std::string value = characteristic->getValue();
        if (value.size() < 2 || value[0] != 'D') {
            return;
        }
        const uint32_t id = static_cast<uint32_t>(std::strtoul(value.c_str() + 1, nullptr, 10));
        if (id == 0 || !owner_->lock()) {
            return;
        }
        owner_->pendingDeleteTrackId_ = id;
        owner_->trackDeletePending_   = true;
        owner_->unlock();
    }

private:
    BleInputServer* owner_;
};

/// See BleInputServer.h's SCRIPT entry and SCRIPTING.md "Loading a script
/// over BLE" for the full protocol this implements. One command byte per
/// write, everything after it is payload:
///
///   'C' + bytes   append bytes to the in-progress upload
///   'E' + bytes   append bytes (may be empty), then commit the whole
///                 accumulated script - tick() picks it up from there
///   'R'           discard the in-progress upload without committing
///
/// A short script that fits in one write is just a single 'E' + the whole
/// script - the chunking only matters once a script is longer than the
/// negotiated ATT MTU allows in one write, which "E" alone cannot tell
/// apart from "the whole thing", so there is no separate 'B'egin: the
/// accumulator is implicitly empty until the first 'C' or 'E' after the
/// previous commit (or an 'R').
class BleScriptCallbacksImpl : public BLECharacteristicCallbacks {
public:
    explicit BleScriptCallbacksImpl(BleInputServer* owner) : owner_(owner) {}

    void onWrite(BLECharacteristic* characteristic) override {
        const std::string value = characteristic->getValue();
        if (value.empty() || !owner_->lock()) {
            return;
        }

        const char command = value[0];
        switch (command) {
            case 'C':
            case 'E': {
                // Total-size ceiling enforced while accumulating, not just
                // at the end - a client sending gigabytes of 'C' chunks
                // cannot grow scriptAccum_ without bound.
                const size_t room = (owner_->scriptAccum_.size() < config::SCRIPT_MAX_BYTES)
                                        ? config::SCRIPT_MAX_BYTES - owner_->scriptAccum_.size()
                                        : 0;
                const size_t take = std::min(value.size() - 1, room);
                owner_->scriptAccum_.append(value, 1, take);

                if (command == 'E') {
                    owner_->scriptCommitted_ = std::move(owner_->scriptAccum_);
                    owner_->scriptAccum_.clear();
                    owner_->scriptPending_ = true;
                }
                break;
            }
            case 'R':
                owner_->scriptAccum_.clear();
                break;
            default:
                // Unrecognised command byte - ignored rather than acted on
                // halfway, same as TRACKS's own unknown-write handling.
                break;
        }
        owner_->unlock();
    }

private:
    BleInputServer* owner_;
};

// -----------------------------------------------------------------------------
// BleInputServer
// -----------------------------------------------------------------------------

BleInputServer& BleInputServer::instance() {
    static BleInputServer inst;
    return inst;
}

bool BleInputServer::lock() const {
    if (mutex_ == nullptr) {
        return false;
    }
    return xSemaphoreTake(asSem(mutex_), pdMS_TO_TICKS(kLockTimeoutMs)) == pdTRUE;
}

void BleInputServer::unlock() const {
    if (mutex_ != nullptr) {
        xSemaphoreGive(asSem(mutex_));
    }
}

void BleInputServer::begin() {
    mutex_ = xSemaphoreCreateMutex();
    if (mutex_ == nullptr) {
        TS_LOGE(kTag, "mutex allocation failed - BLE input stays off");
        return;
    }

    BLEDevice::init(config::BLE_DEVICE_NAME);

    auto* server = BLEDevice::createServer();
    server->setCallbacks(new BleServerCallbacksImpl(this));
    server_ = server;

    BLEService* service = server->createService(kServiceUuid);

    auto* control = service->createCharacteristic(
        kControlUuid, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
    control->setCallbacks(new BleControlCallbacksImpl(this));
    controlChar_ = control;

    auto* text = service->createCharacteristic(kTextUuid,
                                                BLECharacteristic::PROPERTY_READ |
                                                    BLECharacteristic::PROPERTY_WRITE |
                                                    BLECharacteristic::PROPERTY_NOTIFY);
    text->addDescriptor(new BLE2902());
    text->setCallbacks(new BleTextCallbacksImpl(this));
    textChar_ = text;

    auto* tracks = service->createCharacteristic(
        kTracksUuid, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_WRITE);
    tracks->setCallbacks(new BleTracksCallbacksImpl(this));
    tracksChar_ = tracks;

    auto* script = service->createCharacteristic(kScriptUuid, BLECharacteristic::PROPERTY_WRITE);
    script->setCallbacks(new BleScriptCallbacksImpl(this));
    scriptChar_ = script;

    service->start();

    BLEAdvertising* advertising = BLEDevice::getAdvertising();
    advertising->addServiceUUID(kServiceUuid);
    // Deliberately false: this library's start() sets include_name on the
    // *primary* advertising packet to !scanResponse, so leaving scan
    // response on would push the device name into a second packet that not
    // every scanner reliably requests or merges in time. With this false,
    // the name rides in the one packet every scanner always sees.
    advertising->setScanResponse(false);
    BLEDevice::startAdvertising();

    TS_LOGI(kTag, "advertising as \"%s\"", config::BLE_DEVICE_NAME);
}

bool BleInputServer::isConnected() const {
    if (!lock()) {
        return false;
    }
    const bool c = connected_;
    unlock();
    return c;
}

void BleInputServer::publishText(const char* text) {
    if (textChar_ == nullptr || !lock()) {
        return;
    }
    std::strncpy(kbText_, text != nullptr ? text : "", sizeof(kbText_) - 1);
    kbText_[sizeof(kbText_) - 1] = '\0';
    const bool connected = connected_;
    char copy[sizeof(kbText_)];
    std::strcpy(copy, kbText_);
    unlock();

    auto* characteristic = static_cast<BLECharacteristic*>(textChar_);
    characteristic->setValue(reinterpret_cast<uint8_t*>(copy), std::strlen(copy));
    if (connected) {
        characteristic->notify();
    }
}

bool BleInputServer::takeTextEdit(char* outText, size_t outSize) {
    if (!lock()) {
        return false;
    }
    const bool pending = editPending_;
    if (pending) {
        editPending_ = false;
        if (outText != nullptr && outSize > 0) {
            std::strncpy(outText, kbPendingEdit_, outSize - 1);
            outText[outSize - 1] = '\0';
        }
    }
    unlock();
    return pending;
}

bool BleInputServer::takeAccept() {
    if (!lock()) {
        return false;
    }
    const bool pending = acceptPending_;
    acceptPending_     = false;
    unlock();
    return pending;
}

bool BleInputServer::takeCancel() {
    if (!lock()) {
        return false;
    }
    const bool pending = cancelPending_;
    cancelPending_      = false;
    unlock();
    return pending;
}

void BleInputServer::markTracksDirty() {
    if (!lock()) {
        return;
    }
    tracksDirty_ = true;
    unlock();
}

void BleInputServer::tick() {
    uint32_t    deleteId     = 0;
    bool        doDelete     = false;
    bool        needsRefresh = false;
    bool        doSaveScript = false;
    std::string scriptToSave;

    if (lock()) {
        if (trackDeletePending_) {
            deleteId           = pendingDeleteTrackId_;
            doDelete            = true;
            trackDeletePending_ = false;
        }
        if (tracksDirty_) {
            needsRefresh = true;
            tracksDirty_ = false;
        }
        if (scriptPending_) {
            // Moved out while still locked - the write itself (and the
            // string's own memory) is handled below, unlocked, so a slow
            // flash write can never hold up a concurrent BLE callback
            // waiting on this same short-timeout mutex.
            scriptToSave   = std::move(scriptCommitted_);
            scriptCommitted_.clear();
            doSaveScript   = true;
            scriptPending_ = false;
        }
        unlock();
    }

    if (doDelete) {
        if (storage::TrackStorage::instance().deleteTrack(deleteId)) {
            TS_LOGI(kTag, "track %lu deleted over BLE", static_cast<unsigned long>(deleteId));
        } else {
            TS_LOGW(kTag, "BLE delete request for track %lu failed",
                    static_cast<unsigned long>(deleteId));
        }
        needsRefresh = true;
    }

    if (needsRefresh) {
        refreshTracks();
    }

    if (doSaveScript) {
        saveScriptPending(scriptToSave);
    }
}

void BleInputServer::saveScriptPending(const std::string& script) {
    storage::StorageManager::Lock lock;
    if (!lock.held()) {
        TS_LOGW(kTag, "script received over BLE but storage is busy - dropped");
        return;
    }

    File f = LittleFS.open(config::PATH_SCRIPT, "w");
    if (!f) {
        TS_LOGE(kTag, "cannot open %s to save script", config::PATH_SCRIPT);
        return;
    }
    f.write(reinterpret_cast<const uint8_t*>(script.data()), script.size());
    f.close();
    TS_LOGI(kTag, "script saved over BLE (%u bytes)", static_cast<unsigned>(script.size()));
}

void BleInputServer::refreshTracks() {
    if (tracksChar_ == nullptr) {
        return;
    }

    storage::TrackInfo infos[kMaxTracksOverBle];
    const uint8_t count =
        storage::TrackStorage::instance().listTracks(infos, kMaxTracksOverBle);

    std::string list;
    for (uint8_t i = 0; i < count; ++i) {
        char nameBuf[kMaxTrackNameOverBle + 1];
        std::strncpy(nameBuf, infos[i].name, kMaxTrackNameOverBle);
        nameBuf[kMaxTrackNameOverBle] = '\0';
        // Line-based protocol: a stray tab or newline in a user-typed name
        // would corrupt the next field or the next track's line.
        for (char* p = nameBuf; *p != '\0'; ++p) {
            if (*p == '\t' || *p == '\n') {
                *p = ' ';
            }
        }

        char line[96];
        std::snprintf(line, sizeof(line), "%lu\t%s\t%lu\t%.0f\n",
                      static_cast<unsigned long>(infos[i].id), nameBuf,
                      static_cast<unsigned long>(infos[i].durationSec),
                      static_cast<double>(infos[i].distanceM));
        list += line;
    }
    static_cast<BLECharacteristic*>(tracksChar_)->setValue(list);
}

}  // namespace ble
}  // namespace ts
