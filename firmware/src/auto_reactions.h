// ==========================================================================
//  PommAI -- Automatic reactions (no touch needed)
// ==========================================================================
#ifndef AUTO_REACTIONS_H
#define AUTO_REACTIONS_H

#include <Arduino.h>

// What may set off an automatic reaction (bits of AutoSettings::triggers)
enum AutoTrigger : uint8_t {
    TRIGGER_MOOD    = 1 << 0,   // random moods
    TRIGGER_GLANCE  = 1 << 1,   // small head movements between moods
    TRIGGER_CLOCK   = 1 << 2,   // greetings and an hourly nod
    TRIGGER_LONELY  = 1 << 3,   // nobody has touched or messaged it for a while
    TRIGGER_CONNECT = 1 << 4,   // startup, Bluetooth and Wi-Fi changes
    TRIGGER_HOME    = 1 << 5,   // smart home relays switching
    TRIGGER_ALL     = (1 << 6) - 1
};

enum AutoStyle : uint8_t {
    STYLE_CALM,
    STYLE_BALANCED,
    STYLE_PLAYFUL,
    STYLE_GRUMPY,
    STYLE_COUNT
};

#define AUTO_GAP_MIN_SEC     15
#define AUTO_GAP_MAX_SEC     1800
#define AUTO_LONELY_MIN_MIN  1
#define AUTO_LONELY_MAX_MIN  240

struct AutoSettings {
    uint8_t  version;
    uint8_t  enabled;
    uint8_t  sound;         // may automatic reactions make sounds
    uint8_t  motion;        // head movement master switch
    uint8_t  triggers;      // AutoTrigger bits
    uint8_t  style;         // AutoStyle
    uint8_t  quiet;         // quiet hours on
    uint8_t  quietStart;    // hour 0-23
    uint8_t  quietEnd;      // hour 0-23
    uint8_t  reserved;
    uint16_t gapSec;        // average seconds between moods
    uint16_t lonelyMin;     // minutes alone before it feels lonely
};

struct AutoStatus {
    bool          quietNow;
    char          last[16];     // last reaction, "" if none
    char          why[12];      // what set it off
    unsigned long agoSec;
};

// Load saved settings. Call after settingsInit() and servoMotionInit().
void autoReactionsInit();

// Display task only: decide whether to react. Cheap; call every loop.
void autoReactionsTick(unsigned long now);

// Someone interacted with the robot. Any task.
void autoReactionsInteraction();

// True during quiet hours (needs a synced clock). Any task.
bool autoReactionsQuiet();

// Pick a mood that suits the current style. Display task only.
const char *autoReactionsPickMood();

// Record what was just performed, for the status display. Display task only.
void autoReactionsNote(const char *name, const char *why);

// Any task. Set clamps the values, applies them at once and saves shortly after.
AutoSettings autoReactionsGet();
void         autoReactionsSet(AutoSettings s);
AutoStatus   autoReactionsStatus();

#endif // AUTO_REACTIONS_H
