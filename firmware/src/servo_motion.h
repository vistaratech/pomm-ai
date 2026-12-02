// ==========================================================================
//  PommAI -- Pan and tilt servo motion task
// ==========================================================================
#ifndef SERVO_MOTION_H
#define SERVO_MOTION_H

#include <Arduino.h>

// --- Wiring and tuning: adjust these to match the assembled head ----------
// Pins are for the ESP32-C3 Super Mini and must differ from the touch (GPIO 3),
// display (GPIO 4 and 5) and relay (GPIO 7 and 10) pins. The XIAO ESP32-C3 has no
// GPIO 1 pin, so move the pan servo to another free pin there. GPIO 2 is a boot
// strapping pin: if uploading fails, unplug the tilt signal wire while you upload.
#define SERVO_PAN_PIN          1      // signal wire
#define SERVO_PAN_LIMIT_DEG    60     // furthest turn each way; protects the head cable
#define SERVO_PAN_TRIM_DEG     0      // added to every angle so that 0 faces forward
#define SERVO_PAN_REVERSED     false  // true if the head turns the wrong way

#define SERVO_TILT_PIN         2      // signal wire
#define SERVO_TILT_LIMIT_DEG   25     // furthest tilt up and down; keeps the head off the base
#define SERVO_TILT_TRIM_DEG    0      // added to every angle so that 0 is level
#define SERVO_TILT_REVERSED    false  // true if up and down are swapped
// At rest both servos get no signal. A servo that is held can shake or creep (a weak
// supply, or a continuous-rotation servo), so set this to true only if the head
// droops when it rests.
#define SERVO_TILT_HOLD        false

#define SERVO_US_PER_DEG       10.6f  // pulse width per degree (SG90 / MG90S)
#define SERVO_MAX_DEG_PER_SEC  240    // speed cap for gestures; softens current spikes
#define SERVO_FOLLOW_DEG_PER_SEC 400  // speed cap when following the slider or a drag

enum ServoGesture : uint8_t {
    SERVO_CENTER,
    SERVO_PERK,      // small quick acknowledgement
    SERVO_NOD,       // "yes"
    SERVO_WIGGLE,    // happy
    SERVO_SHAKE,     // "no" / angry
    SERVO_STARTLE,   // surprised jerk back
    SERVO_DROOP,     // head sinks and comes back
    SERVO_YAWN,      // slow stretch up, then down
    SERVO_LOOK,      // look up to both sides
    SERVO_PEEK,      // long look to one side
    SERVO_SCAN,      // full sweep
    SERVO_SWAY,      // gentle rocking
    SERVO_GLANCE,    // subtle look aside, for idle moments
    SERVO_TREMBLE,   // rapid little shiver
    SERVO_DOUBLE,    // double take
    SERVO_DANCE,     // rhythmic turns
    SERVO_BUZZ,      // restless zigzag
    SERVO_LAUGH,     // quick bobbing chuckle
    SERVO_TEST,      // each axis on its own, for checking the wiring
    SERVO_GESTURE_COUNT
};

// Attach the servos, face forward and start the motion task. A servo whose pin
// is already used by something else is left out; the other one still works.
void servoMotionInit();

// True while head movement is switched on and at least one servo is attached.
bool servoMotionReady();

// Whether each servo's output was set up. This cannot tell whether a servo is
// really connected: hobby servos send nothing back.
bool servoPanAttached();
bool servoTiltAttached();

// Turns the head a little and measures the pulses really present on each pin, in
// microseconds (0 = none). Tells a dead pin or a short from a servo without power.
// Takes about a second; not for the servo or display task.
struct ServoPulses { uint32_t panWant, panGot, tiltWant, tiltGot, panHz, tiltHz; };
ServoPulses servoMeasure();

// Switch head movement on or off. Off returns the head to the centre.
void servoMotionSetEnabled(bool enabled);

// Stops the pulses on both servos now, so that both go limp, including the tilt
// that is otherwise held at rest. The next move turns them on again.
void servoRelaxAll();
bool servoTiltHeld();          // the tilt is receiving pulses at rest
uint32_t servoMoveCount();     // moves started since power on, for finding unwanted ones

// All of these are safe to call from any task and return immediately.
// A new command smoothly takes over from the one in progress.
void servoPlay(ServoGesture gesture);
void servoLookAt(int pan, int tilt);          // turn there and stay
void servoLookPan(int pan);                   // same, leaving the tilt where it is
void servoOnFace(const String &faceFile);     // play the gesture for a face, if it has one

#endif // SERVO_MOTION_H
