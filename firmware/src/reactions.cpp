// ==========================================================================
//  PommAI -- Named reactions implementation
// ==========================================================================
#include "reactions.h"
#include "app_state.h"
#include "auto_reactions.h"
#include "display_task.h"
#include "gif_player.h"
#include "servo_motion.h"
#include "settings.h"

#include <LittleFS.h>
#include <NonBlockingRtttl.h>

#define RESTORE_FACE_MS  8000

// --- Sounds ---------------------------------------------------------------
static const char HAPPY_MELODY[]   = "happy:d=16,o=6,b=220:c,e,g,e,g";
static const char LAUGH_MELODY[]   = "laugh:d=32,o=6,b=180:g,e,g,e,g,e,c";
static const char LOVE_MELODY[]    = "love:d=8,o=5,b=160:e,g,c6";
static const char HELLO_MELODY[]   = "hello:d=16,o=5,b=180:g,c6,e6";
static const char DANCE_MELODY[]   = "dance:d=16,o=5,b=180:c,e,g,c6,g,e,c";
static const char SAD_MELODY[]     = "sad:d=8,o=5,b=120:e,d,c";
static const char ANGRY_MELODY[]   = "angry:d=16,o=4,b=200:c,p,c,p,c";
static const char SHOCKED_MELODY[] = "shocked:d=32,o=6,b=200:c,g,c7";
static const char CURIOUS_MELODY[] = "curious:d=16,o=5,b=160:g,p,b";
static const char YAWN_MELODY[]    = "yawn:d=8,o=5,b=140:g,e,c";
static const char BEEP_MELODY[]    = "beep:d=32,o=6,b=220:c,p,c";
static const char ROCKET_MELODY[]  = "rocket:d=32,o=5,b=200:c,d,e,f,g,a,b,c6";
static const char SPOOKY_MELODY[]  = "spooky:d=16,o=4,b=140:b,a#,b,a#";

// --- Reactions ------------------------------------------------------------
// The head motion comes from the face: see FACE_GESTURES in servo_motion.cpp.
struct Reaction {
    const char *name;
    const char *face;
    const char *melody;   // nullptr = silent
};

static const Reaction REACTIONS[] = {
    { "hello",      "Hello.qgif",             HELLO_MELODY   },
    { "wave",       "action_wave.qgif",       HELLO_MELODY   },
    { "happy",      "emotion_happy.qgif",     HAPPY_MELODY   },
    { "excited",    "emotion_excited.qgif",   HAPPY_MELODY   },
    { "laugh",      "emotion_laughing.qgif",  LAUGH_MELODY   },
    { "love",       "emotion_love_02.qgif",   LOVE_MELODY    },
    { "starry",     "emotion_star_eyes.qgif", HAPPY_MELODY   },
    { "cute",       "emotion_uwu.qgif",       LOVE_MELODY    },
    { "shy",        "emotion_blush.qgif",     nullptr        },
    { "cool",       "emotion_cool.qgif",      nullptr        },
    { "wink",       "eye_wink.qgif",          nullptr        },
    { "yes",        "action_nod.qgif",        BEEP_MELODY    },
    { "no",         "action_shake.qgif",      ANGRY_MELODY   },
    { "dance",      "action_equalizer.qgif",  DANCE_MELODY   },
    { "heartbeat",  "action_heartbeat.qgif",  nullptr        },
    { "pingpong",   "action_pingpong.qgif",   BEEP_MELODY    },
    { "sad",        "emotion_sad.qgif",       SAD_MELODY     },
    { "cry",        "emotion_crying.qgif",    SAD_MELODY     },
    { "pout",       "emotion_pout.qgif",      nullptr        },
    { "angry",      "emotion_angry.qgif",     ANGRY_MELODY   },
    { "smug",       "emotion_smug.qgif",      nullptr        },
    { "eyeroll",    "action_roll_eyes.qgif",  nullptr        },
    { "suspicious", "eye_squint.qgif",        CURIOUS_MELODY },
    { "shocked",    "emotion_shocked.qgif",   SHOCKED_MELODY },
    { "confused",   "emotion_confused.qgif",  CURIOUS_MELODY },
    { "thinking",   "emotion_thinking.qgif",  CURIOUS_MELODY },
    { "dizzy",      "emotion_dizzy.qgif",     SPOOKY_MELODY  },
    { "sleepy",     "emotion_sleepy.qgif",    nullptr        },
    { "yawn",       "action_yawn.qgif",       YAWN_MELODY    },
    { "peek",       "eye_peek.qgif",          nullptr        },
    { "scan",       "cyber_scanner.qgif",     BEEP_MELODY    },
    { "glitch",     "cyber_glitch.qgif",      SPOOKY_MELODY  },
    { "cat",        "theme_cat.qgif",         nullptr        },
    { "bee",        "theme_bee.qgif",         BEEP_MELODY    },
    { "ghost",      "theme_ghost.qgif",       SPOOKY_MELODY  },
    { "rocket",     "theme_rocket.qgif",      ROCKET_MELODY  },
    { "fire",       "theme_fire.qgif",        nullptr        },
};

// --- Display task state ---------------------------------------------------
enum NextMotion { MOTION_NORMAL, MOTION_FORCE, MOTION_SKIP };
static NextMotion    _nextMotion  = MOTION_NORMAL;
static String        _restoreFace;       // face to put back, "" = none
static String        _reactionFace;
static unsigned long _restoreAt   = 0;

static const Reaction *findReaction(const char *name) {
    for (const Reaction &r : REACTIONS) {
        if (strcasecmp(r.name, name) == 0) return &r;
    }
    return nullptr;
}

// Only interrupt the face or the clock; leave games, timers and menus alone.
// Automatic reactions show only on the face or the clock. One picked in the app also
// leaves menus and other screens, as PLAY does, but not setup, a timer or a game.
static bool canReact(bool manual) {
    switch (getDisplayState()) {
        case GIF_PLAYBACK:
        case HISTORY_TIME:
            return true;
        case BOOT_ANIM:
        case WIFI_SETUP:
        case CLAIM_PROMPT:
        case FRIEND_PROMPT:
        case TIMER_SET:
        case TIMER_RUNNING:
        case TREX_RUNNING:
        case FLAPPY_RUNNING:
        case CAR_RUNNING:
            return false;
        default:
            return manual;
    }
}

ReactionResult reactionRequest(const String &name) {
    const bool random = name.equalsIgnoreCase("random");
    const Reaction *r = random ? nullptr : findReaction(name.c_str());
    if (!r && !random) return REACTION_UNKNOWN;
    if (!canReact(true)) return REACTION_BUSY;

    NetworkEvent evt = {};
    evt.kind = NetworkEvent::REACTION;
    strlcpy(evt.text, random ? "random" : r->name, sizeof(evt.text));
    return (xQueueSend(networkEventQueue, &evt, 0) == pdTRUE) ? REACTION_QUEUED
                                                             : REACTION_BUSY;
}

String reactionNames() {
    String list;
    for (const Reaction &r : REACTIONS) {
        if (list.length() > 0) list += ',';
        list += r.name;
    }
    return list;
}

void reactionApply(const char *name, const char *why, bool manual) {
    const Reaction *r = findReaction(name);
    if (!r || !canReact(manual)) return;

    if (LittleFS.exists(String("/") + r->face)) {
        if (getFaceDurationSec() == 0) {
            // Face cycling is off, so nothing else would change the face back.
            if (_restoreFace.length() == 0) _restoreFace = gifPlayerGetCurrentFile();
            _reactionFace = r->face;
            _restoreAt    = millis() + RESTORE_FACE_MS;
        }
        _nextMotion = manual ? MOTION_FORCE : MOTION_NORMAL;
        displayPlayAnimation(r->face);   // head motion follows from the face change
    } else if (manual || !autoReactionsQuiet()) {
        servoOnFace(r->face);            // face deleted from flash: still move
    }

    const bool sound = manual || (autoReactionsGet().sound && !autoReactionsQuiet());
    if (r->melody && sound && getBuzzerVolume() > 0) {
        noTone(getPinBuzzer());
        rtttl::begin(getPinBuzzer(), r->melody);
    }
    autoReactionsNote(r->name, why);
}

void reactionApplyRequested(const char *name) {
    autoReactionsInteraction();
    if (strcasecmp(name, "random") == 0) name = autoReactionsPickMood();
    reactionApply(name, "you", true);
}

void reactionsTick(unsigned long now) {
    if (_restoreFace.length() == 0 || (long)(now - _restoreAt) < 0) return;
    if (getDisplayState() == GIF_PLAYBACK && gifPlayerGetCurrentFile() == _reactionFace) {
        _nextMotion = MOTION_SKIP;
        gifPlayerSetFile(_restoreFace);
    }
    _restoreFace = "";
}

void reactionsOnFace(const String &faceFile, bool byItself) {
    if (byItself) return;
    const NextMotion motion = _nextMotion;
    _nextMotion = MOTION_NORMAL;
    if (motion == MOTION_SKIP) return;
    if (motion == MOTION_NORMAL && autoReactionsQuiet()) return;
    servoOnFace(faceFile);
}
