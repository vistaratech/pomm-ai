// ==========================================================================
//  PommAI -- Pan servo motion task
// ==========================================================================
#ifndef SERVO_MOTION_H
#define SERVO_MOTION_H

#include <Arduino.h>

// --- Wiring and tuning: adjust these to match the assembled head ----------
#define SERVO_PAN_PIN          3      // signal wire (free on XIAO and Super Mini)
#define SERVO_PAN_LIMIT_DEG    60     // furthest turn each way; protects the head cable
#define SERVO_PAN_TRIM_DEG     0      // added to every angle so that 0 faces forward
#define SERVO_PAN_REVERSED     false  // true if the head turns the wrong way
#define SERVO_US_PER_DEG       10.6f  // pulse width per degree (SG90 / MG90S)
#define SERVO_MAX_DEG_PER_SEC  240    // speed cap; softens current spikes

enum ServoGesture : uint8_t {
    SERVO_CENTER,
    SERVO_PERK,      // small quick acknowledgement
    SERVO_WIGGLE,    // happy
    SERVO_SHAKE,     // "no" / angry
    SERVO_STARTLE,   // surprised jerk
    SERVO_DROOP,     // slow turn away and back
    SERVO_LOOK,      // look to both sides
    SERVO_PEEK,      // long look to one side
    SERVO_SCAN,      // full sweep
    SERVO_SWAY,      // gentle rocking
    SERVO_GLANCE,    // subtle look aside, for idle moments
    SERVO_TREMBLE,   // rapid little shiver
    SERVO_DOUBLE,    // double take
    SERVO_DANCE,     // rhythmic turns
    SERVO_BUZZ,      // restless zigzag
    SERVO_LAUGH,     // quick chuckle
    SERVO_GESTURE_COUNT
};

// Attach the servo, face forward and start the motion task.
// Leaves the servo disabled if its pin is already used by something else.
void servoMotionInit();

// True while the servo is attached and head movement is switched on.
bool servoMotionReady();

// Switch head movement on or off. Off returns the head to the centre.
void servoMotionSetEnabled(bool enabled);

// All of these are safe to call from any task and return immediately.
// A new command smoothly takes over from the one in progress.
void servoPlay(ServoGesture gesture);
void servoLookAt(int deg);                    // turn to an angle and stay there
void servoOnFace(const String &faceFile);     // play the gesture for a face, if it has one

#endif // SERVO_MOTION_H
