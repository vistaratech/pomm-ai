// ==========================================================================
//  PommAI -- Pan servo motion task implementation
// ==========================================================================
#include "servo_motion.h"
#include "settings.h"
#include "home_relay.h"

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <esp_random.h>

// Channel 4 runs on LEDC timer 2. tone() takes the lowest free channel, so
// leaving the choice to ledcAttach() can put the servo on the buzzer's timer,
// and every note would then change the servo frequency.
#define SERVO_LEDC_CHANNEL  4
#define SERVO_FREQ_HZ       50
#define SERVO_RES_BITS      14
#define SERVO_TICK_MS       20
#define SERVO_SETTLE_MS     250   // keep pulses on this long after a move ends

#define SERVO_MAX_KEYS      8

// ==========================================================================
//  Gestures: go to this angle over this many ms (same angle again = pause)
//  Order must match ServoGesture. Unused entries have ms == 0 and end the list.
// ==========================================================================

struct Keyframe {
    int8_t   deg;
    uint16_t ms;
};

static const Keyframe GESTURES[][SERVO_MAX_KEYS] = {
    /* CENTER  */ { { 0, 500 } },
    /* PERK    */ { { 10, 150 }, { 0, 250 } },
    /* WIGGLE  */ { { 20, 200 }, { -20, 300 }, { 15, 250 }, { 0, 200 } },
    /* SHAKE   */ { { 30, 200 }, { -30, 300 }, { 30, 300 }, { -30, 300 }, { 0, 250 } },
    /* STARTLE */ { { 25, 120 }, { 20, 300 }, { 0, 600 } },
    /* DROOP   */ { { -15, 1200 }, { -15, 1500 }, { 0, 1200 } },
    /* LOOK    */ { { 25, 500 }, { 25, 700 }, { -25, 800 }, { -25, 500 }, { 0, 500 } },
    /* PEEK    */ { { 45, 900 }, { 45, 800 }, { 0, 700 } },
    /* SCAN    */ { { 50, 1000 }, { -50, 1800 }, { 0, 1000 } },
    /* SWAY    */ { { 15, 600 }, { -15, 1000 }, { 15, 1000 }, { 0, 600 } },
    /* GLANCE  */ { { 12, 300 }, { 12, 700 }, { 0, 350 } },
    /* TREMBLE */ { { 6, 80 }, { -6, 100 }, { 6, 100 }, { -6, 100 }, { 6, 100 }, { -6, 100 }, { 0, 100 } },
    /* DOUBLE  */ { { 20, 500 }, { 20, 300 }, { -8, 180 }, { -8, 700 }, { 0, 300 } },
    /* DANCE   */ { { 25, 300 }, { -25, 350 }, { 25, 350 }, { -25, 350 }, { 15, 250 }, { -15, 250 }, { 0, 250 } },
    /* BUZZ    */ { { 15, 180 }, { 5, 120 }, { 25, 200 }, { 12, 150 }, { 35, 250 }, { -10, 400 }, { 0, 250 } },
    /* LAUGH   */ { { 8, 110 }, { -8, 140 }, { 8, 140 }, { -8, 140 }, { 8, 140 }, { -8, 140 }, { 0, 120 } },
};
static_assert(sizeof(GESTURES) / sizeof(GESTURES[0]) == SERVO_GESTURE_COUNT,
              "GESTURES must have one row per ServoGesture");

// ==========================================================================
//  Face -> gesture (matched by filename prefix; unlisted faces keep still)
// ==========================================================================

struct FaceGesture {
    const char  *prefix;
    ServoGesture gesture;
};

static const FaceGesture FACE_GESTURES[] = {
    { "Hello",             SERVO_WIGGLE  },
    { "emotion_happy",     SERVO_WIGGLE  },
    { "emotion_excited",   SERVO_WIGGLE  },
    { "emotion_laughing",  SERVO_LAUGH   },
    { "emotion_star_eyes", SERVO_WIGGLE  },
    { "emotion_love",      SERVO_SWAY    },
    { "emotion_blush",     SERVO_SWAY    },
    { "emotion_uwu",       SERVO_SWAY    },
    { "emotion_cool",      SERVO_SWAY    },
    { "emotion_dizzy",     SERVO_SWAY    },
    { "emotion_angry",     SERVO_SHAKE   },
    { "emotion_pout",      SERVO_PEEK    },
    { "emotion_smug",      SERVO_PEEK    },
    { "emotion_sad",       SERVO_DROOP   },
    { "emotion_crying",    SERVO_DROOP   },
    { "emotion_sleepy",    SERVO_DROOP   },
    { "emotion_confused",  SERVO_DOUBLE  },
    { "emotion_thinking",  SERVO_LOOK    },
    { "emotion_shocked",   SERVO_STARTLE },
    { "action_shake",      SERVO_SHAKE   },
    { "action_wave",       SERVO_WIGGLE  },
    { "action_nod",        SERVO_PERK    },
    { "action_yawn",       SERVO_DROOP   },
    { "action_roll_eyes",  SERVO_LOOK    },
    { "action_pingpong",   SERVO_LOOK    },
    { "action_equalizer",  SERVO_DANCE   },
    { "action_heartbeat",  SERVO_PERK    },
    { "eye_peek",          SERVO_PEEK    },
    { "eye_wink",          SERVO_PERK    },
    { "eye_squint",        SERVO_LOOK    },
    { "cyber_radar",       SERVO_SCAN    },
    { "cyber_scanner",     SERVO_SCAN    },
    { "cyber_reticle",     SERVO_SCAN    },
    { "cyber_glitch",      SERVO_TREMBLE },
    { "theme_bee",         SERVO_BUZZ    },
    { "theme_cat",         SERVO_PEEK    },
    { "theme_fire",        SERVO_TREMBLE },
    { "theme_ghost",       SERVO_TREMBLE },
    { "theme_rocket",      SERVO_STARTLE },
    { "bird",              SERVO_BUZZ    },
    { "game_pong",         SERVO_LOOK    },
};

// ==========================================================================
//  Motion task
// ==========================================================================

struct ServoCommand {
    bool         lookAt;    // true: turn to deg and stay; false: play gesture
    ServoGesture gesture;
    int8_t       deg;
};

static QueueHandle_t _queue = nullptr;   // length 1: the newest command wins
static float         _pos   = 0;         // current angle, owned by servoTask
static volatile bool _enabled = true;

static void writeAngle(float deg) {
    deg += SERVO_PAN_TRIM_DEG;
    deg = constrain(deg, (float)-SERVO_PAN_LIMIT_DEG, (float)SERVO_PAN_LIMIT_DEG);
    if (SERVO_PAN_REVERSED) deg = -deg;
    float us = 1500.0f + deg * SERVO_US_PER_DEG;
    float periodUs = 1000000.0f / SERVO_FREQ_HZ;
    ledcWrite(SERVO_PAN_PIN, (uint32_t)(us * (1 << SERVO_RES_BITS) / periodUs));
}

// Ease to an angle. Returns true, with the new command in cmd, if interrupted.
static bool moveTo(float target, uint32_t ms, ServoCommand &cmd) {
    const float from = _pos;
    const uint32_t minMs = (uint32_t)(fabsf(target - from) * 1000.0f / SERVO_MAX_DEG_PER_SEC);
    if (ms < minMs) ms = minMs;

    const uint32_t start = millis();
    uint32_t t;
    while ((t = millis() - start) < ms) {
        float x = (float)t / ms;
        _pos = from + (target - from) * x * x * (3.0f - 2.0f * x);
        writeAngle(_pos);
        if (xQueueReceive(_queue, &cmd, pdMS_TO_TICKS(SERVO_TICK_MS)) == pdTRUE) return true;
    }
    _pos = target;
    writeAngle(_pos);
    return false;
}

// Returns true if a newer command arrived and cmd now holds it.
static bool runCommand(ServoCommand &cmd) {
    if (cmd.lookAt) return moveTo(cmd.deg, 300, cmd);

    // Vary the side and size each time so that it never looks mechanical
    const float size = (85 + esp_random() % 26) / 100.0f * ((esp_random() & 1) ? 1 : -1);
    const Keyframe *keys = GESTURES[cmd.gesture];
    for (uint8_t i = 0; i < SERVO_MAX_KEYS && keys[i].ms > 0; i++) {
        if (moveTo(keys[i].deg * size, keys[i].ms, cmd)) return true;
    }
    return false;
}

static void servoTask(void *param) {
    (void)param;
    ServoCommand cmd;
    bool interrupted = false;
    for (;;) {
        if (!interrupted &&
            xQueueReceive(_queue, &cmd, pdMS_TO_TICKS(SERVO_SETTLE_MS)) != pdTRUE) {
            // At rest: stop the pulses so the servo does not buzz or heat up
            ledcWrite(SERVO_PAN_PIN, 0);
            xQueueReceive(_queue, &cmd, portMAX_DELAY);
        }
        interrupted = runCommand(cmd);
    }
}

// ==========================================================================
//  Public API
// ==========================================================================

void servoMotionInit() {
    const uint8_t used[] = { getPinTouch(), getPinBuzzer(), getPinSDA(), getPinSCL(),
                             RELAY_1_PIN, RELAY_2_PIN };
    for (uint8_t pin : used) {
        if (pin == SERVO_PAN_PIN) {
            Serial.printf("[SERVO] Disabled: GPIO %d is already in use\n", SERVO_PAN_PIN);
            return;
        }
    }
    if (!ledcAttachChannel(SERVO_PAN_PIN, SERVO_FREQ_HZ, SERVO_RES_BITS, SERVO_LEDC_CHANNEL)) {
        Serial.println("[SERVO] Disabled: PWM attach failed");
        return;
    }
    writeAngle(0);

    QueueHandle_t queue = xQueueCreate(1, sizeof(ServoCommand));
    if (!queue) {
        Serial.println("[SERVO] Disabled: out of memory");
        return;
    }
    _queue = queue;
    if (xTaskCreate(servoTask, "servo", 3072, NULL, 3, NULL) != pdPASS) {
        _queue = nullptr;
        vQueueDelete(queue);
        Serial.println("[SERVO] Disabled: could not start task");
        return;
    }
    Serial.printf("[SERVO] Pan servo ready on GPIO %d\n", SERVO_PAN_PIN);
}

bool servoMotionReady() { return _queue != nullptr && _enabled; }

static void sendGesture(ServoGesture gesture) {
    if (!_queue) return;
    ServoCommand cmd = { false, gesture, 0 };
    xQueueOverwrite(_queue, &cmd);
}

void servoMotionSetEnabled(bool enabled) {
    if (enabled == _enabled) return;
    _enabled = enabled;
    if (!enabled) sendGesture(SERVO_CENTER);
}

void servoPlay(ServoGesture gesture) {
    if (!_enabled || gesture >= SERVO_GESTURE_COUNT) return;
    sendGesture(gesture);
}

void servoLookAt(int deg) {
    if (!servoMotionReady()) return;
    deg = constrain(deg, -SERVO_PAN_LIMIT_DEG, SERVO_PAN_LIMIT_DEG);
    ServoCommand cmd = { true, SERVO_CENTER, (int8_t)deg };
    xQueueOverwrite(_queue, &cmd);
}

void servoOnFace(const String &faceFile) {
    for (const FaceGesture &f : FACE_GESTURES) {
        if (faceFile.startsWith(f.prefix)) {
            servoPlay(f.gesture);
            return;
        }
    }
}
