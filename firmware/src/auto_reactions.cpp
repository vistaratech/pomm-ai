// ==========================================================================
//  PommAI -- Automatic reactions implementation
// ==========================================================================
#include "auto_reactions.h"
#include "app_state.h"
#include "ble_task.h"
#include "display_task.h"
#include "home_relay.h"
#include "reactions.h"
#include "servo_motion.h"
#include "settings.h"
#include "time_manager.h"

#include <esp_random.h>
#include <time.h>

#define SETTINGS_KEY         "autoReact"
#define SETTINGS_VERSION     1
#define SAVE_DELAY_MS        1500    // wait for a run of changes before writing flash
#define TICK_MS              100
#define PENDING_EXPIRE_MS    10000   // drop a reaction the screen could not show
#define RELAY_POPUP_MS       2300    // let the relay popup finish first
#define GLANCE_MIN_MS        20000
#define GLANCE_MAX_MS        60000
#define GLANCE_REST_MS       5000    // no glance this soon after a reaction
#define FACE_SETTLE_MS       3000    // no mood this soon after a menu, game or timer closes
#define RECENT_COUNT         4       // moods not repeated straight away

// ==========================================================================
//  Moods and how often each style picks them
// ==========================================================================

struct Mood {
    const char *name;
    uint8_t     weight[STYLE_COUNT];   // calm, balanced, playful, grumpy
};

static const Mood MOODS[] = {
    { "happy",      { 3, 4, 4, 0 } },
    { "love",       { 1, 2, 2, 0 } },
    { "shy",        { 2, 2, 1, 0 } },
    { "cute",       { 1, 2, 3, 0 } },
    { "starry",     { 1, 2, 3, 0 } },
    { "cool",       { 2, 2, 2, 1 } },
    { "wink",       { 2, 3, 3, 0 } },
    { "wave",       { 2, 2, 3, 0 } },
    { "yes",        { 2, 1, 1, 0 } },
    { "heartbeat",  { 2, 1, 1, 0 } },
    { "laugh",      { 0, 2, 4, 0 } },
    { "excited",    { 0, 2, 4, 0 } },
    { "dance",      { 0, 1, 4, 0 } },
    { "peek",       { 3, 3, 3, 1 } },
    { "thinking",   { 3, 3, 1, 2 } },
    { "confused",   { 1, 2, 1, 2 } },
    { "scan",       { 1, 1, 2, 1 } },
    { "shocked",    { 0, 1, 2, 1 } },
    { "dizzy",      { 0, 1, 2, 0 } },
    { "sleepy",     { 2, 1, 0, 2 } },
    { "yawn",       { 3, 1, 0, 3 } },
    { "smug",       { 1, 2, 2, 3 } },
    { "suspicious", { 1, 2, 1, 4 } },
    { "eyeroll",    { 0, 1, 1, 4 } },
    { "pout",       { 0, 1, 0, 4 } },
    { "sad",        { 0, 1, 0, 2 } },
    { "angry",      { 0, 0, 0, 3 } },
    { "no",         { 0, 0, 1, 3 } },
    { "cat",        { 1, 1, 2, 0 } },
    { "bee",        { 1, 1, 2, 0 } },
    { "ghost",      { 0, 1, 2, 1 } },
    { "rocket",     { 0, 1, 2, 0 } },
    { "fire",       { 0, 0, 2, 1 } },
    { "glitch",     { 0, 0, 1, 2 } },
    { "pingpong",   { 0, 1, 2, 0 } },
};
static const uint8_t MOOD_COUNT = sizeof(MOODS) / sizeof(MOODS[0]);

// ==========================================================================
//  State
// ==========================================================================

// Shared between tasks; every access holds _lock.
static portMUX_TYPE  _lock = portMUX_INITIALIZER_UNLOCKED;
static AutoSettings  _settings = {
    SETTINGS_VERSION, 1, 0, 1, TRIGGER_ALL, STYLE_BALANCED, 1, 23, 7, 0, 90, 10
};
static char          _lastName[16] = "";
static char          _lastWhy[12]  = "";
static unsigned long _lastMs       = 0;

static volatile bool          _quiet         = false;
static volatile unsigned long _interactionMs = 0;
static volatile bool          _dirty         = false;
static volatile unsigned long _dirtyMs       = 0;

// Display task only
static const char   *_pending       = nullptr;
static const char   *_pendingWhy    = "";
static unsigned long _pendingAt     = 0;
static unsigned long _nextMoodMs    = 0;
static unsigned long _nextGlanceMs  = 0;
static unsigned long _seenTouchMs   = 0;
static uint8_t       _lonelyStage   = 0;
static int8_t        _lastHour      = -1;
static bool          _greeted       = false;
static bool          _faceWas       = false;
static unsigned long _faceSinceMs   = 0;
static uint8_t       _recent[RECENT_COUNT];
static uint8_t       _recentPos     = 0;

// A connection state that only counts once it has held steady for a while,
// so a brief dropout does not cause a reaction.
struct SteadyState {
    bool          known;
    bool          value;
    bool          candidate;
    unsigned long since;
};
static SteadyState _ble  = {};
static SteadyState _wifi = {};
static bool        _relayKnown = false;
static bool        _relay[NUM_RELAYS];

// ==========================================================================
//  Helpers
// ==========================================================================

static bool due(unsigned long now, unsigned long at) {
    return (long)(now - at) >= 0;
}

static unsigned long randomBetween(unsigned long lo, unsigned long hi) {
    return lo + esp_random() % (hi - lo + 1);
}

static void scheduleMood(unsigned long now, uint16_t gapSec) {
    unsigned long gap = (unsigned long)gapSec * 1000UL;
    _nextMoodMs = now + randomBetween(gap * 6 / 10, gap * 14 / 10);
}

static void scheduleGlance(unsigned long now) {
    _nextGlanceMs = now + randomBetween(GLANCE_MIN_MS, GLANCE_MAX_MS);
}

static void queueReaction(const char *name, const char *why, unsigned long at) {
    _pending    = name;
    _pendingWhy = why;
    _pendingAt  = at;
}

// Returns true once, when a new value has held for holdMs.
static bool steadyChanged(SteadyState &s, bool value, unsigned long now, unsigned long holdMs) {
    if (!s.known) {
        s = { true, value, value, now };
        return false;
    }
    if (value != s.candidate) {
        s.candidate = value;
        s.since     = now;
    }
    if (s.candidate != s.value && now - s.since >= holdMs) {
        s.value = s.candidate;
        return true;
    }
    return false;
}

static bool hourInRange(int hour, int start, int end) {
    if (start == end) return false;
    return (start < end) ? (hour >= start && hour < end)
                         : (hour >= start || hour < end);
}

static bool recentlyUsed(uint8_t index) {
    for (uint8_t r : _recent) {
        if (r == index) return true;
    }
    return false;
}

// ==========================================================================
//  Moods
// ==========================================================================

const char *autoReactionsPickMood() {
    const uint8_t style = autoReactionsGet().style;

    uint16_t total = 0;
    for (uint8_t i = 0; i < MOOD_COUNT; i++) {
        if (!recentlyUsed(i)) total += MOODS[i].weight[style];
    }
    if (total == 0) return MOODS[0].name;

    uint16_t pick = esp_random() % total;
    for (uint8_t i = 0; i < MOOD_COUNT; i++) {
        if (recentlyUsed(i)) continue;
        if (pick < MOODS[i].weight[style]) {
            _recent[_recentPos] = i;
            _recentPos = (_recentPos + 1) % RECENT_COUNT;
            return MOODS[i].name;
        }
        pick -= MOODS[i].weight[style];
    }
    return MOODS[0].name;
}

// ==========================================================================
//  Triggers
// ==========================================================================

static void checkClock(const AutoSettings &s, unsigned long now) {
    if (!timeManagerSynced()) {
        _quiet = false;
        _lastHour = -1;
        return;
    }
    time_t t = timeManagerNow();
    struct tm tm;
    localtime_r(&t, &tm);

    const bool quiet = s.quiet && hourInRange(tm.tm_hour, s.quietStart, s.quietEnd);
    const bool startedQuiet = quiet && !_quiet && _lastHour >= 0;
    _quiet = quiet;

    const bool newHour = _lastHour >= 0 && tm.tm_hour != _lastHour;
    _lastHour = tm.tm_hour;

    // Ignore an hour that changed because the clock was corrected.
    if (!newHour || tm.tm_min > 1 || !(s.triggers & TRIGGER_CLOCK)) return;

    if (startedQuiet) {
        queueReaction("sleepy", "bedtime", now);
    } else if (!quiet) {
        const int morning = s.quiet ? s.quietEnd : 7;
        if (tm.tm_hour == morning)      queueReaction("hello",   "morning", now);
        else if (tm.tm_hour == 13)      queueReaction("excited", "lunch",   now);
        else if (tm.tm_hour == 18)      queueReaction("happy",   "evening", now);
        else if (tm.tm_hour == 22)      queueReaction("yawn",    "night",   now);
        else queueReaction((tm.tm_hour & 1) ? "wink" : "yes", "hour", now);
    }
}

static void checkLonely(const AutoSettings &s, unsigned long now) {
    static const char *const STAGES[] = { "sad", "pout", "cry", "yawn" };

    const unsigned long touched = _interactionMs;
    if (touched != _seenTouchMs) {
        _seenTouchMs = touched;
        // Someone is busy with it: do not talk over them.
        scheduleMood(now, s.gapSec);
        if (_lonelyStage > 0 && (s.triggers & TRIGGER_LONELY)) {
            // After the tap has changed the face, so that this one stays on.
            queueReaction("love", "missed you", now + 1500);
        }
        _lonelyStage = 0;
        return;
    }
    if (!(s.triggers & TRIGGER_LONELY)) return;

    const unsigned long stageMs = (unsigned long)s.lonelyMin * 60000UL;
    if (now - touched >= stageMs * (_lonelyStage + 1UL)) {
        if (_lonelyStage < 200) {
            queueReaction(STAGES[_lonelyStage % 4], "lonely", now);
            _lonelyStage++;
        }
    }
}

static void checkConnections(const AutoSettings &s, unsigned long now) {
    const bool wifiUp = xEventGroupGetBits(connectivityBits) & WIFI_CONNECTED_BIT;
    const bool bleChanged  = steadyChanged(_ble, bleIsConnected(), now, 800);
    const bool wifiChanged = steadyChanged(_wifi, wifiUp, now, 5000);
    if (!(s.triggers & TRIGGER_CONNECT)) return;

    if (bleChanged)       queueReaction(_ble.value ? "hello" : "sad", "phone", now);
    else if (wifiChanged) queueReaction(_wifi.value ? "happy" : "confused", "wifi", now);
}

static void checkRelays(const AutoSettings &s, unsigned long now) {
    for (uint8_t i = 0; i < NUM_RELAYS; i++) {
        const bool on = homeRelayGet(i);
        if (_relayKnown && on != _relay[i] && (s.triggers & TRIGGER_HOME)) {
            queueReaction(on ? "excited" : "wink", "home", now + RELAY_POPUP_MS);
        }
        _relay[i] = on;
    }
    _relayKnown = true;
}

// ==========================================================================
//  Tick
// ==========================================================================

static void saveIfDue(unsigned long now) {
    if (!_dirty || now - _dirtyMs < SAVE_DELAY_MS) return;
    _dirty = false;
    AutoSettings s = autoReactionsGet();
    settingsSaveBlob(SETTINGS_KEY, &s, sizeof(s));
}

void autoReactionsTick(unsigned long now) {
    static unsigned long lastTick = 0;
    if (now - lastTick < TICK_MS) return;
    lastTick = now;

    saveIfDue(now);

    const AutoSettings s = autoReactionsGet();
    const DisplayState state = getDisplayState();
    const bool faceShown = (state == GIF_PLAYBACK);
    if (faceShown && !_faceWas) _faceSinceMs = now;
    _faceWas = faceShown;

    if (!_greeted) {
        if (!faceShown) return;   // still starting up
        _greeted = true;
        _interactionMs = _seenTouchMs = now;
        scheduleMood(now, s.gapSec);
        scheduleGlance(now);
        if (s.enabled && (s.triggers & TRIGGER_CONNECT)) {
            queueReaction("hello", "startup", now + 1500);
        }
    }

    // Keep tracking even while off, so that turning it on does not replay old events.
    checkClock(s, now);
    checkConnections(s, now);
    checkRelays(s, now);
    checkLonely(s, now);

    if (!s.enabled || systemModeGet() == SYS_MODE_CAR) {
        _pending = nullptr;
        return;
    }

    // Quiet hours: fall asleep once, then nothing.
    if (_quiet && _pending && strcmp(_pendingWhy, "bedtime") != 0) _pending = nullptr;

    if (_pending && due(now, _pendingAt)) {
        if (faceShown) {
            const char *name = _pending;
            _pending = nullptr;
            reactionApply(name, _pendingWhy);
            scheduleMood(now, s.gapSec);
            scheduleGlance(now + GLANCE_REST_MS);
        } else if (now - _pendingAt > PENDING_EXPIRE_MS) {
            _pending = nullptr;
        }
        return;
    }
    if (_quiet || _pending) return;

    if (due(now, _nextMoodMs)) {
        if (faceShown && now - _faceSinceMs < FACE_SETTLE_MS) return;
        if (faceShown && (s.triggers & TRIGGER_MOOD)) {
            reactionApply(autoReactionsPickMood(), "mood");
            scheduleGlance(now + GLANCE_REST_MS);
        }
        scheduleMood(now, s.gapSec);
    } else if (due(now, _nextGlanceMs)) {
        if ((faceShown || state == HISTORY_TIME) && (s.triggers & TRIGGER_GLANCE)) {
            servoPlay(SERVO_GLANCE);
        }
        scheduleGlance(now);
    }
}

// ==========================================================================
//  Shared access
// ==========================================================================

static AutoSettings clampSettings(AutoSettings s) {
    s.version   = SETTINGS_VERSION;
    s.reserved  = 0;
    s.enabled   = s.enabled ? 1 : 0;
    s.sound     = s.sound ? 1 : 0;
    s.motion    = s.motion ? 1 : 0;
    s.quiet     = s.quiet ? 1 : 0;
    s.triggers &= TRIGGER_ALL;
    if (s.style >= STYLE_COUNT) s.style = STYLE_BALANCED;
    if (s.quietStart > 23) s.quietStart = 23;
    if (s.quietEnd > 23)   s.quietEnd = 7;
    s.gapSec    = constrain(s.gapSec, (uint16_t)AUTO_GAP_MIN_SEC, (uint16_t)AUTO_GAP_MAX_SEC);
    s.lonelyMin = constrain(s.lonelyMin, (uint16_t)AUTO_LONELY_MIN_MIN, (uint16_t)AUTO_LONELY_MAX_MIN);
    return s;
}

void autoReactionsInit() {
    memset(_recent, 0xFF, sizeof(_recent));
    AutoSettings s;
    if (settingsLoadBlob(SETTINGS_KEY, &s, sizeof(s)) && s.version == SETTINGS_VERSION) {
        _settings = clampSettings(s);
    }
    servoMotionSetEnabled(_settings.motion);
}

AutoSettings autoReactionsGet() {
    portENTER_CRITICAL(&_lock);
    AutoSettings s = _settings;
    portEXIT_CRITICAL(&_lock);
    return s;
}

void autoReactionsSet(AutoSettings s) {
    s = clampSettings(s);
    portENTER_CRITICAL(&_lock);
    const bool changed    = memcmp(&s, &_settings, sizeof(s)) != 0;
    const bool gapChanged = s.gapSec != _settings.gapSec;
    _settings = s;
    portEXIT_CRITICAL(&_lock);

    if (!changed) return;
    servoMotionSetEnabled(s.motion);
    if (gapChanged) scheduleMood(millis(), s.gapSec);   // a shorter gap takes effect now
    _dirtyMs = millis();
    _dirty   = true;
}

void autoReactionsInteraction() { _interactionMs = millis(); }

bool autoReactionsQuiet() { return _quiet; }

void autoReactionsNote(const char *name, const char *why) {
    portENTER_CRITICAL(&_lock);
    strlcpy(_lastName, name, sizeof(_lastName));
    strlcpy(_lastWhy, why, sizeof(_lastWhy));
    _lastMs = millis();
    portEXIT_CRITICAL(&_lock);

    String event = String("EVENT:REACT:") + name + ":" + why;
    Serial.println(event);
    bleNotify(event + "\n");
}

AutoStatus autoReactionsStatus() {
    AutoStatus st = {};
    st.quietNow = _quiet;
    portENTER_CRITICAL(&_lock);
    strlcpy(st.last, _lastName, sizeof(st.last));
    strlcpy(st.why, _lastWhy, sizeof(st.why));
    const unsigned long at = _lastMs;
    portEXIT_CRITICAL(&_lock);
    st.agoSec = (millis() - at) / 1000UL;
    return st;
}
