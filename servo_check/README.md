# PommAI Servo Check

A step-by-step checkup for the pan and tilt servos. It finds out whether a servo that will not move has a problem in the firmware, the board, the wiring, the power or the servo itself, and says what to fix.

It is a single file with nothing to install: open `index.html` in **Chrome or Edge on a computer** (double-click it), then connect over **Bluetooth** or a **USB cable**. *Try without a robot* shows how it works.

## What it checks

| Step | How | Finds |
| :--- | :--- | :--- |
| 1. Connect | Bluetooth or USB | |
| 2. Robot health | `INFO` | Firmware that does not answer, restarts from a power dip (brownout), low memory |
| 3. Servo outputs | `SERVO:STATUS`, `AUTO:GET` | An output that is off because its pin is in use, head movement switched off |
| 4. Signal on the pins | `SERVO:MEASURE` | Whether the right pulses really leave GPIO 1 and GPIO 2 |
| 5. Link speed | 10 × `SERVO:STATUS` | A slow link that makes the head lag |
| 6. Wiring and power | Questions and a diagram | 3.3 V instead of 5 V, a USB-C charger on a cut cable (gives 0 V), a missing common ground, a USB data wire used for power, twisted joints, no capacitor |
| 7. Axis test | `SERVO:TEST` | Which servo moves, hums or does nothing |
| 8. Slow sweep | A position every 0.1 s for 30 s | Whether the servos move with a signal the whole time |
| 9. Holding force | The head held straight for 15 s | Whether a servo has power, even if you cannot see it move |
| 10. Touch sensor | Touch counts over 15 s | A sensor that fires by itself and moves the head |
| 11. Servo type | A question | Continuous-rotation (360°) servos, which cannot hold an angle |

At the top, the result names the main problem and how to fix it. The **Report** at the bottom collects everything measured and answered, without the robot's ID, to copy or save for whoever is helping.

The robot needs the current firmware: `SERVO:MEASURE` and the counts of moves, touches and blips in `SERVO:STATUS` are recent.

Over USB, *Robot messages* shows everything the robot logs, including each touch, screen change, face and gesture.

## The most common faults

- **The board sends a correct signal (step 4) but the servos stay silent:** the servos have no power or no ground.
  - A **USB-C charger** gives no voltage to a cut cable; use a USB-A charger, a USB-C breakout with 5.1 kΩ resistors, or the board's 5V pad.
  - With a **separate supply**, its ground (−) must also be joined to the board's G pad.
- **A servo hums but does not turn:** the supply is too weak, or the gears are jammed.
- **The robot restarts when the servos move:** add a 470 µF capacitor across the servo 5 V and ground.
