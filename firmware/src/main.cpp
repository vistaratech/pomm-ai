// ==========================================================================
//  PommAI -- Firmware main (RTOS architecture)
// ==========================================================================

#include <Arduino.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <NetWizard.h>
#include <ESPmDNS.h>
#include <new>

#include "app_state.h"
#include "settings.h"
#include "display_helpers.h"
#include "gif_player.h"
#include "web_dashboard.h"
#include "display_task.h"
#include "network_task.h"
#include "input_task.h"
#include "ble_task.h"
#include "home_relay.h"
#include "servo_motion.h"
#include "reactions.h"
#include "auto_reactions.h"
#include "reactions_api.h"
#include "dual_control_html.h"

#include "gif_types.h"
#include "sys_idle.h"

// ==========================================================================
//  Web server (shared by NetWizard and web dashboard)
// ==========================================================================

AsyncWebServer server(80);
NetWizard      NW(&server);

// A task that does not fit in memory would otherwise be missing without a word.
static void startTask(TaskFunction_t task, const char *name, uint32_t stack, UBaseType_t priority) {
    if (xTaskCreate(task, name, stack, NULL, priority, NULL) != pdPASS) {
        Serial.printf("[BOOT] %s task did not start: out of memory (largest block %u)\n", name, ESP.getMaxAllocHeap());
    }
}

// ==========================================================================
//  Arduino setup()
// ==========================================================================

void setup() {
    Serial.begin(115200);
    Serial.setDebugOutput(false);

    // 1. NVS + pin config
    settingsInit();
    pinMode(getPinTouch(), INPUT);
    if (getPinBuzzer() != PIN_NONE) pinMode(getPinBuzzer(), OUTPUT);
    systemModeInit();

    // 2. Display (reconstruct U8G2 with NVS pins)
    Wire.begin(getPinSDA(), getPinSCL());
    new (&u8g2) U8G2_SSD1306_128X64_NONAME_F_HW_I2C(
        U8G2_R0, U8X8_PIN_NONE, getPinSCL(), getPinSDA());
    u8g2.setBusClock(400000);
    u8g2.begin();
    clearFullGDDRAM();
    setDisplayInvert(false);

    // 3. Load settings + apply brightness
    loadSettings();
    setDisplayBrightness(getDisplayBrightnessVal());

    // 4. Create RTOS primitives
    gestureQueue      = xQueueCreate(8, sizeof(GestureEvent));
    networkEventQueue = xQueueCreate(16, sizeof(NetworkEvent));
    connectivityBits  = xEventGroupCreate();
    displayMutex      = xSemaphoreCreateMutex();
    gifPlayerMutex    = xSemaphoreCreateMutex();

    // 5. GIF player + idle animation
    gifPlayerInit(&u8g2);
    gifPlayerSetIdleAnimation(&sys_idle_gif);

    // 5.2. Pan and tilt servos: the head moves with the faces that are asked for
    servoMotionInit();
    autoReactionsInit();
    gifPlayerSetFaceCallback(reactionsOnFace);

    // 5.5. Start BLE Server as "PommAI" immediately on boot
    bleInit();

    // 6. Start display task early so boot animation runs while WiFi and server init in parallel
    startTask(displayTask, "display", 8192, 2);

    // 7. NetWizard (NON_BLOCKING) with MAC-derived AP password
    String apPwd = getApPassword();

    NW.onConnectionStatus([](NetWizardConnectionStatus status) {
        if (status == NetWizardConnectionStatus::CONNECTED) {
            xEventGroupSetBits(connectivityBits, WIFI_CONNECTED_BIT);
        } else if (status == NetWizardConnectionStatus::CONNECTION_LOST ||
                   status == NetWizardConnectionStatus::DISCONNECTED) {
            xEventGroupClearBits(connectivityBits, WIFI_CONNECTED_BIT);
        }
    });

    NW.setStrategy(NetWizardStrategy::NON_BLOCKING);
    // Default NetWizard portal idle timeout is 5 minutes (no station on Soft AP), which then
    // tears down the AP and leaves the OLED stuck on "AP in 0s" until something reopens it.
    NW.setPortalTimeout(60UL * 60UL * 1000UL);   // 1 hour (ms) for first-time / captive setup
    // Hostname sent to router via DHCP
    {
        String hostname = "yuyk-" + getDeviceId();
        hostname.toLowerCase();
        NW.setHostname(hostname.c_str());
    }
    NW.autoConnect("YUYK", apPwd.c_str());
    // Apply AP RF stability for ESP32-C3 PCB antenna after NetWizard (fixes #2). Does not change mode; AP_STA kept for portal.
    wifiApplyApRfStabilityForPcbAntenna();

    // 8. mDNS
    if (MDNS.begin("yuyk")) {
        MDNS.addService("http", "tcp", 80);
    }

    // 9. Web dashboard + server
    webDashboardInit(server);
    // Wire cam WebSocket connect/disconnect → display task state machine
    webCamSetCallbacks(
        []() {
            NetworkEvent evt = {};
            evt.kind = NetworkEvent::CAM_START;
            BaseType_t ok = xQueueSend(networkEventQueue, &evt, pdMS_TO_TICKS(10));
            if (ok != pdPASS) {
                Serial.println("WARN: failed to enqueue CAM_START");
            }
        },
        []() {
            NetworkEvent evt = {};
            evt.kind = NetworkEvent::CAM_STOP;
            BaseType_t ok = xQueueSend(networkEventQueue, &evt, pdMS_TO_TICKS(10));
            if (ok != pdPASS) {
                Serial.println("WARN: failed to enqueue CAM_STOP");
            }
        }
    );

    // 9.4. Reactions page and commands
    reactionsApiInit(server);

    // 9.5. Dual Mode (Smart Home Relay & RC Car) endpoints
    server.on("/control", HTTP_GET, [](AsyncWebServerRequest *request) {
        request->send_P(200, "text/html", DUAL_CONTROL_HTML);
    });
    server.on("/rc", HTTP_GET, [](AsyncWebServerRequest *request) {
        request->send_P(200, "text/html", DUAL_CONTROL_HTML);
    });

    server.on("/api/mode", HTTP_GET, [](AsyncWebServerRequest *request) {
        String json = "{\"mode\":\"" + String(systemModeGetName()) + "\"}";
        request->send(200, "application/json", json);
    });
    server.on("/api/mode/set", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (request->hasParam("m")) {
            String m = request->getParam("m")->value();
            m.toLowerCase();
            if (m == "car" || m == "rc") {
                systemModeSet(SYS_MODE_CAR);
            } else {
                systemModeSet(SYS_MODE_HOME);
            }
        }
        String json = "{\"status\":\"ok\",\"mode\":\"" + String(systemModeGetName()) + "\"}";
        request->send(200, "application/json", json);
    });

    server.on("/api/relay", HTTP_GET, [](AsyncWebServerRequest *request) {
        String json = "{\"r1\":" + String(homeRelayGet(0) ? "true" : "false") +
                      ",\"r2\":" + String(homeRelayGet(1) ? "true" : "false") + "}";
        request->send(200, "application/json", json);
    });
    server.on("/api/relay/toggle", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (request->hasParam("ch")) {
            int ch = request->getParam("ch")->value().toInt() - 1;
            if (ch >= 0 && ch < NUM_RELAYS) {
                homeRelayToggle(ch);
            }
        }
        String json = "{\"status\":\"ok\",\"r1\":" + String(homeRelayGet(0) ? "true" : "false") +
                      ",\"r2\":" + String(homeRelayGet(1) ? "true" : "false") + "}";
        request->send(200, "application/json", json);
    });
    server.on("/api/relay/set", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (request->hasParam("ch") && request->hasParam("on")) {
            int ch = request->getParam("ch")->value().toInt() - 1;
            bool on = (request->getParam("on")->value() == "1" || request->getParam("on")->value() == "true");
            if (ch >= 0 && ch < NUM_RELAYS) {
                homeRelaySet((uint8_t)ch, on);
            }
        }
        String json = "{\"status\":\"ok\",\"r1\":" + String(homeRelayGet(0) ? "true" : "false") +
                      ",\"r2\":" + String(homeRelayGet(1) ? "true" : "false") + "}";
        request->send(200, "application/json", json);
    });

    // RC Car Motor API
    server.on("/api/car/cmd", HTTP_ANY, [](AsyncWebServerRequest *request) {
        String dir = request->hasParam("d") ? request->getParam("d")->value() : "S";
        int spd = request->hasParam("s") ? request->getParam("s")->value().toInt() : carGetSpeed();
        carCommand(dir, spd);
        request->send(200, "application/json", "{\"status\":\"ok\"}");
    });
    server.on("/api/car/stop", HTTP_ANY, [](AsyncWebServerRequest *request) {
        carStop();
        request->send(200, "application/json", "{\"status\":\"ok\",\"stopped\":true}");
    });
    server.on("/api/car/horn", HTTP_ANY, [](AsyncWebServerRequest *request) {
        bool on = true;
        if (request->hasParam("on")) {
            on = (request->getParam("on")->value() == "1" || request->getParam("on")->value() == "true");
        }
        carHorn(on);
        request->send(200, "application/json", "{\"status\":\"ok\",\"horn\":" + String(on ? "true" : "false") + "}");
    });

    server.begin();

    Serial.println("Web server started");

    // 10. Launch network and input tasks
    startTask(networkTask, "network", 8192, 1);
    startTask(inputTask,   "input",   2048, 3);
}

// ==========================================================================
//  Arduino loop() — all work done in RTOS tasks
// ==========================================================================

void loop() {
    vTaskDelete(NULL);
}
