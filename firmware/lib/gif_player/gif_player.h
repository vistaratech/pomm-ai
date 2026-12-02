#ifndef GIF_PLAYER_H
#define GIF_PLAYER_H

#include <Arduino.h>
#include <U8g2lib.h>
#include "gif_types.h"

// Mount LittleFS and store the display pointer for rendering.
bool gifPlayerInit(U8G2 *display);

// Return true if at least one .qgif file exists on LittleFS.
bool gifPlayerHasFiles();

// Return the filename of the first .qgif file found (empty if none).
String gifPlayerGetFirstFile();

// Build (or rebuild) the internal shuffle bag by scanning LittleFS for
// .qgif files and applying a Fisher-Yates shuffle.  Call once after init
// and again whenever files are added/removed.
void gifPlayerBuildShuffleBag();

// Return the next filename from the shuffle bag.  When the bag is
// exhausted it is automatically reshuffled (the last-played file is kept
// away from position 0 to avoid immediate repeats at the boundary).
String gifPlayerNextShuffle();

// Enable auto-advance: after each GIF has looped 'loopsPerGif' times the
// player automatically switches to the next file from the shuffle bag.
// Pass 0 to disable auto-advance (default).
void gifPlayerSetAutoAdvance(uint8_t loopsPerGif);

// Set time in seconds each face is displayed before cycling (default 30s; 0 = disabled)
void gifPlayerSetFaceDuration(uint16_t seconds);
uint16_t gifPlayerGetFaceDuration();

// Scan LittleFS for all .qgif files and keep list sorted
void gifPlayerScanFiles();

// Cycle through all files in order one by one
String gifPlayerNextSequential();

// Request a file change (takes effect on next tick).
// Pass an empty string to stop playback.
void gifPlayerSetFile(const String &filename);

// Called from the display task each time a face starts playing. byItself is
// true when the player moved on to the next face on its own, rather than being
// asked to.  Keep the callback short.  Pass nullptr to disable.
void gifPlayerSetFaceCallback(void (*callback)(const String &filename, bool byItself));

// Return the filename currently being played (empty if idle).
String gifPlayerGetCurrentFile();

// Shows the current face again from its start, after another screen covered it. It is
// not a new face, so it does not move the head. False if there is none to show.
bool gifPlayerReplayCurrent();

// Set playback speed divisor (1 = normal, 2 = 2x, etc.).
void gifPlayerSetSpeed(uint16_t divisor);

// Return the current playback speed divisor.
uint16_t gifPlayerGetSpeed();

// Set a PROGMEM idle animation to play between each random GIF.
// The idle animation plays once after each GIF finishes its loops,
// before the next GIF starts.  Pass nullptr to disable.
void gifPlayerSetIdleAnimation(const AnimatedGIF *idle);

// No .qgif on flash: start idle animation so GIF_PLAYBACK keeps updating after a text screen.
void gifPlayerStartIdleIfNoUserGifs();

// Non-blocking tick -- call from loop().
// Renders the next frame when timing is due.
void gifPlayerTick();

// Render a raw 128x64 monochrome bitmap to the display.
// Uses U8G2 drawBitmap(); rotation follows default R0 and flip-mode setting.
// frameData may be inverted in-place for polarity — caller must not reuse
// the buffer for another frame without refilling it first.
// Shared by both the PROGMEM boot animation and file-based playback.
void gifRenderFrame(U8G2 *display, uint8_t *frameData,
                    uint16_t width, uint16_t height);

#endif // GIF_PLAYER_H
