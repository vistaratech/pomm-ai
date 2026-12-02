// ==========================================================================
//  PommAI -- Reaction commands implementation
// ==========================================================================
#include "reactions_api.h"
#include "auto_reactions.h"
#include "reactions.h"
#include "reactions_page.h"   // generated from web_ui/reactions.html
#include "servo_motion.h"
#include "input_task.h"
#include "settings.h"

#include <ArduinoJson.h>

static String settingsReply() {
    const AutoSettings s  = autoReactionsGet();
    const AutoStatus   st = autoReactionsStatus();

    JsonDocument doc;
    doc["on"]   = s.enabled;
    doc["snd"]  = s.sound;
    doc["mov"]  = s.motion;
    doc["trg"]  = s.triggers;
    doc["sty"]  = s.style;
    doc["gap"]  = s.gapSec;
    doc["lon"]  = s.lonelyMin;
    doc["q"]    = s.quiet;
    doc["qs"]   = s.quietStart;
    doc["qe"]   = s.quietEnd;
    doc["qnow"] = st.quietNow ? 1 : 0;
    doc["srv"]  = servoMotionReady() ? 1 : 0;
    doc["lim"]  = SERVO_PAN_LIMIT_DEG;
    doc["tlt"]  = servoTiltAttached() ? SERVO_TILT_LIMIT_DEG : 0;   // 0 = no tilt servo
    doc["fd"]   = getFaceDurationSec();   // seconds per face when faces change by themselves, 0 = never
    if (st.last[0]) {
        doc["last"] = st.last;
        doc["why"]  = st.why;
        doc["ago"]  = st.agoSec;
    }
    String out = "AUTO:";
    String json;
    serializeJson(doc, json);
    return out + json;
}

// Out-of-range numbers fit the field first; autoReactionsSet() clamps the rest.
template <typename T>
static void readNumber(JsonVariantConst v, T &field, long max) {
    if (v.is<bool>()) {
        field = v.as<bool>() ? 1 : 0;
    } else if (v.is<long>()) {
        field = (T)constrain(v.as<long>(), 0L, max);
    }
}

static String settingsSet(const String &json) {
    JsonDocument doc;
    if (deserializeJson(doc, json) || !doc.is<JsonObject>()) return "ERR:AUTO_JSON";

    AutoSettings s = autoReactionsGet();
    readNumber(doc["on"],  s.enabled,    1);
    readNumber(doc["snd"], s.sound,      1);
    readNumber(doc["mov"], s.motion,     1);
    readNumber(doc["trg"], s.triggers,   255);
    readNumber(doc["sty"], s.style,      255);
    readNumber(doc["gap"], s.gapSec,     65535);
    readNumber(doc["lon"], s.lonelyMin,  65535);
    readNumber(doc["q"],   s.quiet,      1);
    readNumber(doc["qs"],  s.quietStart, 255);
    readNumber(doc["qe"],  s.quietEnd,   255);
    autoReactionsSet(s);
    if (doc["fd"].is<long>()) setFaceDurationSec((uint16_t)constrain(doc["fd"].as<long>(), 0L, 3600L));
    return settingsReply();
}

// Whole-string number, e.g. "-20". Leaves value alone and returns false if not.
static bool parseNumber(String text, long &value) {
    text.trim();
    char *end = nullptr;
    long v = strtol(text.c_str(), &end, 10);
    if (text.length() == 0 || *end != '\0') return false;
    value = v;
    return true;
}

static String servoStatus() {
    return String("OK:SERVO:STATUS pan=GPIO") + SERVO_PAN_PIN + (servoPanAttached() ? ":ready" : ":off") +
           " tilt=GPIO" + SERVO_TILT_PIN + (servoTiltAttached() ? ":ready" : ":off") +
           " movement=" + (autoReactionsGet().motion ? "on" : "off") +
           " hold=" + (servoTiltHeld() ? "on" : "off") +
           " moves=" + servoMoveCount() + " touches=" + touchDownCount() + " blips=" + touchBlipCount();
}

static String servoCommand(const String &arg) {
    if (arg.equalsIgnoreCase("STATUS")) return servoStatus();
    if (arg.equalsIgnoreCase("RELAX")) {
        servoRelaxAll();
        return "OK:SERVO:RELAX";
    }
    if (!servoMotionReady()) return "ERR:SERVO_OFF";

    autoReactionsInteraction();
    if (arg.equalsIgnoreCase("MEASURE")) {
        ServoPulses p = servoMeasure();
        return "OK:SERVO:MEASURE pan want " + String(p.panWant) + " got " + String(p.panGot) +
               ", tilt want " + String(p.tiltWant) + " got " + String(p.tiltGot) + " us, PWM " +
               String(p.panHz) + " and " + String(p.tiltHz) + " Hz";
    }
    if (arg.equalsIgnoreCase("TEST")) {
        servoPlay(SERVO_TEST);
        return "OK:SERVO:TEST";
    }
    if (arg.equalsIgnoreCase("CENTER")) {
        servoLookAt(0, 0);
        return "OK:SERVO:0,0";
    }

    long pan = 0;
    long tilt = 0;
    const int comma = arg.indexOf(',');
    if (comma < 0) {
        if (!parseNumber(arg, pan)) return "ERR:SERVO_ARG:" + arg;
        pan = constrain(pan, -SERVO_PAN_LIMIT_DEG, SERVO_PAN_LIMIT_DEG);
        servoLookPan((int)pan);
        return "OK:SERVO:" + String(pan);
    }
    if (!parseNumber(arg.substring(0, comma), pan) || !parseNumber(arg.substring(comma + 1), tilt)) {
        return "ERR:SERVO_ARG:" + arg;
    }
    pan  = constrain(pan, -SERVO_PAN_LIMIT_DEG, SERVO_PAN_LIMIT_DEG);
    tilt = constrain(tilt, -SERVO_TILT_LIMIT_DEG, SERVO_TILT_LIMIT_DEG);
    servoLookAt((int)pan, (int)tilt);
    return "OK:SERVO:" + String(pan) + "," + String(tilt);
}

bool reactionsCommand(const String &cmd, String &reply) {
    if (cmd.startsWith("REACT:")) {
        String name = cmd.substring(6);
        name.trim();
        if (name.equalsIgnoreCase("LIST")) {
            reply = "REACTIONS:" + reactionNames();
            return true;
        }
        switch (reactionRequest(name)) {
            case REACTION_QUEUED:  reply = "OK:REACT:" + name;        break;
            case REACTION_BUSY:    reply = "ERR:BUSY:" + name;        break;
            case REACTION_UNKNOWN: reply = "ERR:NO_REACTION:" + name; break;
        }
        return true;
    }
    if (cmd.startsWith("SERVO:")) {
        String arg = cmd.substring(6);
        arg.trim();
        reply = servoCommand(arg);
        return true;
    }
    if (cmd.startsWith("AUTO:SET:")) {
        reply = settingsSet(cmd.substring(9));
        return true;
    }
    if (cmd == "AUTO:GET") {
        reply = settingsReply();
        return true;
    }
    return false;
}

void reactionsApiInit(AsyncWebServer &server) {
    server.on("/reactions", HTTP_GET, [](AsyncWebServerRequest *request) {
        AsyncWebServerResponse *page = request->beginResponse(
            200, "text/html", REACTIONS_PAGE_GZ, sizeof(REACTIONS_PAGE_GZ));
        page->addHeader("Content-Encoding", "gzip");
        page->addHeader("Cache-Control", "no-cache");
        request->send(page);
    });

    server.on("/api/reactions", HTTP_POST, [](AsyncWebServerRequest *request) {
        String reply;
        if (!request->hasParam("c") ||
            !reactionsCommand(request->getParam("c")->value(), reply)) {
            request->send(400, "text/plain", "ERR:COMMAND");
            return;
        }
        request->send(200, "text/plain", reply);
    });
}
