// ==========================================================================
//  PommAI -- Reaction commands implementation
// ==========================================================================
#include "reactions_api.h"
#include "auto_reactions.h"
#include "reactions.h"
#include "reactions_page.h"   // generated from web_ui/reactions.html
#include "servo_motion.h"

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
    return settingsReply();
}

static String servoCommand(const String &arg) {
    if (!servoMotionReady()) return "ERR:SERVO_OFF";

    long deg = 0;
    if (!arg.equalsIgnoreCase("CENTER")) {
        char *end = nullptr;
        deg = strtol(arg.c_str(), &end, 10);
        if (arg.length() == 0 || *end != '\0') return "ERR:SERVO_ARG:" + arg;
        deg = constrain(deg, -SERVO_PAN_LIMIT_DEG, SERVO_PAN_LIMIT_DEG);
    }
    servoLookAt((int)deg);
    autoReactionsInteraction();
    return "OK:SERVO:" + String(deg);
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
