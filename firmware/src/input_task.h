// ==========================================================================
//  QBIT -- Input task (touch gesture state machine)
// ==========================================================================
#ifndef INPUT_TASK_H
#define INPUT_TASK_H

// FreeRTOS task: polls touch sensor and emits gesture events.
// Priority 3, stack 2048 bytes.
void inputTask(void *param);

// Touches since power on, for finding a sensor that triggers by itself.
#include <stdint.h>
uint32_t touchDownCount();
uint32_t touchBlipCount();    // brief blips ignored as interference

#endif // INPUT_TASK_H
