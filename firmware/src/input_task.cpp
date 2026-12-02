// ==========================================================================
//  QBIT -- Input task (touch gesture state machine)
// ==========================================================================
#include "input_task.h"
#include "app_state.h"
#include "settings.h"
#include <Arduino.h>

// Gesture state machine
enum TouchState {
    TOUCH_IDLE,
    TOUCH_TOUCHED,
    TOUCH_WAIT_SECOND_TAP
};

#define LONG_PRESS_MS      900
#define DOUBLE_TAP_WINDOW  300
#define POLL_INTERVAL_MS   10
// The sensor can read as touched for a while after power on, which opened the settings
// menu by itself. Touches count only from this long after start-up, once the sensor
// has read as untouched for SETTLE_LOW_MS.
#define SETTLE_AFTER_BOOT_MS 4000
#define SETTLE_LOW_MS        300
// A finger keeps the sensor on for longer than this; shorter blips are interference.
#define TOUCH_MIN_MS         40

static volatile uint32_t _touches = 0;
static volatile uint32_t _blips   = 0;
uint32_t touchDownCount() { return _touches; }
uint32_t touchBlipCount() { return _blips; }

// True once the pin has been on for TOUCH_MIN_MS. highSinceMs holds when it came on.
static bool steadyHigh(bool pinHigh, unsigned long now, unsigned long &highSinceMs) {
    if (!pinHigh) {
        if (highSinceMs != 0) _blips = _blips + 1;   // on, but too briefly
        highSinceMs = 0;
        return false;
    }
    if (highSinceMs == 0) highSinceMs = now | 1;
    return now - highSinceMs >= TOUCH_MIN_MS;
}

void inputTask(void *param) {
    (void)param;

    TouchState state = TOUCH_IDLE;
    unsigned long touchDownMs = 0;
    unsigned long releaseMs   = 0;
    unsigned long lowSinceMs  = 0;
    unsigned long highSinceMs = 0;
    bool          settled     = false;

    for (;;) {
        bool pinHigh = (digitalRead(getPinTouch()) == HIGH);
        unsigned long now = millis();

        if (!settled) {
            if (pinHigh) {
                lowSinceMs = 0;
            } else if (lowSinceMs == 0) {
                lowSinceMs = now | 1;
            } else if (now >= SETTLE_AFTER_BOOT_MS && now - lowSinceMs >= SETTLE_LOW_MS) {
                settled = true;
                Serial.printf("[TOUCH] Ready after %lu ms\n", now);
            }
            vTaskDelay(pdMS_TO_TICKS(POLL_INTERVAL_MS));
            continue;
        }

        switch (state) {
            case TOUCH_IDLE:
                if (steadyHigh(pinHigh, now, highSinceMs)) {
                    state = TOUCH_TOUCHED;
                    touchDownMs = highSinceMs;
                    highSinceMs = 0;
                    _touches = _touches + 1;
                    Serial.printf("[TOUCH] Down (%lu since power on, %lu blips ignored)\n",
                                  (unsigned long)_touches, (unsigned long)_blips);
                    // Immediate touch feedback
                    GestureEvent tdEvt = { TOUCH_DOWN, now };
                    xQueueSend(gestureQueue, &tdEvt, 0);
                }
                break;

            case TOUCH_TOUCHED:
                if (pinHigh) {
                    // Still held — check for long press
                    if (now - touchDownMs >= LONG_PRESS_MS) {
                        GestureEvent evt = { LONG_PRESS, now };
                        xQueueSend(gestureQueue, &evt, 0);
                        // Wait for release
                        while (digitalRead(getPinTouch()) == HIGH) {
                            vTaskDelay(pdMS_TO_TICKS(POLL_INTERVAL_MS));
                        }
                        GestureEvent upEvt = { TOUCH_UP, millis() };
                        xQueueSend(gestureQueue, &upEvt, 0);
                        state = TOUCH_IDLE;
                    }
                } else {
                    GestureEvent upEvt = { TOUCH_UP, now };
                    xQueueSend(gestureQueue, &upEvt, 0);
                    // Released — was it a short tap?
                    unsigned long held = now - touchDownMs;
                    Serial.printf("[TOUCH] Up after %lu ms\n", held);
                    if (held < DOUBLE_TAP_WINDOW) {
                        // Short tap — wait for possible second tap
                        state = TOUCH_WAIT_SECOND_TAP;
                        releaseMs = now;
                    } else {
                        // Longer than double-tap window but shorter than long press
                        GestureEvent evt = { SINGLE_TAP, now };
                        xQueueSend(gestureQueue, &evt, 0);
                        state = TOUCH_IDLE;
                    }
                }
                break;

            case TOUCH_WAIT_SECOND_TAP:
                if (steadyHigh(pinHigh, now, highSinceMs)) {
                    highSinceMs = 0;
                    Serial.println("[TOUCH] Second tap");
                    // Second tap detected within window
                    GestureEvent evt = { DOUBLE_TAP, now };
                    xQueueSend(gestureQueue, &evt, 0);
                    // Wait for release
                    while (digitalRead(getPinTouch()) == HIGH) {
                        vTaskDelay(pdMS_TO_TICKS(POLL_INTERVAL_MS));
                    }
                    GestureEvent upEvt = { TOUCH_UP, millis() };
                    xQueueSend(gestureQueue, &upEvt, 0);
                    state = TOUCH_IDLE;
                } else if (highSinceMs == 0 && now - releaseMs >= DOUBLE_TAP_WINDOW) {
                    // Timeout — it was a single tap
                    GestureEvent evt = { SINGLE_TAP, now };
                    xQueueSend(gestureQueue, &evt, 0);
                    state = TOUCH_IDLE;
                }
                break;
        }

        vTaskDelay(pdMS_TO_TICKS(POLL_INTERVAL_MS));
    }
}
