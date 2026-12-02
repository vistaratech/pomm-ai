// ==========================================================================
//  PommAI -- Pan and tilt servo motion task implementation
// ==========================================================================
#include "servo_motion.h"
#include "settings.h"
#include "home_relay.h"

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <esp_random.h>
#include <soc/gpio_periph.h>
#include <driver/gpio.h>
#include <esp_timer.h>

// Channels 4 and 5 share LEDC timer 2. tone() takes the lowest free channel, so
// leaving the choice to ledcAttach() can put a servo on the buzzer's timer,
// and every note would then change the servo frequency.
#define SERVO_PAN_CHANNEL   4
#define SERVO_TILT_CHANNEL  5
#define SERVO_FREQ_HZ       50
#define SERVO_RES_BITS      14
#define SERVO_TICK_MS       20
#define SERVO_SETTLE_MS     250   // keep pulses on this long after a move ends

#define SERVO_MAX_KEYS      8

// ==========================================================================
//  Gestures: { pan, tilt, ms } = move there over this long. The same angles
//  again are a pause. Pan is mirrored at random; tilt is positive upwards.
//  Order must match ServoGesture. Unused entries have ms == 0 and end the list.
// ==========================================================================

struct Keyframe {
    int8_t   pan;
    int8_t   tilt;
    uint16_t ms;
};

static const Keyframe GESTURES[][SERVO_MAX_KEYS] = {
    /* CENTER  */ { { 0, 0, 500 } },
    /* PERK    */ { { 10, 8, 150 }, { 0, 0, 250 } },
    /* NOD     */ { { 0, -14, 200 }, { 0, 8, 220 }, { 0, -14, 220 }, { 0, 6, 200 }, { 0, 0, 200 } },
    /* WIGGLE  */ { { 20, 8, 200 }, { -20, 8, 300 }, { 15, 8, 250 }, { 0, 0, 200 } },
    /* SHAKE   */ { { 30, -6, 200 }, { -30, -6, 300 }, { 30, -6, 300 }, { -30, -6, 300 }, { 0, 0, 250 } },
    /* STARTLE */ { { 12, 18, 120 }, { 10, 18, 350 }, { 0, 0, 600 } },
    /* DROOP   */ { { -10, -18, 1200 }, { -10, -18, 1500 }, { 0, 0, 1200 } },
    /* YAWN    */ { { 0, 18, 900 }, { 0, 18, 700 }, { 0, -12, 900 }, { 0, 0, 700 } },
    /* LOOK    */ { { 25, 12, 500 }, { 25, 12, 700 }, { -25, 12, 800 }, { -25, 12, 500 }, { 0, 0, 500 } },
    /* PEEK    */ { { 45, -8, 900 }, { 45, 8, 800 }, { 0, 0, 700 } },
    /* SCAN    */ { { 50, -6, 1000 }, { -50, 8, 1800 }, { 0, 0, 1000 } },
    /* SWAY    */ { { 15, 8, 600 }, { -15, -6, 1000 }, { 15, 8, 1000 }, { 0, 0, 600 } },
    /* GLANCE  */ { { 12, 5, 300 }, { 12, 5, 700 }, { 0, 0, 350 } },
    /* TREMBLE */ { { 6, -4, 80 }, { -6, -6, 100 }, { 6, -4, 100 }, { -6, -6, 100 }, { 6, -4, 100 }, { -6, -6, 100 }, { 0, 0, 100 } },
    /* DOUBLE  */ { { 20, 0, 500 }, { 20, 0, 300 }, { -8, 12, 180 }, { -8, 12, 700 }, { 0, 0, 300 } },
    /* DANCE   */ { { 25, 10, 300 }, { -25, -10, 350 }, { 25, 10, 350 }, { -25, -10, 350 }, { 15, 6, 250 }, { -15, -6, 250 }, { 0, 0, 250 } },
    /* BUZZ    */ { { 15, 8, 180 }, { 5, -5, 120 }, { 25, 10, 200 }, { 12, -5, 150 }, { 35, 8, 250 }, { -10, 0, 400 }, { 0, 0, 250 } },
    /* LAUGH   */ { { 4, 8, 110 }, { -4, -6, 140 }, { 4, 8, 140 }, { -4, -6, 140 }, { 4, 8, 140 }, { -4, -6, 140 }, { 0, 0, 120 } },
    /* TEST    */ { { 30, 0, 700 }, { -30, 0, 1100 }, { 0, 0, 700 }, { 0, 0, 500 }, { 0, 15, 700 }, { 0, -15, 1100 }, { 0, 0, 700 } },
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
    { "action_nod",        SERVO_NOD     },
    { "action_yawn",       SERVO_YAWN    },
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

#define KEEP_ANGLE 127   // in a command: leave this axis where it is

struct ServoCommand {
    bool         lookAt;    // true: turn to pan, tilt and stay; false: play gesture
    ServoGesture gesture;
    int8_t       pan;
    int8_t       tilt;
};

struct Pose {
    float pan;
    float tilt;
};

static QueueHandle_t _queue   = nullptr;   // length 1: the newest command wins
static Pose          _pos     = { 0, 0 };  // current angles, owned by servoTask
static volatile bool _enabled = true;
static bool          _panOn   = false;     // set once, before the task starts
static bool          _tiltOn  = false;
static volatile bool     _limp  = false;  // SERVO:RELAX: no holding pulses until the next move
static volatile bool     _idle  = false;  // servoTask is waiting, with the servos at rest
static volatile uint32_t _moves = 0;

static void writeServo(uint8_t pin, float deg, int limit, int trim, bool reversed) {
    deg = constrain(deg + trim, (float)-limit, (float)limit);
    if (reversed) deg = -deg;
    float us = 1500.0f + deg * SERVO_US_PER_DEG;
    float periodUs = 1000000.0f / SERVO_FREQ_HZ;
    ledcWrite(pin, (uint32_t)(us * (1 << SERVO_RES_BITS) / periodUs));
}

static void writePose(const Pose &p) {
    if (_panOn) {
        writeServo(SERVO_PAN_PIN, p.pan, SERVO_PAN_LIMIT_DEG, SERVO_PAN_TRIM_DEG, SERVO_PAN_REVERSED);
    }
    if (_tiltOn) {
        writeServo(SERVO_TILT_PIN, p.tilt, SERVO_TILT_LIMIT_DEG, SERVO_TILT_TRIM_DEG, SERVO_TILT_REVERSED);
    }
}

// At rest: stop the pulses so that the servos do not buzz or heat up
static void relax() {
    if (_panOn) ledcWrite(SERVO_PAN_PIN, 0);
    if (_tiltOn && (!SERVO_TILT_HOLD || _limp)) ledcWrite(SERVO_TILT_PIN, 0);
}

// Ease both axes there together. Returns true, with the new command in cmd, if
// interrupted.
static bool moveTo(Pose target, uint32_t ms, ServoCommand &cmd) {
    const Pose  from   = _pos;
    const float dPan   = target.pan - from.pan;
    const float dTilt  = target.tilt - from.tilt;
    const float widest = fabsf(dPan) > fabsf(dTilt) ? fabsf(dPan) : fabsf(dTilt);
    const uint32_t minMs = (uint32_t)(widest * 1000.0f / SERVO_MAX_DEG_PER_SEC);
    if (ms < minMs) ms = minMs;

    const uint32_t start = millis();
    uint32_t t;
    while ((t = millis() - start) < ms) {
        const float x    = (float)t / ms;
        const float ease = x * x * (3.0f - 2.0f * x);
        _pos = { from.pan + dPan * ease, from.tilt + dTilt * ease };
        writePose(_pos);
        if (xQueueReceive(_queue, &cmd, pdMS_TO_TICKS(SERVO_TICK_MS)) == pdTRUE) return true;
    }
    _pos = target;
    writePose(_pos);
    return false;
}

// Direct control, from the slider or a drag: start at once and close half the gap
// every tick, so that a target that keeps moving is tracked without easing in from
// a standstill each time. Returns true, with the new command in cmd, if interrupted.
static bool followTo(Pose target, ServoCommand &cmd) {
    const float maxStep = SERVO_FOLLOW_DEG_PER_SEC * SERVO_TICK_MS / 1000.0f;
    for (;;) {
        const float dPan  = target.pan - _pos.pan;
        const float dTilt = target.tilt - _pos.tilt;
        if (fabsf(dPan) < 0.25f && fabsf(dTilt) < 0.25f) {
            _pos = target;
            writePose(_pos);
            return false;
        }
        _pos.pan  += constrain(dPan * 0.5f, -maxStep, maxStep);
        _pos.tilt += constrain(dTilt * 0.5f, -maxStep, maxStep);
        writePose(_pos);
        if (xQueueReceive(_queue, &cmd, pdMS_TO_TICKS(SERVO_TICK_MS)) == pdTRUE) return true;
    }
}

// Returns true if a newer command arrived and cmd now holds it.
static bool runCommand(ServoCommand &cmd) {
    _moves = _moves + 1;
    _limp  = false;
    if (!cmd.lookAt) Serial.printf("[SERVO] Gesture %d\n", (int)cmd.gesture);   // not looks: too many
    if (cmd.lookAt) {
        Pose target = { cmd.pan == KEEP_ANGLE ? _pos.pan : (float)cmd.pan,
                        cmd.tilt == KEEP_ANGLE ? _pos.tilt : (float)cmd.tilt };
        return followTo(target, cmd);
    }

    // Vary the side and size each time so that it never looks mechanical
    float size = 1.0f;
    float side = 1.0f;
    if (cmd.gesture != SERVO_TEST) {
        size = (85 + esp_random() % 26) / 100.0f;
        side = (esp_random() & 1) ? 1.0f : -1.0f;
    }
    const Keyframe *keys = GESTURES[cmd.gesture];
    for (uint8_t i = 0; i < SERVO_MAX_KEYS && keys[i].ms > 0; i++) {
        Pose target = { keys[i].pan * size * side, keys[i].tilt * size };
        if (moveTo(target, keys[i].ms, cmd)) return true;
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
            relax();
            _idle = true;
            xQueueReceive(_queue, &cmd, portMAX_DELAY);
            _idle = false;
        }
        interrupted = runCommand(cmd);
    }
}

// ==========================================================================
//  Public API
// ==========================================================================

static bool attachServo(const char *name, uint8_t pin, uint8_t channel) {
    const uint8_t used[] = { getPinTouch(), getPinBuzzer(), getPinSDA(), getPinSCL(),
                             RELAY_1_PIN, RELAY_2_PIN };
    for (uint8_t u : used) {
        if (u == pin) {
            Serial.printf("[SERVO] %s off: GPIO %u is already in use\n", name, pin);
            return false;
        }
    }
    if (!ledcAttachChannel(pin, SERVO_FREQ_HZ, SERVO_RES_BITS, channel)) {
        Serial.printf("[SERVO] %s off: PWM attach failed on GPIO %u\n", name, pin);
        return false;
    }
    Serial.printf("[SERVO] %s ready on GPIO %u\n", name, pin);
    return true;
}

void servoMotionInit() {
    static_assert(SERVO_PAN_PIN != SERVO_TILT_PIN, "pan and tilt need their own pins");

    _panOn  = attachServo("Pan", SERVO_PAN_PIN, SERVO_PAN_CHANNEL);
    _tiltOn = attachServo("Tilt", SERVO_TILT_PIN, SERVO_TILT_CHANNEL);
    if (!_panOn && !_tiltOn) return;
    writePose(_pos);

    QueueHandle_t queue = xQueueCreate(1, sizeof(ServoCommand));
    if (!queue) {
        Serial.println("[SERVO] Off: out of memory");
        return;
    }
    _queue = queue;
    if (xTaskCreate(servoTask, "servo", 3072, NULL, 3, NULL) != pdPASS) {
        _queue = nullptr;
        vQueueDelete(queue);
        Serial.println("[SERVO] Off: could not start task");
    }
}

bool servoMotionReady()  { return _queue != nullptr && _enabled; }
bool servoTiltHeld()     { return _tiltOn && SERVO_TILT_HOLD && !_limp; }
uint32_t servoMoveCount() { return _moves; }

void servoRelaxAll() {
    _limp = true;          // a move in progress lets go when it ends
    if (!_idle) return;
    if (_panOn)  ledcWrite(SERVO_PAN_PIN, 0);
    if (_tiltOn) ledcWrite(SERVO_TILT_PIN, 0);
}
bool servoPanAttached()  { return _panOn; }
bool servoTiltAttached() { return _tiltOn; }

static void sendCommand(const ServoCommand &cmd) {
    if (_queue) xQueueOverwrite(_queue, &cmd);
}

void servoMotionSetEnabled(bool enabled) {
    if (enabled == _enabled) return;
    _enabled = enabled;
    if (!enabled) sendCommand({ false, SERVO_CENTER, 0, 0 });
}

void servoPlay(ServoGesture gesture) {
    if (!_enabled || gesture >= SERVO_GESTURE_COUNT) return;
    sendCommand({ false, gesture, 0, 0 });
}

void servoLookAt(int pan, int tilt) {
    if (!servoMotionReady()) return;
    pan  = constrain(pan, -SERVO_PAN_LIMIT_DEG, SERVO_PAN_LIMIT_DEG);
    tilt = constrain(tilt, -SERVO_TILT_LIMIT_DEG, SERVO_TILT_LIMIT_DEG);
    sendCommand({ true, SERVO_CENTER, (int8_t)pan, (int8_t)tilt });
}

void servoLookPan(int pan) {
    if (!servoMotionReady()) return;
    pan = constrain(pan, -SERVO_PAN_LIMIT_DEG, SERVO_PAN_LIMIT_DEG);
    sendCommand({ true, SERVO_CENTER, (int8_t)pan, KEEP_ANGLE });
}

// Length of one high pulse on a pin, read straight from the pad: digitalRead()
// answers 0 for a pin that LEDC owns. 0 = no pulse within timeoutUs.
static uint32_t padPulse(uint8_t pin, uint32_t timeoutUs) {
    const gpio_num_t g = (gpio_num_t)pin;
    const int64_t end = esp_timer_get_time() + timeoutUs;
    while (gpio_get_level(g) == 1) if (esp_timer_get_time() > end) return 0;   // finish the one in progress
    while (gpio_get_level(g) == 0) if (esp_timer_get_time() > end) return 0;
    const int64_t start = esp_timer_get_time();
    while (gpio_get_level(g) == 1) if (esp_timer_get_time() > end) return 0;
    return (uint32_t)(esp_timer_get_time() - start);
}

ServoPulses servoMeasure() {
    ServoPulses p = {};
    if (!servoMotionReady()) return p;
    const int pan = 20, tilt = 10;
    // Listen to the pins as well as driving them
    PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[SERVO_PAN_PIN]);
    PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[SERVO_TILT_PIN]);
    servoLookAt(pan, tilt);
    vTaskDelay(pdMS_TO_TICKS(330));   // there, but the pulses have not stopped yet
    p.panWant  = (uint32_t)(1500 + (SERVO_PAN_REVERSED ? -1 : 1) * (pan + SERVO_PAN_TRIM_DEG) * SERVO_US_PER_DEG);
    p.panGot   = padPulse(SERVO_PAN_PIN, 45000);
    p.tiltWant = (uint32_t)(1500 + (SERVO_TILT_REVERSED ? -1 : 1) * (tilt + SERVO_TILT_TRIM_DEG) * SERVO_US_PER_DEG);
    p.tiltGot  = padPulse(SERVO_TILT_PIN, 45000);
    p.panHz    = ledcReadFreq(SERVO_PAN_PIN);
    p.tiltHz   = ledcReadFreq(SERVO_TILT_PIN);
    servoLookAt(0, 0);
    return p;
}

void servoOnFace(const String &faceFile) {
    for (const FaceGesture &f : FACE_GESTURES) {
        if (faceFile.startsWith(f.prefix)) {
            servoPlay(f.gesture);
            return;
        }
    }
}
