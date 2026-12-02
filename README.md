# PommAI (பொம்மை) -- Smart AI Desktop Robot Companion 🤖

> **Cute Animated Desktop Robot Companion:** Featuring 52 fluid animated expressions, capacitive touch interaction, Real-Time Clock (RTC), Pomodoro productivity timer, weather display, and retro mini-games. Powered by the **Seeed Studio XIAO ESP32-C3**.

> [!NOTE]
> **Looking for the Motorcycle Navigation HUD project?**  
> The **BikeBuddy 2.0** motorcycle turn-by-turn navigation HUD has been moved to its own dedicated standalone project folder: [BikeBuddy](../BikeBuddy/README.md).

---

## 🌟 Overview & Key Features

PommAI (பொம்மை) is a compact, autonomous desktop AI companion robot designed to bring personality, companionship, and utility to your workspace.

1. **🤖 52 Fluid Animated Expressions:**
   - 52 unique emotion animations (happy, thinking, wink, sleepy, excited, curious, dance, etc.). The face you pick stays; turn on *Change faces by itself* to cycle through them.
   - Optimized high-performance binary frame player (`QGIF`) rendering directly from LittleFS to SPI OLED/TFT display.
   - Operates 100% offline without needing active Wi-Fi or cloud connections.

2. **👆 Capacitive Touch Interaction:**
   - Single tap on the head: Instantly changes mood/expression.
   - Double tap: Switches to Real-Time Clock & Pomodoro timer mode.
   - Long press: Enters retro game selector (T-Rex Runner, Flappy Bird).

3. **⏰ Workspace Productivity Tools:**
   - **Real-Time Clock (RTC):** Clean digital clock with date, day, and battery indicator.
   - **Pomodoro Timer:** 25-minute focus session with buzzer alerts and break reminders.
   - **Wi-Fi NTP Auto-Sync:** Automatically updates time when connected to local Wi-Fi.

4. **🌐 Embedded Web Dashboard:**
   - Onboard HTTP Web Server hosted directly on the ESP32-C3 (`http://192.168.4.1` or local mDNS).
   - Allows changing faces, adjusting animation speeds, uploading custom graphics, and controlling settings directly from your browser.

---

## 🛠️ Hardware Specifications

| Component | Specification | Purpose |
| :--- | :--- | :--- |
| **Microcontroller (MCU)** | **Seeed Studio XIAO ESP32-C3** | 160MHz 32-bit RISC-V, Wi-Fi 2.4GHz, Bluetooth 5.0 LE, 4MB Flash |
| **Display** | **0.96" / 1.3" I2C OLED or 1.69" IPS TFT** | High-contrast display for robot eyes & widgets |
| **Power Input** | Native USB Type-C | Continuous desktop USB power or 3.7V LiPo battery |
| **Touch Sensor** | TTP223 Capacitive Touch Module (GPIO 3) | Head touch detection |
| **Audio (optional)** | Passive Buzzer | Not fitted by default. Choose its GPIO on the dashboard to turn sounds on |
| **Pan Servo** | SG90 / MG90S positional servo (GPIO 1) | Turns the head left and right |
| **Tilt Servo** | SG90 / MG90S positional servo (GPIO 2) | Tilts the head up and down |

### Servo wiring

| Servo wire | Pan (left and right) | Tilt (up and down) |
| :--- | :--- | :--- |
| Signal (orange / yellow) | GPIO 1 | GPIO 2 |
| Power (red) | 5V, **not** 3.3V | 5V, **not** 3.3V |
| Ground (brown / black) | GND, shared with the ESP32-C3 | GND, shared with the ESP32-C3 |

Default pins, for the ESP32-C3 Super Mini: touch 3, display SCL 4 and SDA 5, pan servo 1, tilt servo 2, relays 7 and 10, no buzzer. The XIAO ESP32-C3 does not break out GPIO 1, so change `SERVO_PAN_PIN` in `firmware/src/servo_motion.h` there. GPIO 2 is a boot strapping pin: if uploading fails, unplug the tilt signal wire while you upload.

Put a 470 µF or larger capacitor across 5V and GND next to the servos, and use a supply that can give at least 2 A. Use positional (180°) servos; a continuous-rotation servo cannot hold an angle.

**If one axis does not move**, send `SERVO:STATUS` and then `SERVO:TEST`, which moves pan alone and then tilt alone. `SERVO:MEASURE` reads the pulses on the pins themselves: if each `got` is close to its `want`, the board is fine and the fault is in the servo's wiring or power. If the status says `ready` but the servo stays still, check its signal wire, 5V and ground, or swap the two servo plugs: if the fault follows the servo, the servo is faulty; if it stays with the axis, it is the wiring or pin.

**For a full checkup**, open [`servo_check/index.html`](servo_check/index.html) in Chrome or Edge and connect over Bluetooth or USB. It checks the board, measures the signal on the servo pins, asks about the wiring and power, and names the fault.

**If a servo moves by itself**, send `SERVO:STATUS` twice, a little apart. If `moves` or `touches` goes up, the robot is moving it: `touches` going up by itself means the touch sensor is triggering. If neither goes up, send `SERVO:RELAX`, which stops the signal to both servos. A servo that still moves after that has a wiring, power or ground fault.

Both servos get no signal at rest, about a quarter of a second after each move, so that they do not shake or creep. If the head droops when it rests, set `SERVO_TILT_HOLD` to `true` in `firmware/src/servo_motion.h` to keep holding the tilt; if the tilt then moves by itself, check its 5 V supply, and that it is a positional (180°) servo.

### Head motion and reactions

Send these over Bluetooth or USB serial (115200 baud, newline-terminated):

| Command | Effect |
| :--- | :--- |
| `SERVO:CENTER` | Face forward and level |
| `SERVO:30,10` | Turn to pan 30 and tilt 10: pan from -60 to 60, tilt from -25 (down) to 25 (up) |
| `SERVO:30` | Pan only, keeping the tilt |
| `SERVO:TEST` | Move pan alone, then tilt alone |
| `SERVO:STATUS` | Show each servo's pin and output, and counts since power on of moves, touches, and blips too short to be a finger (ignored) |
| `SERVO:RELAX` | Stop the signal to both servos, so that both go limp, until the next move |
| `SERVO:MEASURE` | Measure the pulses really present on each servo pin |
| `REACT:happy` | Play a face, head motion and sound together |
| `REACT:RANDOM` | Pick one that suits the current personality |
| `REACT:LIST` | List every reaction name (37 of them) |
| `AUTO:GET` | Show the automatic reaction settings and status |
| `AUTO:SET:{"on":0}` | Change settings; send only the ones to change |
| `AUTO:SET:{"fd":30}` | Change faces by themselves every 30 seconds; `0`, the default, keeps the face you pick |

Over Wi-Fi, send the same text to `POST /api/reactions?c=<command>`.

### Automatic reactions

The robot also reacts by itself, with no touch:

| Trigger | What it does |
| :--- | :--- |
| Random moods | Picks one to suit its personality: Calm, Balanced, Playful or Grumpy |
| Little glances | Small head movements in between |
| Time of day | Morning, lunch, evening and night greetings, and an hourly nod |
| Being alone | Sulks after 10 minutes, cheers up when someone returns |
| Connections | Startup, phone connecting or leaving, Wi-Fi changes |
| Smart home | When a relay switches |

Quiet hours (11 pm to 7 am by default) stop automatic movement and sound. They need the clock to be set.

With *React without being touched* and *Change faces by itself* both off, the robot does nothing by itself: the face, the head and the screens change only when you use the app or touch it. A reaction you pick shows for 8 seconds and then goes back to the face you chose. Reactions you pick also leave menus and other screens, but not setup, a timer or a game.

### Reactions control page

One file, [`web_ui/reactions.html`](web_ui/reactions.html), works in three ways:

- **Wi-Fi:** open `http://yuyk.local/reactions`, or the robot's IP address followed by `/reactions`.
- **Bluetooth or USB:** open the file in Chrome or Edge on a computer.
- **No robot:** open the file and choose *Try without a robot*.

The web companion in `web/` has the same controls on its **Reactions** screen, over Bluetooth or USB. Drag the robot's head there to move the real one.

`reactions.html` is built into the firmware, so upload the firmware again after editing it.

- **Pins, travel limits, centre trims and directions:** `firmware/src/servo_motion.h`
- **Gestures, and which face uses which:** `firmware/src/servo_motion.cpp`
- **Reactions and their sounds:** `firmware/src/reactions.cpp`
- **Automatic triggers, moods and default settings:** `firmware/src/auto_reactions.cpp`

---

## 📂 Repository Directory Map

```text
PommAI/
├── firmware/                 # ESP32-C3 Firmware (PlatformIO)
│   ├── lib/
│   │   ├── gif_player/       # Optimized QGIF binary animation engine
│   │   └── web_dashboard/    # On-board AsyncWebServer & REST API
│   ├── src/
│   │   ├── ble_task.cpp      # Bluetooth Low Energy service & commands
│   │   ├── display_task.cpp  # FreeRTOS display state machine & face selector
│   │   ├── servo_motion.cpp  # Pan and tilt servo task, gestures & face-to-gesture map
│   │   ├── reactions.cpp     # Named reactions (face + head motion + sound)
│   │   ├── auto_reactions.cpp # Reactions that need no touch
│   │   ├── reactions_api.cpp # Reaction commands for Wi-Fi, Bluetooth and USB
│   │   ├── time_manager.cpp  # RTC sync & NTP timezone handling
│   │   └── main.cpp          # FreeRTOS task launcher & hardware setup
│   ├── data/                 # On-chip Web Dashboard (HTML, JS, CSS, LittleFS)
│   └── platformio.ini        # Build flags, COM port & partition table
├── web/                      # Phone / Desktop Web Companion (Vite + TypeScript)
│   ├── src/
│   │   ├── main.ts           # Companion controller & BLE tools
│   │   └── style.css         # Modern dark dashboard styling
│   └── index.html            # Web dashboard interface
├── 3D_Models/                # 3D Printable desktop stands & robot body shell
└── README.md                 # Complete project documentation
```

---

## 🚀 Getting Started & Flashing Firmware

1. **Open in VS Code with PlatformIO:**
   ```bash
   git clone https://github.com/vistaratech/pomm-ai.git
   cd pomm-ai
   ```

2. **Connect ESP32-C3 via USB Type-C:**
   Verify COM port in Device Manager.

3. **Upload Firmware:**
   ```bash
   pio run -d firmware -e seeed_xiao_esp32c3 -t upload
   ```

4. **Upload LittleFS Filesystem (52 Animation Faces):**
   ```bash
   pio run -d firmware -e seeed_xiao_esp32c3 -t uploadfs
   ```

---

## 📜 License & Credits

Developed with ❤️ by Yohesh & Vistara Tech.  
Open-source under the [MIT License](LICENSE).
