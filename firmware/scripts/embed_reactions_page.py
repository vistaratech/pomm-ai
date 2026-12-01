"""
PlatformIO pre-build script: embed web_ui/reactions.html in the firmware.

The same HTML file works opened straight from a computer (Bluetooth or USB) and
served by the robot at /reactions (Wi-Fi), so it is kept in one place and
compressed into src/reactions_page.h here. That header is generated: edit the
HTML file instead.
"""

Import("env")
import gzip
import os

project = env.subst("$PROJECT_DIR")
source = os.path.join(project, "..", "web_ui", "reactions.html")
target = os.path.join(project, "src", "reactions_page.h")

with open(source, "rb") as f:
    html = f.read().replace(b"\r\n", b"\n")
data = gzip.compress(html, 9, mtime=0)

lines = [
    "// Generated from web_ui/reactions.html by scripts/embed_reactions_page.py",
    "#pragma once",
    "#include <Arduino.h>",
    "",
    "static const uint8_t REACTIONS_PAGE_GZ[] PROGMEM = {",
]
for i in range(0, len(data), 16):
    lines.append("    " + ",".join("0x%02x" % b for b in data[i:i + 16]) + ",")
lines += ["};", ""]
text = "\n".join(lines)

current = None
if os.path.exists(target):
    with open(target, "r", newline="") as f:
        current = f.read()
if current != text:
    with open(target, "w", newline="") as f:
        f.write(text)
print("[embed] reactions.html: %d bytes -> %d compressed" % (len(html), len(data)))
