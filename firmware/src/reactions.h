// ==========================================================================
//  PommAI -- Named reactions (face + head motion + sound)
// ==========================================================================
#ifndef REACTIONS_H
#define REACTIONS_H

#include <Arduino.h>

enum ReactionResult {
    REACTION_QUEUED,
    REACTION_UNKNOWN,   // no reaction with that name
    REACTION_BUSY       // a game, timer, menu or prompt is on screen
};

// Ask for a reaction by name, e.g. "happy", or "random". Safe from any task.
ReactionResult reactionRequest(const String &name);

// Comma-separated names of every reaction.
String reactionNames();

// --- Display task only ----------------------------------------------------

// Perform a reaction now. A manual one always moves and makes its sound;
// an automatic one respects quiet hours and the automatic-sound setting.
void reactionApply(const char *name, const char *why, bool manual = false);

// Perform a reaction queued by reactionRequest().
void reactionApplyRequested(const char *name);

// Put the previous face back after a reaction when face cycling is off.
void reactionsTick(unsigned long now);

// GIF player callback: move the head to suit a face that was asked for. Faces
// that only come up in turn do not move it.
void reactionsOnFace(const String &faceFile, bool byItself);

#endif // REACTIONS_H
