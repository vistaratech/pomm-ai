// ==========================================================================
//  PommAI -- Reaction commands, shared by Wi-Fi, Bluetooth and USB serial
// ==========================================================================
#ifndef REACTIONS_API_H
#define REACTIONS_API_H

#include <Arduino.h>
#include <ESPAsyncWebServer.h>

//   REACT:<name>      perform a reaction      -> OK:REACT:<name>
//   REACT:RANDOM      pick one to suit the style
//   REACT:LIST        list the names          -> REACTIONS:hello,wave,...
//   SERVO:<degrees>   turn the head           -> OK:SERVO:<degrees>
//   SERVO:CENTER      face forward
//   AUTO:GET          settings and status     -> AUTO:{json}
//   AUTO:SET:{json}   change some settings    -> AUTO:{json}
//
// Errors start with ERR:. The robot also sends EVENT:REACT:<name>:<why> over
// Bluetooth and serial whenever it reacts.
//
// Returns false, leaving reply alone, if cmd is not one of these.
bool reactionsCommand(const String &cmd, String &reply);

//   GET  /reactions            control page
//   POST /api/reactions?c=     run a command, replies in plain text
void reactionsApiInit(AsyncWebServer &server);

#endif // REACTIONS_API_H
