// ==========================================================================
//  PommAI -- BLE Task (Bluetooth Low Energy Connectivity)
// ==========================================================================

#include "ble_task.h"
// NimBLE rather than the core's Bluedroid: it leaves room in RAM for the network
// and web server tasks to start at all.
#include <NimBLEDevice.h>
#include <sys/time.h>

#include "gif_player.h"
#include "settings.h"
#include "app_state.h"
#include "display_task.h"
#include "time_manager.h"
#include <LittleFS.h>
#include <ArduinoJson.h>
#include "home_relay.h"
#include "reactions_api.h"
#include "auto_reactions.h"

// Standard Nordic UART Service (NUS) UUIDs
#define SERVICE_UUID           "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHARACTERISTIC_UUID_RX "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHARACTERISTIC_UUID_TX "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"

// Lumo Home Control BLE UUIDs (for Phone App on Desktop)
#define LUMO_SERVICE_UUID      "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define LUMO_CHAR_UUID         "beb5483e-36e1-4688-b7f5-ea07361b26a8"

static NimBLEServer         *pServer             = nullptr;
static NimBLECharacteristic *pTxCharacteristic   = nullptr;
static NimBLECharacteristic *pLumoCharacteristic = nullptr;
static volatile bool         deviceConnected     = false;   // someone is really using it

// After this board restarts, Windows reconnects on behalf of a page that no longer
// listens. Such a connection never subscribes or writes; it is dropped after a while.
#define UNUSED_CLIENT_MS  20000
#define CLIENT_CHECK_MS   2000
struct BleClient {
    uint16_t      handle;
    bool          open;
    bool          used;     // has subscribed or written
    unsigned long since;
};
static BleClient    _clients[CONFIG_BT_NIMBLE_MAX_CONNECTIONS];
static portMUX_TYPE _clientLock = portMUX_INITIALIZER_UNLOCKED;

// Buffer for receiving photo / camera frames (128x64 = 1024 bytes)
static uint8_t  _incomingPhotoBuf[1024];
static uint16_t _incomingPhotoOffset = 0;

// Dynamic QGIF receiving
static File   _incomingQgifFile;
static String _incomingQgifName = "";

// ESP32-C3 Super Mini onboard Blue LED pin (GPIO 8, Active LOW: LOW = ON, HIGH = OFF)
#define ONBOARD_BLUE_LED_PIN 8

void bleSetLed(bool on) {
    // Active LOW: LOW = ON, HIGH = OFF
    digitalWrite(ONBOARD_BLUE_LED_PIN, on ? LOW : HIGH);
}

// Send a reply that may not fit in one notification (the size limit depends on
// the phone). Goes out in pieces; the newline marks the end. The web pages rely
// on every piece but the last being exactly this long.
static void bleNotifyLong(const String &msg) {
    const size_t PIECE = 160;
    const String line = msg + "\n";
    for (size_t i = 0; i < line.length(); i += PIECE) {
        if (i > 0) vTaskDelay(pdMS_TO_TICKS(15));
        bleNotify(line.substring(i, i + PIECE));
    }
}

// Process received command string (from BLE or Serial)
static void handleCommand(const String &cmd) {
    String trimmed = cmd;
    trimmed.trim();
    if (trimmed.length() == 0) return;

    Serial.printf("[CMD] Received: %s\n", trimmed.c_str());

    String reactionReply;
    if (trimmed.startsWith("PLAY:")) {
        autoReactionsInteraction();
        String filename = trimmed.substring(5);
        filename.trim();
        if (filename.length() > 0) {
            if (!filename.endsWith(".qgif")) filename += ".qgif";
            if (LittleFS.exists("/" + filename)) {
                displayPlayAnimation(filename);
                bleNotify("OK:PLAY:" + filename);
                Serial.printf("[PLAY] Playing %s on OLED\n", filename.c_str());
            } else {
                Serial.printf("[PLAY] File not found on LittleFS: /%s\n", filename.c_str());
                bleNotify("ERR:NO_FILE:" + filename);
            }
        }
    } else if (reactionsCommand(trimmed, reactionReply)) {
        // REACT: / SERVO: / AUTO: -- see reactions_api.h
        Serial.println(reactionReply);
        bleNotifyLong(reactionReply);
    } else if (trimmed.startsWith("QGIF_START:")) {
        _incomingQgifName = trimmed.substring(11);
        _incomingQgifName.trim();
        if (!_incomingQgifName.endsWith(".qgif")) _incomingQgifName += ".qgif";
        if (_incomingQgifFile) _incomingQgifFile.close();
        _incomingQgifFile = LittleFS.open("/" + _incomingQgifName, "w");
        if (_incomingQgifFile) {
            Serial.printf("[QGIF] Receiving file: /%s\n", _incomingQgifName.c_str());
            bleNotify("OK:QGIF_READY");
        } else {
            Serial.printf("[QGIF] Failed to open /%s for write\n", _incomingQgifName.c_str());
            bleNotify("ERR:QGIF_OPEN_FAILED");
        }
    } else if (trimmed.startsWith("QGIF_DATA:")) {
        String hex = trimmed.substring(10);
        hex.trim();
        if (_incomingQgifFile) {
            uint8_t chunk[256];
            int count = 0;
            for (unsigned int i = 0; i + 1 < hex.length() && count < 256; i += 2) {
                char bChars[3] = { hex[i], hex[i + 1], '\0' };
                chunk[count++] = (uint8_t)strtol(bChars, NULL, 16);
            }
            if (count > 0) {
                _incomingQgifFile.write(chunk, count);
            }
        }
    } else if (trimmed.equalsIgnoreCase("QGIF_END")) {
        if (_incomingQgifFile) {
            _incomingQgifFile.close();
            Serial.printf("[QGIF] Saved /%s successfully! Playing on OLED...\n", _incomingQgifName.c_str());
            displayPlayAnimation(_incomingQgifName);
            bleNotify("OK:PLAY:" + _incomingQgifName);
        }
    } else if (trimmed.startsWith("PHOTO_START")) {
        _incomingPhotoOffset = 0;
        memset(_incomingPhotoBuf, 0, sizeof(_incomingPhotoBuf));
        bleNotify("OK:PHOTO_READY");
    } else if (trimmed.startsWith("PHOTO_DATA:")) {
        String hex = trimmed.substring(11);
        hex.trim();
        for (unsigned int i = 0; i + 1 < hex.length() && _incomingPhotoOffset < 1024; i += 2) {
            char bChars[3] = { hex[i], hex[i + 1], '\0' };
            _incomingPhotoBuf[_incomingPhotoOffset++] = (uint8_t)strtol(bChars, NULL, 16);
        }
    } else if (trimmed.equalsIgnoreCase("PHOTO_SHOW")) {
        displayShowPhoto(_incomingPhotoBuf, 0); // 0 = stay until dismissed
        bleNotify("OK:PHOTO_SHOWN");
    } else if (trimmed.startsWith("PHOTO_SAVE:")) {
        String filename = trimmed.substring(11);
        filename.trim();
        if (filename.length() == 0) filename = "photo";
        if (!filename.endsWith(".qgif")) filename += ".qgif";
        File f = LittleFS.open("/" + filename, "w");
        if (f) {
            // Write standard QGIF header (1 static frame, 128x64, 1000ms delay)
            uint8_t hdr[7] = {
                1,          // frame count = 1
                128, 0,     // width = 128 (uint16 LE)
                64, 0,      // height = 64 (uint16 LE)
                0xE8, 0x03  // delay = 1000ms (uint16 LE)
            };
            f.write(hdr, 7);
            f.write(_incomingPhotoBuf, 1024);
            f.close();
            Serial.printf("[PHOTO] Saved %s to LittleFS (%d bytes)\n", filename.c_str(), 1031);
            displayPlayAnimation(filename);
            bleNotify("OK:SAVED:" + filename);
        } else {
            bleNotify("ERR:SAVE_FAILED");
        }
    } else if (trimmed.startsWith("TIME:")) {
        String epochStr = trimmed.substring(5);
        epochStr.trim();
        long epoch = epochStr.toInt();
        if (epoch > 0) {
            struct timeval tv = { .tv_sec = (time_t)epoch, .tv_usec = 0 };
            settimeofday(&tv, NULL);
            Serial.printf("[CMD] Real-Time Clock updated to epoch: %ld\n", epoch);
            displayShowClock(25000); // Display clock on OLED for 25s with live ticking!
            bleNotify("OK:TIME");
        }
    } else if (trimmed.startsWith("TZ:")) {
        String tz = trimmed.substring(3);
        tz.trim();
        if (tz.length() > 0) {
            timeManagerSetTimezone(tz);
            saveSettings();
            displayShowClock(25000); // Re-render with new timezone
            bleNotify("OK:TZ:" + tz);
        }
    } else if (trimmed.startsWith("FMT24:")) {
        String fmt = trimmed.substring(6);
        fmt.trim();
        bool is24 = (fmt == "1" || fmt.equalsIgnoreCase("true"));
        setTimeFormat24h(is24);
        saveSettings();
        displayShowClock(25000); // Re-render with new 24h format
        bleNotify("OK:FMT24");
    } else if (trimmed.equalsIgnoreCase("CLOCK") || trimmed.startsWith("CLOCK:")) {
        setClockMode(true);
        saveSettings();
        displayShowClock(0); // 0 = indefinite / persistent always-on clock!
        bleNotify("OK:CLOCK");
    } else if (trimmed.equalsIgnoreCase("FACE") || trimmed.equalsIgnoreCase("STOP")) {
        setClockMode(false);
        saveSettings();
        displayShowRobotFace();
        bleNotify("OK:FACE");
    } else if (trimmed.startsWith("TIMER:") && trimmed.indexOf(':', 6) > 0) {
        homeRelayProcessCommand(trimmed);   // TIMER:<relay>:<seconds>
    } else if (trimmed.startsWith("TIMER:")) {
        uint32_t sec = trimmed.substring(6).toInt();
        if (sec > 0) {
            displayStartTimer(sec);
            bleNotify("OK:TIMER:" + String(sec));
        }
    } else if (trimmed.equalsIgnoreCase("TIMER_STOP") || trimmed.equalsIgnoreCase("STOP_TIMER")) {
        displayCancelTimer();
        bleNotify("OK:TIMER_STOPPED");
    } else if (trimmed.startsWith("NAV:") || trimmed.startsWith("NAV_") || trimmed.startsWith("MAPS:")) {
        int prefixLen = trimmed.startsWith("NAV:") ? 4 : (trimmed.startsWith("MAPS:") ? 5 : 4);
        String payload = trimmed.substring(prefixLen);
        payload.trim();
        if (payload.equalsIgnoreCase("STOP") || payload.equalsIgnoreCase("OFF") || payload.equalsIgnoreCase("EXIT")) {
            displayStopNavigation();
            bleNotify("OK:NAV_STOPPED");
            Serial.println("[NAV] Navigation stopped. Switched to Robot Face.");
        } else {
            // Check if format is NAV:<ICON>:<DISTANCE>:<STREET>
            int firstColon = payload.indexOf(':');
            if (firstColon == -1) {
                // Natural text single line, e.g. "Turn right in 250m on MG Road"
                displayShowNavigationNatural("", payload);
                bleNotify("OK:NAV");
                Serial.printf("[NAV] Natural text update: %s\n", payload.c_str());
            } else {
                String icon = payload.substring(0, firstColon);
                String dist = "";
                String street = "";
                int secondColon = payload.indexOf(':', firstColon + 1);
                if (secondColon == -1) {
                    dist = payload.substring(firstColon + 1);
                } else {
                    dist = payload.substring(firstColon + 1, secondColon);
                    street = payload.substring(secondColon + 1);
                }
                icon.trim(); dist.trim(); street.trim();
                displayShowNavigation(icon, dist, street);
                bleNotify("OK:NAV:" + icon);
                Serial.printf("[NAV] Update: Icon=%s, Dist=%s, Street=%s\n", icon.c_str(), dist.c_str(), street.c_str());
            }
        }
    } else if (trimmed.startsWith("{") && trimmed.endsWith("}")) {
        // JSON format (from companion app, web, or MacroDroid)
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, trimmed);
        if (!err) {
            if (doc.containsKey("nav") || doc.containsKey("directions") || doc.containsKey("turn") || doc.containsKey("icon")) {
                String icon = doc["icon"] | doc["turn"] | "STRAIGHT";
                String dist = doc["dist"] | doc["distance"] | "";
                String street = doc["street"] | doc["title"] | doc["road"] | "";
                String directions = doc["directions"] | "";
                if (directions.length() > 0 && dist.length() == 0) {
                    displayShowNavigationNatural(street, directions);
                } else {
                    displayShowNavigation(icon, dist, street);
                }
                bleNotify("OK:NAV_JSON");
                Serial.println("[NAV] JSON payload handled successfully");
            }
        }
    } else if (trimmed.equalsIgnoreCase("PING")) {
        bleNotify("PONG:PommAI");
    } else if (trimmed.equalsIgnoreCase("MEM")) {
        // Free memory, and how much of each task's stack has never been used
        String mem = "MEM:FREE=" + String(ESP.getFreeHeap()) + ";LOWEST=" + String(ESP.getMinFreeHeap()) +
                     ";LARGEST=" + String(ESP.getMaxAllocHeap());
        Serial.println(mem);
        UBaseType_t count = uxTaskGetNumberOfTasks() + 4;
        TaskStatus_t *tasks = (TaskStatus_t *)malloc(count * sizeof(TaskStatus_t));
        if (tasks) {
            count = uxTaskGetSystemState(tasks, count, NULL);
            for (UBaseType_t i = 0; i < count; i++) {
                Serial.printf("MEM:TASK=%s;UNUSED_STACK=%u\n", tasks[i].pcTaskName, (unsigned)tasks[i].usStackHighWaterMark);
            }
            free(tasks);
        }
        bleNotify(mem);
    } else if (trimmed.equalsIgnoreCase("INFO")) {
        String info = "INFO:NAME=PommAI;ID=" + getDeviceId() + ";VER=1.0.0";
        // For finding power and memory problems. RESET is esp_reset_reason(): 1 = power on, 9 = brownout
        info += ";UP=" + String(millis() / 1000) + ";RESET=" + String((int)esp_reset_reason()) +
                ";HEAP=" + String(ESP.getFreeHeap()) + ";MINHEAP=" + String(ESP.getMinFreeHeap());
        Serial.println(info);
        bleNotify(info);
    } else {
        // Relay & Home Control commands (R1:1, R1:0, R2:1, etc.)
        homeRelayProcessCommand(trimmed);
    }
}

static void checkClients();

// Background FreeRTOS task to receive commands over USB-C Serial, and to look after Bluetooth
static void serialCommandTask(void *param) {
    (void)param;
    String line = "";
    for (;;) {
        while (Serial.available()) {
            char c = (char)Serial.read();
            if (c == '\n' || c == '\r') {
                if (line.length() > 0) {
                    handleCommand(line);
                    line = "";
                }
            } else {
                line += c;
                if (line.length() > 1024) line = "";
            }
        }
        checkClients();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

static void clientOpened(uint16_t handle) {
    portENTER_CRITICAL(&_clientLock);
    for (BleClient &c : _clients) {
        if (!c.open) {
            c = { handle, true, false, millis() };
            break;
        }
    }
    portEXIT_CRITICAL(&_clientLock);
}

static void clientClosed(uint16_t handle) {
    bool anyUsed = false;
    portENTER_CRITICAL(&_clientLock);
    for (BleClient &c : _clients) {
        if (c.open && c.handle == handle) c.open = false;
        if (c.open && c.used) anyUsed = true;
    }
    portEXIT_CRITICAL(&_clientLock);
    deviceConnected = anyUsed;
    bleSetLed(anyUsed);
}

// The first sign that a client is really there
static void clientUsed(uint16_t handle) {
    bool first = false;
    portENTER_CRITICAL(&_clientLock);
    for (BleClient &c : _clients) {
        if (c.open && c.handle == handle && !c.used) {
            c.used = true;
            first  = true;
        }
    }
    portEXIT_CRITICAL(&_clientLock);
    if (!first) return;
    // Ask for a connection event every 15 to 30 ms, so that a command reaches the
    // robot quickly. The computer or phone may choose otherwise.
    if (pServer) pServer->updateConnParams(handle, 12, 24, 0, 400);
    const bool wasConnected = deviceConnected;
    deviceConnected = true;
    bleSetLed(true); // Blue LED turns solid ON when connected!
    Serial.println("[BLE] Client connected to PommAI! Blue LED turned ON.");
    // Dismiss the Wi-Fi setup QR code; any other screen stays as it is.
    if (!wasConnected && getDisplayState() == WIFI_SETUP) displayShowRobotFace();
}

// Drops clients that never did anything, and keeps the robot findable
static void checkClients() {
    static unsigned long last = 0;
    const unsigned long now = millis();
    if (now - last < CLIENT_CHECK_MS || !pServer) return;
    last = now;

    for (BleClient &c : _clients) {
        portENTER_CRITICAL(&_clientLock);
        const bool drop = c.open && !c.used && now - c.since > UNUSED_CLIENT_MS;
        const uint16_t handle = c.handle;
        if (drop) c.since = now;   // try again later if this does not close it
        portEXIT_CRITICAL(&_clientLock);
        if (drop) {
            Serial.println("[BLE] Dropping a connection that nobody is using");
            pServer->disconnect(handle);
        }
    }
    if (pServer->getConnectedCount() < CONFIG_BT_NIMBLE_MAX_CONNECTIONS &&
        !NimBLEDevice::getAdvertising()->isAdvertising()) {
        NimBLEDevice::startAdvertising();
    }
}

class ServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer *server, NimBLEConnInfo &info) override {
        clientOpened(info.getConnHandle());
        NimBLEDevice::startAdvertising();   // stay findable for another device
    }

    void onDisconnect(NimBLEServer *server, NimBLEConnInfo &info, int reason) override {
        clientClosed(info.getConnHandle());
        Serial.println("[BLE] Client disconnected from PommAI.");
        NimBLEDevice::startAdvertising();
    }
};

class TxCallbacks : public NimBLECharacteristicCallbacks {
    void onSubscribe(NimBLECharacteristic *pCharacteristic, NimBLEConnInfo &info, uint16_t subValue) override {
        if (subValue > 0) clientUsed(info.getConnHandle());
    }
};

class RxCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic *pCharacteristic, NimBLEConnInfo &info) override {
        clientUsed(info.getConnHandle());
        NimBLEAttValue value = pCharacteristic->getValue();
        String rxValue((const char *)value.data(), value.length());
        if (rxValue.length() > 0) {
            handleCommand(rxValue);
        }
    }
};

class LumoRxCallbacks : public TxCallbacks {
    void onWrite(NimBLECharacteristic *pChar, NimBLEConnInfo &info) override {
        clientUsed(info.getConnHandle());
        NimBLEAttValue value = pChar->getValue();
        if (value.length() > 0) {
            homeRelayProcessBinary(value.data(), value.length());
            String status = homeRelayGetStatusString();
            pChar->setValue((const uint8_t *)status.c_str(), status.length());
            pChar->notify();
        }
    }
};

void bleInit() {
    Serial.println("[BLE] Initializing Bluetooth Low Energy as 'YUYK'...");

    // 0. Configure onboard Blue LED (GPIO 8)
    pinMode(ONBOARD_BLUE_LED_PIN, OUTPUT);
    // Two quick blinks to indicate BLE ready
    bleSetLed(true);
    delay(80);
    bleSetLed(false);
    delay(80);
    bleSetLed(true);
    delay(80);
    bleSetLed(false);

    // 1. Initialize BLE with name "YUYK"
    NimBLEDevice::init("YUYK");
    NimBLEDevice::setMTU(517);

    // 2. Create BLE Server
    pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(new ServerCallbacks());

    // 3. Create Nordic UART Service (NUS)
    NimBLEService *pService = pServer->createService(SERVICE_UUID);

    // 4. Create TX Characteristic (Notify to Web Browser)
    pTxCharacteristic = pService->createCharacteristic(
        CHARACTERISTIC_UUID_TX,
        NIMBLE_PROPERTY::NOTIFY
    );
    pTxCharacteristic->setCallbacks(new TxCallbacks());

    // 5. Create RX Characteristic (Write from Web Browser)
    NimBLECharacteristic *pRxCharacteristic = pService->createCharacteristic(
        CHARACTERISTIC_UUID_RX,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
    );
    pRxCharacteristic->setCallbacks(new RxCallbacks());
    pService->start();

    // 6. Create Lumo Home Control BLE Service (Phone App)
    NimBLEService *pLumoService = pServer->createService(LUMO_SERVICE_UUID);
    pLumoCharacteristic = pLumoService->createCharacteristic(
        LUMO_CHAR_UUID,
        NIMBLE_PROPERTY::READ     |
        NIMBLE_PROPERTY::WRITE    |
        NIMBLE_PROPERTY::WRITE_NR |
        NIMBLE_PROPERTY::NOTIFY   |
        NIMBLE_PROPERTY::INDICATE
    );
    pLumoCharacteristic->setCallbacks(new LumoRxCallbacks());
    String relayStatus = homeRelayGetStatusString();
    pLumoCharacteristic->setValue((const uint8_t *)relayStatus.c_str(), relayStatus.length());
    pLumoService->start();

    // 7. Start Advertising with explicit complete local name in both Adv and Scan response
    NimBLEAdvertising *pAdvertising = NimBLEDevice::getAdvertising();

    NimBLEAdvertisementData advData;
    advData.setFlags(0x06); // General Discoverable Mode, BR/EDR Not Supported
    advData.setName("YUYK");
    advData.setCompleteServices(NimBLEUUID(SERVICE_UUID));
    pAdvertising->setAdvertisementData(advData);

    NimBLEAdvertisementData scanData;
    scanData.setName("YUYK");
    pAdvertising->setScanResponseData(scanData);

    pAdvertising->enableScanResponse(true);
    NimBLEDevice::startAdvertising();

    Serial.println("[BLE] YUYK Bluetooth is now advertising as 'YUYK'!");

    // 8. Start background Serial command listener (for USB-C Web Serial)
    if (xTaskCreate(serialCommandTask, "serial_cmd", 4096, NULL, 1, NULL) != pdPASS) {
        Serial.println("[BOOT] serial_cmd task did not start: out of memory");
    }
}

bool bleIsConnected() {
    return deviceConnected;
}

void bleNotify(const String &msg) {
    if (deviceConnected && pTxCharacteristic != nullptr) {
        pTxCharacteristic->notify((const uint8_t *)msg.c_str(), msg.length());
    }
    if (deviceConnected && pLumoCharacteristic != nullptr) {
        pLumoCharacteristic->setValue((const uint8_t *)msg.c_str(), msg.length());
        pLumoCharacteristic->notify();
    }
}

