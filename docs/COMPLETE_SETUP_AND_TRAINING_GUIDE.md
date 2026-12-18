# Physical Atari (Feetech STS3215) — Complete Setup, Calibration, Training & GPU Compute Guide

This is the end-to-end operations manual for bringing up a Physical Atari rig from scratch — from bare Feetech STS3215 servos and an ESP32 CX40 bridge to camera/AprilTag calibration, real-hardware RL training, evaluation, and migrating to an **NVIDIA RTX 3060 (12 GB VRAM)**.

It also documents every pitfall we encountered and solved when bringing up our single-machine setup (laptop + external HDMI monitor + Kreo Owl webcam + 12 V STS3215 Robotroller + ESP32).

---

## Table of Contents

1. [Hardware Architecture (Single-Machine + Monitor Setup)](#1-hardware-architecture-single-machine--monitor-setup)
2. [What We Did & Real Pitfalls Caught During Bring-Up](#2-what-we-did--real-pitfalls-caught-during-bring-up)
3. [Software & Environment Installation](#3-software--environment-installation)
4. [Servo Bus Bring-Up (IDs, Baud Rate, Limits, Telemetry)](#4-servo-bus-bring-up-ids-baud-rate-limits-telemetry)
5. [Mechanical Servo Calibration](#5-mechanical-servo-calibration)
6. [ESP32 CX40 Joystick Bridge Setup](#6-esp32-cx40-joystick-bridge-setup)
7. [Camera & AprilTag Calibration](#7-camera--apriltag-calibration)
8. [Preflight, Launch & Monitoring Runbook](#8-preflight-launch--monitoring-runbook)
9. [Evaluation & Fine-Tuning](#9-evaluation--fine-tuning)
10. [Compute, Batch Size & VRAM Study (RTX 3050 4 GB → RTX 3060 12 GB → 24 GB)](#10-compute-batch-size--vram-study-rtx-3050-4-gb--rtx-3060-12-gb--24-gb)
11. [Migrating to the RTX 3060 (12 GB) Machine — Checklist](#11-migrating-to-the-rtx-3060-12-gb-machine--checklist)
12. [Troubleshooting Quick Reference](#12-troubleshooting-quick-reference)

---

## 1. Hardware Architecture (Single-Machine + Monitor Setup)

Physical Atari closes the RL loop entirely through the physical world:

```
┌────────────────────────────────────────────────────────────────────────────┐
│                        Single Linux PC / Laptop (GPU)                      │
│                                                                            │
│  Monitor (HDMI-0, --display=1)          Agent Process (learn_policy.py)    │
│  ┌──────────────────────────┐           ┌───────────────────────────────┐  │
│  │ PhysicalALE (Atari +     │ ──light─► │ External USB Cam (/dev/video2)│  │
│  │ 4 Corner + 2 Score Tags) │           │ AprilTags → 210×160 RGB + Rew │  │
│  └────────────▲─────────────┘           │ PyTorch RL Agent on CUDA GPU  │  │
│               │                         └──────────────┬────────────────┘  │
│               │ USB Serial (/dev/ttyUSB0               │ USB Serial        │
│               │ or /tmp/atari_joystick_pty)            │ (/dev/ttyACM0)    │
│               │                                        ▼                   │
│         ┌─────┴──────┐                       ┌──────────────────┐          │
│         │   ESP32    │ ◄── 5 switches ────── │ CX40 Joystick +  │          │
│         │  (CP2102)  │     + GND (DB9)       │ Robotroller      │          │
│         └────────────┘                       │ (3 × STS3215)    │          │
│                                              └──────────────────┘          │
└────────────────────────────────────────────────────────────────────────────┘
```

### Physical Connections Required
| Component | Connection | Stable Linux Path Example |
|---|---|---|
| **Waveshare Bus Servo Adapter** (3 × STS3215) | USB → PC + **External power supply** (7.4 V or 12 V matching your STS3215 model — USB does **not** power servos) | `/dev/serial/by-id/usb-1a86_USB_Single_Serial_5A7A056515-if00` (`/dev/ttyACM0`) |
| **ESP32 Joystick Bridge** (wired to CX40 DB9) | USB → PC | `/dev/serial/by-id/usb-Silicon_Labs_CP2102_USB_to_UART_Bridge_Controller_0001-if00-port0` (`/dev/ttyUSB0`) |
| **External USB Camera** (e.g., Kreo Owl) | USB → PC, aimed straight at external monitor | `/dev/video2` (check with `v4l2-ctl --list-devices`) |
| **External Monitor** | HDMI/DP → PC (separate display index from main desktop) | `HDMI-0` (`--display=1` in `PhysicalALE`) |

> **Always use `/dev/serial/by-id/...` paths**, never bare `/dev/ttyACM0` or `/dev/ttyUSB0`. If a USB device glitches and re-enumerates mid-run, `/dev/ttyUSB0` shifts to `/dev/ttyUSB1`, whereas the `by-id` symlink follows the hardware.

---

## 2. What We Did & Real Pitfalls Caught During Bring-Up

Every one of these was caught live before/during our RTX 3050 bring-up — check them whenever you bring up a new PC (like your RTX 3060 box):

1. **Uncalibrated default servo positions would have stalled/damaged Servo 51.**
   `robotroller.default.json` ships with template positions (`neutral=2048, left=1925, right=2130`), whereas our live rig had Servo 51 resting at `2528` with EEPROM limits `[2020, 2884]`. Running `creep_calibrate.py` and sweeping switch closures found the true safe values: `neutral=2500`, `left=2200`, `right=2780`, with Servos 50 & 52 parked at `2439` and `2072`.
2. **Wrong camera device (`/dev/video0` was the laptop webcam).**
   The external Kreo Owl webcam enumerated at `/dev/video2`.
3. **The `YUYV` vs `MJPG` 10 FPS trap.**
   On the Kreo Owl camera, `1280×720` in `YUYV` caps at **10 FPS**, whereas `MJPG` runs at **30 / 60 FPS**. Setting `"fourcc": "MJPG"` plus the camera's actual V4L2 control ranges (`brightness=0`, `contrast=32`, `zoom=0`, `focus=260`, `exposure=100`) unlocked full speed and crisp AprilTags.
4. **ESP32 firmware mismatch (`ASCII WASD` vs `0x80|bits` binary).**
   The ESP32 was flashed with an ASCII test sketch outputting `A\r\n` / `D\r\n` (~10 Hz while held), which `PhysicalALE`'s `SerialInput` silently drops (it requires bit 7 set: `0x80 | state`). We verified switch clicks with the servos and built `devbox_code/tools/esp32_wasd_bridge.py` to translate `W/A/S/D/F` into continuous `0x80|bits` frames over a PTY (`/tmp/atari_joystick_pty`), confirming live paddle motion in Pong immediately. *(For lowest ~3 ms release latency, flash the native firmware in `devbox_code/esp32_joystick_bridge/`.)*
5. **Corner AprilTags toggled off accidentally by typing `t`.**
   If the `PhysicalALE` window has keyboard focus and you type any text containing `t`, it hides the 4 corner AprilTags (breaking homography!). Keep focus off the monitor window during runs.
6. **Camera framing:** All 4 corner AprilTags AND the 2 right-side reward/status AprilTags must sit completely inside the camera frame with comfortable margin.
7. **VRAM sizing for 4 GB GPU:** Default `ring_size=200000` (`9.16 GiB`) OOMs a 4 GB RTX 3050 immediately. With `ring_size=10000` (`0.46 GiB`), the RTX 3050 ran steadily at **15.0 FPS**, **1,691 / 4,094 MiB VRAM**, **11% GPU load**, **45°C**.

---

## 3. Software & Environment Installation

### 3.1 Clone the Repository & Create a Python 3.10 Virtual Environment

```bash
git clone <your-repo-url> ~/physical-atari
cd ~/physical-atari

# Create and activate venv (Python 3.10 recommended)
python3.10 -m venv atari_env310
source atari_env310/bin/activate
```

### 3.2 Install Agent Machine Stack (CUDA PyTorch + OpenCV + AprilTag + `robotroller` C++ module)

First install a **CUDA-enabled** PyTorch matching your NVIDIA driver (`nvidia-smi` shows max CUDA version):

```bash
source ~/physical-atari/atari_env310/bin/activate

# Example for CUDA 12.x (check https://pytorch.org/get-started/locally/ for latest)
pip install --upgrade pip
pip install torch torchvision --index-url https://download.pytorch.org/whl/cu124

# Verify CUDA is visible BEFORE running setup_agent_machine.sh
python -c "import torch; print(torch.__version__, torch.cuda.is_available(), torch.cuda.get_device_name(0))"
```

Then run the repo setup script (installs apt deps, adds user to `dialout`, builds `SCServo_Linux`, installs Python reqs, builds and installs `robotroller.cpython-*.so` into the active venv, and creates `physical_atari_sample_config.json`):

```bash
./setup_scripts/setup_agent_machine.sh
```

> If `setup_agent_machine.sh` added you to the `dialout` group for the first time, **log out and log back in** (or run `newgrp dialout`) before opening any serial port.

### 3.3 Build `PhysicalALE` (Devbox Emulator) & Extract Atari ROMs

```bash
# Install SDL2 build dependency (libgpiod-dev is optional on x86 laptops)
sudo apt-get update
sudo apt-get install -y libsdl2-dev cmake build-essential pkg-config zlib1g-dev

# Build PhysicalALE
cd ~/physical-atari/devbox_code
cmake -S . -B build
cmake --build build -j"$(nproc)"
# Optional system-wide install to /usr/local/bin/PhysicalALE:
# sudo cmake --install build

# Extract all 108 bundled Atari 2600 ROMs from ale-py (>= 0.12)
source ~/physical-atari/atari_env310/bin/activate
mkdir -p ~/physical-atari/devbox_code/games
python -c "
from ale_py import roms
import shutil
from pathlib import Path
d = Path('/home/$USER/physical-atari/devbox_code/games')
for name in roms.get_all_rom_ids():
    p = roms.get_rom_path(name)
    if p:
        shutil.copy(p, d / f'{name}.bin')
print('Extracted ROMs:', len(list(d.glob('*.bin'))))
"
```

---

## 4. Servo Bus Bring-Up (IDs, Baud Rate, Limits, Telemetry)

Every setup script is **dry-run by default** — nothing is written to EEPROM or energized until you pass `--execute`.

First, find your Waveshare servo adapter's stable path:

```bash
ls -la /dev/serial/by-id/
export SERVO_PORT="/dev/serial/by-id/usb-1a86_USB_Single_Serial_<YOUR_ID>-if00"
```

### 4.1 Expected Servo IDs

| Servo ID | Mechanical Role | Used in Pong (`[0, 3, 4]`)? |
|---|---|---|
| **50** | Fire button | No (parked at neutral) |
| **51** | Left / Right (horizontal axis) | **Yes** (Pong paddle moves on L/R!) |
| **52** | Up / Down (vertical axis) | No (parked at neutral) |

### 4.2 Assign Servo IDs (ONE Servo at a Time!)

Factory STS3215 servos all ship as **ID 1 at 1,000,000 baud**. **Connect ONLY ONE servo at a time** and assign in **descending order (`52 → 51 → 50`)** so a factory ID 1 servo is never accidentally renamed twice:

```bash
source ~/physical-atari/atari_env310/bin/activate

# 1) Connect ONLY the Up/Down servo:
python setup_scripts/change_id.py --path "$SERVO_PORT" --new_id 52
python setup_scripts/change_id.py --path "$SERVO_PORT" --new_id 52 --execute

# 2) Unplug 52, connect ONLY the Left/Right servo:
python setup_scripts/change_id.py --path "$SERVO_PORT" --new_id 51 --execute

# 3) Unplug 51, connect ONLY the Fire servo:
python setup_scripts/change_id.py --path "$SERVO_PORT" --new_id 50 --execute
```

If renaming a servo that is already non-1 on a shared bus, pass `--current_id <OLD_ID>`.

### 4.3 Set Baud Rate (Only Needed if Not Already 1,000,000)

STS3215 servos ship at **1,000,000 baud (register index `0`)** — unlike Dynamixels which ship at 57,600. Only run `change_baud_rate.py` if a servo was previously changed to another rate (e.g., 115200):

```bash
# Dry run first, then add --execute (one servo at a time)
python setup_scripts/change_baud_rate.py \
  --path "$SERVO_PORT" \
  --id 51 \
  --current_baud_rate 115200 \
  --new_baud_rate 1000000 \
  --execute
```

> **Feetech Baud Index Table (EEPROM addr 6):** `0=1000000`, `1=500000`, `2=250000`, `3=128000`, `4=115200`, `5=76800`, `6=57600`, `7=38400`. Never write Dynamixel baud numbers into a Feetech servo.

### 4.4 Confirm All 3 Servos & Read Live Telemetry (Read-Only, Zero Motion)

Connect all 3 servos, turn on external power, and inspect positions, EEPROM angle limits, voltage, and temperature:

```bash
python -c "
import sys; sys.path.insert(0, 'setup_scripts')
from feetech_protocol import FeetechBus
bus = FeetechBus('$SERVO_PORT', 1000000)
for sid in [50, 51, 52]:
    pos  = bus.read_word(sid, 56)
    mn   = bus.read_word(sid, 9)
    mx   = bus.read_word(sid, 11)
    volt = bus.read_byte(sid, 62) / 10.0
    temp = bus.read_byte(sid, 63)
    tq   = bus.read_byte(sid, 40)
    print(f'Servo {sid}: pos={pos}, limits=[{mn}, {mx}], {volt:.1f}V, {temp}C, torque={tq}')
bus.close()
"
```

### 4.5 Verify Which Physical Joint Is Which ID (Torque OFF, By Hand)

```bash
python setup_scripts/identify_servos.py --path "$SERVO_PORT" --ids 50,51,52 --seconds 25
```

Move one axis by hand at a time and confirm:
- **50** moves when pushing the fire button linkage
- **51** moves when tilting the stick Left/Right
- **52** moves when tilting the stick Up/Down

### 4.6 Set Safe EEPROM Angle Limits (Optional / If Clamping Blocks Travel)

Feetech servos silently clamp every commanded `goal_position` to EEPROM registers `min_angle_limit` (addr 9) and `max_angle_limit` (addr 11). Make sure `[min, max]` generously brackets your working neutral ± throw (~±400 ticks around neutral):

```bash
# Dry run first, then add --execute
python setup_scripts/set_angle_limits.py \
  --path "$SERVO_PORT" \
  --servo 51 \
  --min 2020 \
  --max 2884 \
  --execute
```

---

## 5. Mechanical Servo Calibration

**NEVER run `learn_policy.py` with uncalibrated template positions!** Calibrating takes 2 minutes and prevents stalling/stripping gears or wearing out the CX40 stick.

### 5.1 Creep-Calibrate Safe Deflections (`creep_calibrate.py`)

`creep_calibrate.py` energizes one servo at a time starting from its **current** position (zero jump), walks outward slowly at low torque (`torque_limit=300`), stops immediately on current spike / position error / temp, walks back to neutral, disables torque, and saves results to `setup_scripts/poses.json`:

```bash
# Servo 51 (Left / Right) — positive direction
python setup_scripts/creep_calibrate.py \
  --path "$SERVO_PORT" \
  --servo 51 --direction 1 --label lr_plus \
  --step 10 --settle 0.15 --max-ticks 300 --execute

# Servo 51 (Left / Right) — negative direction
python setup_scripts/creep_calibrate.py \
  --path "$SERVO_PORT" \
  --servo 51 --direction -1 --label lr_minus \
  --step 10 --settle 0.15 --max-ticks 300 --execute

# Optional (needed for games using Up/Down or Fire, e.g. Breakout/Ms. Pac-Man):
python setup_scripts/creep_calibrate.py --path "$SERVO_PORT" --servo 52 --direction 1  --label ud_plus  --step 10 --settle 0.15 --max-ticks 250 --execute
python setup_scripts/creep_calibrate.py --path "$SERVO_PORT" --servo 52 --direction -1 --label ud_minus --step 10 --settle 0.15 --max-ticks 250 --execute
python setup_scripts/creep_calibrate.py --path "$SERVO_PORT" --servo 50 --direction -1 --label fire     --step 8  --settle 0.15 --max-ticks 200 --execute
```

### 5.2 Find Exact Switch-Click Thresholds & Update Config

You want each target tick to sit **just past the CX40 switch click** (~30–60 ticks past click onset) so it clicks reliably every step without slamming the hard mechanical stop.

On our rig, sweeping Servo 51 while watching the ESP32 showed:
- Neutral: **`2500`** (midway between click points)
- Left click onset: `2300 → 2250` → set **`dpad_servo_left = 2200`** (`cur = 2 counts ≈ 13 mA`)
- Right click onset: `2700 → 2750` → set **`dpad_servo_right = 2780`** (`cur = 2 counts ≈ 13 mA`)
- Unused axes for Pong parked safely at resting neutral: `dpad_ud_default = 2072`, `button_servo_default = 2439`, `button_deflection = 2439`.

Edit `agent_code/physical_atari_configs/physical_atari_sample_config.json` with your measured values:

```json
  "robot": {
    "serial_port": "/dev/serial/by-id/usb-1a86_USB_Single_Serial_5A7A056515-if00",
    "baud_rate": 1000000,
    "P_gain": 32,
    "I_gain": 0,
    "D_gain": 0,
    "goal_speed": 2400,
    "goal_acc": 0,
    "torque_limit": 500,
    "overcurrent_counts": 185,
    "dpad_lr_default": 2500,
    "dpad_ud_default": 2072,
    "dpad_servo_right": 2780,
    "dpad_servo_left": 2200,
    "dpad_servo_up": 2120,
    "dpad_servo_down": 2020,
    "button_servo_default": 2439,
    "button_deflection": 2439
  }
```

### 5.3 Verify Actions on Real Hardware

Test just Pong's 3 actions (`0=NOOP, 3=RIGHT, 4=LEFT`) — or omit `--actions` to test all 18:

```bash
# Dry run
python setup_scripts/verify_actions_hw.py \
  --config agent_code/physical_atari_configs/physical_atari_sample_config.json \
  --actions 0,3,4

# Execute
python setup_scripts/verify_actions_hw.py \
  --config agent_code/physical_atari_configs/physical_atari_sample_config.json \
  --actions 0,3,4 --execute
```

---

## 6. ESP32 CX40 Joystick Bridge Setup

### 6.1 CX40 DB9 → ESP32 Wiring

| CX40 DB9 Pin | Signal | Arduino Sketch (`esp32_joystick_bridge.ino`) | ESP-IDF (`joystick_bridge.c`) |
|---|---|---|---|
| Pin 1 | Up | GPIO 32 | GPIO 14 |
| Pin 2 | Down | GPIO 33 | GPIO 13 |
| Pin 3 | Left | GPIO 25 | GPIO 25 |
| Pin 4 | Right | GPIO 26 | GPIO 26 |
| Pin 6 | Fire | GPIO 27 | GPIO 27 |
| Pin 8 | Common / GND | GND | GND |

*(Internal pull-ups are enabled in firmware; closing a switch pulls the pin LOW.)*

### 6.2 Option A (Recommended): Native Continuous Binary Firmware (~3 ms latency)

Flash either:
- **Arduino IDE / arduino-cli:** `devbox_code/esp32_joystick_bridge/esp32_joystick_bridge.ino`
- **ESP-IDF:** `devbox_code/esp32_joystick_bridge/esp_idf/` (`idf.py build flash`)

This streams 1-byte frames (`0x80 | bits`) continuously at **1,000 Hz** (115200 baud). Verify with:

```bash
python devbox_code/tools/monitor_joystick.py
```

You should see `~1000 frames/s, holding idle (0x80)`, changing to `0x84` (left), `0x88` (right), etc., when you tilt the joystick. Then pass the ESP32 directly to `PhysicalALE`:

```bash
--input=serial:/dev/serial/by-id/usb-Silicon_Labs_CP2102_USB_to_UART_Bridge_Controller_0001-if00-port0
```

### 6.3 Option B (Immediate Workaround): ASCII WASD Firmware + PTY Bridge

If your ESP32 currently runs an ASCII test sketch that prints `W`/`A`/`S`/`D`/`F` lines while a switch is held, run our translator bridge in a terminal first:

```bash
source ~/physical-atari/atari_env310/bin/activate
python devbox_code/tools/esp32_wasd_bridge.py
# Creates /tmp/atari_joystick_pty streaming 100 Hz binary 0x80|bits frames
```

Then pass `--input=serial:/tmp/atari_joystick_pty` to `PhysicalALE`. *(Also passes through native `0x80+` frames transparently if you reflash later.)*

---

## 7. Camera & AprilTag Calibration

### 7.1 Identify Your External USB Camera & Check Fast Formats

```bash
v4l2-ctl --list-devices
# Example output:
#   Integrated Camera: /dev/video0, /dev/video1
#   Kreo Owl Camera:   /dev/video2, /dev/video3

# Inspect supported resolutions, FPS, and control min/max/default values:
v4l2-ctl -d /dev/video2 --list-formats-ext --list-ctrls
```

**Critical Check — MJPG vs YUYV:**
Look at the frame intervals at `1280×720`:
- Many USB cameras (including the Kreo Owl) only do **10 FPS in `YUYV`** at `1280×720`, but **30–60 FPS in `MJPG`**.
- Always set `"fourcc": "MJPG"` in `physical_atari_sample_config.json` unless your camera explicitly supports 30+ FPS in `YUYV`.
- Always check the camera's actual V4L2 min/max ranges for `brightness`, `contrast`, `zoom`, `focus`, and `exposure` so values don't get clamped or rejected!

Example verified config for **Kreo Owl Camera (`/dev/video2`)**:

```json
  "camera": {
    "device": "/dev/video2",
    "fourcc": "MJPG",
    "target_fps": 60,
    "width": 1280,
    "height": 720,
    "focus": 260,
    "zoom": 0,
    "fps": 30,
    "exposure": 100,
    "brightness": 0,
    "contrast": 32
  }
```

### 7.2 Find the Best Manual Focus (`camera_focus_sweep.py`)

Manual focus & manual exposure are mandatory (autofocus/auto-exposure hunt when screen brightness changes and break AprilTag decoding). To sweep focus values from 200 to 600 and record a video:

```bash
cd ~/physical-atari/agent_code
python scripts/camera_focus_sweep.py \
  --config-path ./physical_atari_configs/physical_atari_sample_config.json
```

Inspect the recorded clip, pick the sharpest focus value for your monitor distance, and put it in `"focus"` in `physical_atari_sample_config.json`.

### 7.3 Aim the Camera & Verify AprilTag Homography

1. Launch `PhysicalALE` fullscreen on your external monitor (see Section 8.2).
2. Aim the camera live using the HTTP MJPEG viewer (or OpenCV preview on your laptop screen):

```bash
# Optional: install pupil-apriltags to overlay live tag hit rates (%)
# pip install pupil-apriltags
python setup_scripts/camera_stream.py \
  --config agent_code/physical_atari_configs/physical_atari_sample_config.json --tags
# Open http://localhost:8080/ in a browser on your laptop screen
```

Adjust camera position until **all 4 corner AprilTags AND both right-side reward tags** sit cleanly inside the frame with high contrast and no glare. Stop `camera_stream.py` (`Ctrl+C`) once aimed so `/dev/video2` is free.

3. Verify the real C++ `PhysicalAtariEnv` decodes observations (`210×160×3`) and rewards:

```bash
cd ~/physical-atari/agent_code
python -c "
from real_env.real_env import RealEnv
env = RealEnv('pong', './physical_atari_configs/physical_atari_sample_config.json', action_set=[0, 3, 4])
env.reset()
obs = env.get_observation()
print('Obs:', obs.shape, obs.dtype, 'mean:', round(float(obs.mean()), 1))
for a in [1, 2, 0]:
    env.step(a); env.perceive()
    print('step', a, 'rew:', env.get_reward(), 'term:', env.get_terminated())
"
```

---

## 8. Preflight, Launch & Monitoring Runbook

### 8.1 Run Machine Preflight

```bash
source ~/physical-atari/atari_env310/bin/activate
python ~/physical-atari/setup_scripts/preflight_agent.py
```

Confirm: CUDA GPU detected, replay buffer fits VRAM, `import robotroller` passes, `/dev/video2` present, servos `[50, 51, 52]` respond.

### 8.2 Check Display Numbers & Start `PhysicalALE` on External Monitor

```bash
xrandr --listmonitors
# Example:
#  0: +*DP-2   1920x1080  (laptop screen)
#  1: +HDMI-0  1920x1080  (external monitor -> use --display=1)
```

**Terminal 1 — (Only if using ASCII WASD ESP32 firmware) Start PTY Bridge:**
```bash
source ~/physical-atari/atari_env310/bin/activate
python ~/physical-atari/devbox_code/tools/esp32_wasd_bridge.py
```

**Terminal 2 — Start `PhysicalALE` on External Monitor (`--display=1`):**
```bash
cd ~/physical-atari/devbox_code
# With WASD bridge:
./build/PhysicalALE ./games/ pong --display=1 --input=serial:/tmp/atari_joystick_pty --log-input

# OR with native binary ESP32 firmware:
# ./build/PhysicalALE ./games/ pong --display=1 \
#   --input=serial:/dev/serial/by-id/usb-Silicon_Labs_CP2102_USB_to_UART_Bridge_Controller_0001-if00-port0 \
#   --log-input
```

### 8.3 (Optional) 30-Second Random Hardware Smoke Test

Before a multi-hour run, confirm servos + camera + `PhysicalALE` work together:

```bash
source ~/physical-atari/atari_env310/bin/activate
cd ~/physical-atari/agent_code
python learn_policy.py --config experiment_configs/agent_random_real.json --run 0
# Watch Pong paddle move and Ctrl+C after ~10-20s
```

### 8.4 Launch Full RL Training on GPU

**Terminal 3 — Start Training (with live log saved for `training_status.py`):**

```bash
source ~/physical-atari/atari_env310/bin/activate
cd ~/physical-atari/agent_code

# On RTX 3050 (4 GB VRAM):
PYTHONUNBUFFERED=1 python learn_policy.py \
  --config experiment_configs/agent_action_input_real.json --run 0 \
  2>&1 | tee ~/physical-atari/train_pong.log

# On RTX 3060 (12 GB VRAM):
PYTHONUNBUFFERED=1 python learn_policy.py \
  --config experiment_configs/agent_action_input_real_rtx3060_12gb.json --run 0 \
  2>&1 | tee ~/physical-atari/train_pong_3060.log
```

> **Disable OS auto-sleep & screensaver** on Linux before leaving an unattended multi-hour run (`Settings → Power → Automatic Suspend: Off`, `Screen Blank: Never`). If the monitor blanks, AprilTags disappear!

### 8.5 Monitor Live Training, GPU & Checkpoints

```bash
# Live step count, actual FPS, ETA, and +/- reward breakdown:
python ~/physical-atari/setup_scripts/training_status.py --log ~/physical-atari/train_pong.log --watch

# Live GPU utilization, VRAM usage, temperature:
watch -n 2 nvidia-smi

# List saved periodic checkpoints (saved every 10,000 steps = ~11 min @ 15 FPS):
ls -lh ~/physical-atari/agent_code/checkpoints/
```

### 8.6 Stopping Safely

Press `Ctrl+C` in Terminal 3 (`learn_policy.py`). The C++ `Robotroller` destructor automatically disables torque on all 3 servos. Checkpoints already written to `agent_code/checkpoints/<run_name>/` remain intact.

---

## 9. Evaluation & Fine-Tuning

### 9.1 Evaluate a Trained Checkpoint

Every training checkpoint folder (`./checkpoints/pong__agents.agent_action_input__0__<timestamp>`) contains `results.json`, `weights.pkl`, `agent_state.pkl`, and `last_observation.pkl`.

**Evaluate on Real Hardware** (with `PhysicalALE` running Pong on the monitor):

```bash
source ~/physical-atari/atari_env310/bin/activate
cd ~/physical-atari/agent_code

python evaluate_policy.py \
  --checkpoint-dir ./checkpoints/pong__agents.agent_action_input__0__<TIMESTAMP> \
  --env real \
  --eval_steps 20000 \
  --device cuda \
  --robotroller-config ./physical_atari_configs/physical_atari_sample_config.json \
  --comment "real hardware eval"
```

**Fast Sanity Evaluation in Simulator** (runs ~10–20× faster, no hardware needed):

```bash
python evaluate_policy.py \
  --checkpoint-dir ./checkpoints/pong__agents.agent_action_input__0__<TIMESTAMP> \
  --env sim \
  --eval_steps 20000 \
  --device cuda
```

Results are written to `<checkpoint-dir>/eval_results.json`.

### 9.2 Continue Training / Fine-Tune from a Checkpoint

To resume or fine-tune a saved checkpoint (e.g., after moving a checkpoint from the RTX 3050 laptop to the RTX 3060 desktop, or doing sim-to-real fine-tuning):

```bash
cd ~/physical-atari/agent_code

python finetune_policy.py \
  --checkpoint-dir ./checkpoints/pong__agents.agent_action_input__0__<TIMESTAMP> \
  --env real \
  --eval_before_steps 5000 \
  --learning_steps 200000 \
  --eval_after_steps 20000 \
  --device cuda \
  --robotroller-config ./physical_atari_configs/physical_atari_sample_config.json \
  --comment "continued training on RTX 3060"
```

---

## 10. Compute, Batch Size & VRAM Study (RTX 3050 4 GB → RTX 3060 12 GB → 24 GB)

All numbers below are calculated directly from `agent_code/agents/agent_action_input.py` (`Pooled` CNN + `SplitOpt` + GPU ring buffers) and cross-checked against our live `nvidia-smi` measurement on the RTX 3050.

### 10.1 Exact VRAM Breakdown Formula

In `agent_action_input.py`, PyTorch sets `torch.set_default_device('cuda')`, so **the entire replay ring buffer lives in GPU VRAM**:

$$\text{VRAM}_{\text{total}} \approx \underbrace{\text{VRAM}_{\text{ring}}}_{\text{dominant}} + \text{VRAM}_{\text{model+opt}} + \text{VRAM}_{\text{batch}} + \text{VRAM}_{\text{CUDA+desktop}}$$

1. **Replay Ring Buffer (`VRAM_ring`):**
   - `observation_ring`: `uint8` tensor of shape `[ring_size, obs_channels, obs_size, obs_size]`
     $$\text{Bytes per step} = 3 \times 128 \times 128 = 49{,}152\text{ B} = 48\text{ KiB/step}$$
   - `action_ema_ring` (`float32`, 12–32 B/step) + `reward_ring` (`float32`, 4 B/step): `< 0.08%` overhead.
   - **Rule of thumb:** every **`100,000` steps of `ring_size` costs `4.58 GiB` of GPU VRAM**.

2. **Model + Target Model + Optimizer (`VRAM_model+opt`):**
   `Pooled` is a 7-layer ConvNet (`base_channels` doubling each spatial halving from `128×128 → 2×2`), stored as `model` + `target_model` + gradients + AdamW first/second moments (~5× float32 weights):

   | `base_channels` | Parameters | Weights (FP32) | Static Total (model + target + AdamW + grad) |
   |---:|---:|---:|---:|
   | **24** *(Paper / Real default)* | `3,540,504` | `13.5 MiB` | **`~67.5 MiB`** |
   | **32** | `6,292,000` | `24.0 MiB` | `~120.0 MiB` |
   | **48** | `14,151,984` | `54.0 MiB` | `~269.9 MiB` |
   | **64** *(Code default)* | `25,154,624` | `96.0 MiB` | `~479.8 MiB` |

3. **Batch & Bootstrap Activation Peak (`VRAM_batch`) — The `train_batch × num_actions` Multiplier!**
   During every training step (`agent_action_input.py:319–358`), two GPU peaks occur:
   - **Training forward + backward (`model`, with autograd):** batch size = `train_batch` (~`8 MiB × train_batch` at `base_channels=24`).
   - **Bootstrap Q-max evaluation (`target_model`, `torch.no_grad()`):** expands observations to shape **`[train_batch × num_actions, 3, 128, 128]`**!

   | `train_batch` | `num_actions` | Autograd Act. (`base_ch=24`) | Bootstrap Peak (`B × A`) | Combined Batch Peak | Notes |
   |---:|---:|---:|---:|---:|---|
   | `8` | `3` (Pong) | `~64 MiB` | `~41 MiB` | `~105 MiB` | Tiny, noisy gradients |
   | **`16`** *(Paper)* | **`3` (Pong)** | **`~128 MiB`** | **`~81 MiB`** | **`~209 MiB`** | **Paper default; `online_samples=4` is 25% of batch** |
   | `16` | `18` (Full ALE) | `~128 MiB` | `~486 MiB` | `~614 MiB` | Safe on 12 GB; tight on 4 GB |
   | **`32`** | **`3` (Pong)** | **`~256 MiB`** | **`~162 MiB`** | **`~418 MiB`** | **Great option on RTX 3060 12 GB** |
   | `32` | `18` (Full ALE) | `~256 MiB` | `~972 MiB` | `~1.23 GiB` | Safe on 12 GB if `ring_size <= 150k` |
   | `64` | `3` (Pong) | `~512 MiB` | `~324 MiB` | `~836 MiB` | Dilutes `online_samples=4` to 6.25% |
   | `64` | `18` (Full ALE) | `~512 MiB` | `~1.94 GiB` | `~2.45 GiB` | High peak; risk of fragmentation OOM |
   | `128` | `18` (Full ALE) | `~1.02 GiB` | `~3.89 GiB` | `~4.91 GiB` | Not recommended for online RL |

4. **CUDA Context + cuDNN Workspaces + PyTorch Caching Allocator + Desktop Display:**
   - **~0.9–1.2 GiB** on a single-GPU box also driving Xorg/GNOME + `PhysicalALE` (SDL2).
   - **Measured live on our RTX 3050 (4 GiB):** `ring_size=10,000` (`0.46 GiB`) + model (`0.07 GiB`) + batch (`0.21 GiB`) + CUDA/desktop (`~0.95 GiB`) = **`1.69 GiB` total** (`1,691 MiB` in `nvidia-smi`).

### 10.2 Replay Buffer (`ring_size`) Memory & Experience Horizon Table

| `ring_size` | GPU Ring VRAM (`3×128×128 uint8`) | History @ 15 FPS (Real Rig) | History @ 30 FPS (Target) | Target GPU Class |
|---:|---:|---:|---:|---|
| `10,000` | `0.46 GiB` | `0.19 h` (11 min) | `0.09 h` (5.5 min) | RTX 3050 4 GB (safe baseline) |
| `35,000` | `1.60 GiB` | `0.65 h` (39 min) | `0.32 h` (19 min) | RTX 3050 4 GB (max comfortable) |
| `100,000` | `4.58 GiB` | `1.85 h` | `0.93 h` | 8 GB GPU (RTX 3060 Ti / 4060) |
| **`150,000`** | **`6.87 GiB`** | **`2.78 h`** | **`1.39 h`** | **RTX 3060 12 GB (heavy batch / 18-action)** |
| **`180,000`** | **`8.24 GiB`** | **`3.33 h`** | **`1.67 h`** | **RTX 3060 12 GB (Pong sweet spot)** |
| `200,000` | `9.16 GiB` | `3.70 h` | `1.85 h` | RTX 3060 12 GB (headless/tight) or 16–24 GB |
| `400,000` | `18.31 GiB` | `7.41 h` | `3.70 h` | 24–32 GB+ GPU (Paper exact) |

### 10.3 Why `ring_size` Matters Much More Than `train_batch` on the RTX 3060 (12 GB)

- **Compute is NOT your bottleneck:** At 15 FPS with `train_skip=4`, the agent performs only **3.75 gradient steps/second**. Even our laptop RTX 3050 4 GB sat at **11% utilization**! An **RTX 3060 12 GB** (3,584 CUDA cores, 192-bit bus, **360 GB/s** bandwidth — ~2× the memory bandwidth and 3× the VRAM of the 3050 Laptop) will cruise at **~5–10% GPU load** even with `train_batch=32` or `train_reps=2`.
- **Do NOT blindly crank `train_batch` to 128:**
  In `agent_action_input.py:303`, the first `online_samples = 4` slots of every batch are pinned to the 4 most recent real-time frames, while the rest come uniformly from the ring buffer:
  - At `train_batch = 16` (`online_samples = 4`): **25%** of each gradient is fresh online experience (Paper Table 2).
  - At `train_batch = 32` (`online_samples = 4` or `8`): **12.5%–25%** online — smoother gradients, very fast on RTX 3060.
  - At `train_batch = 128` (`online_samples = 4`): fresh online data drops to **3.1%**, dulling online responsiveness and wasting VRAM that could buy a bigger replay buffer.
- **Biggest real algorithmic gain on the RTX 3060 (12 GB):**
  Moving from **`ring_size = 10,000` (11 min memory)** → **`ring_size = 180,000` (3.33 hours memory)** — an **18× increase in replay diversity**, preventing catastrophic forgetting as Pong rallies get longer!

### 10.4 Recommended Config Presets by GPU

| Parameter | RTX 3050 Laptop (4 GB) *(current)* | RTX 3050 Laptop (4 GB) *(max)* | **RTX 3060 (12 GB) — Pong Sweet Spot** | **RTX 3060 (12 GB) — 18-Action / Large Batch** | RTX 4090 (24 GB) |
|---|---|---|---|---|---|
| Config file | `agent_action_input_real.json` | edit `ring_size` | **`agent_action_input_real_rtx3060_12gb.json`** | edit `ring_size`/`train_batch` | repo default |
| `ring_size` | `10,000` | `35,000` | **`180,000`** | `150,000` | `200,000` |
| `base_channels` | `24` | `24` | **`24`** | `24` (or `32`) | `24` |
| `train_batch` | `16` | `16` | **`16`** (or `32`) | `32` | `16` |
| `train_reps` | `1` | `1` | **`1`** (or `2`) | `1` | `1` |
| `online_samples` | `4` | `4` | **`4`** (or `8` if `batch=32`) | `4` (or `8`) | `4` |
| Est. Total VRAM | `~1.7 GiB` *(measured)* | `~2.9 GiB` | **`~9.6 GiB` / 12 GiB** | `~9.1 GiB` / 12 GiB | `~10.8 GiB` / 24 GiB |
| Headroom | `~2.4 GiB` | `~1.2 GiB` | **`~2.4 GiB`** | `~2.9 GiB` | `~13.2 GiB` |
| Replay Horizon @15 FPS | `11 min` | `39 min` | **`3.33 h`** | `2.78 h` | `3.70 h` |

### 10.5 Wall-Clock Training Time Estimates

Physical training speed is paced by camera + AprilTag homography + servo throw (**~15 FPS** measured on this rig; up to **~30 FPS** with faster servo/camera tuning):

| Steps | Wall Time @ 15 FPS | Wall Time @ 30 FPS | Typical Pong Milestone |
|---:|---:|---:|---|
| `10,000` | `~11 min` | `~5.5 min` | 1st checkpoint saved |
| `50,000` | `~55 min` | `~28 min` | Early paddle tracking emerges |
| `150,000` | `~2.8 h` | `~1.4 h` | Noticeable rallies & scoring |
| `300,000` | `~5.6 h` | `~2.8 h` | Consistent returns |
| **`648,000`** *(Full config)* | **`~12.0 h`** | **`~6.0 h`** | Full Section 5.2 training budget |
| `+ 50,000` eval | `+ 55 min` | `+ 28 min` | Post-training evaluation |

---

## 11. Migrating to the RTX 3060 (12 GB) Machine — Checklist

When you move the rig to your RTX 3060 12 GB machine:

1. **Clone branch `revamp`** and run the software install (Section 3: venv → CUDA PyTorch → `./setup_scripts/setup_agent_machine.sh` → build `PhysicalALE` + extract ROMs).
2. **Copy your calibrated config** `agent_code/physical_atari_configs/physical_atari_sample_config.json` to the 3060 machine:
   - Servo IDs (`50, 51, 52`), baud rate (`1 Mbps`), and EEPROM angle limits stay **inside the servos** — you do **not** have to reassign IDs or baud rate!
   - Update `"camera.device"` (check `v4l2-ctl --list-devices` — on a desktop with no built-in webcam, the Kreo Owl will likely be `/dev/video0` instead of `/dev/video2`!).
   - Verify `"robot.serial_port"` matches `ls /dev/serial/by-id/` (it stays identical for the same Waveshare adapter).
3. **Check `preflight_agent.py`**, aim the camera at all 4 monitor corner AprilTags, start the ESP32 bridge (or native firmware) + `PhysicalALE --display=<N>`, and launch with the pre-tuned 12 GB config:

```bash
cd ~/physical-atari/agent_code
PYTHONUNBUFFERED=1 python learn_policy.py \
  --config experiment_configs/agent_action_input_real_rtx3060_12gb.json --run 0 \
  2>&1 | tee ~/physical-atari/train_pong_3060.log
```

*(Optional: you can also copy any `agent_code/checkpoints/<run_name>/` folder from the 3050 laptop to the 3060 machine and continue training with `finetune_policy.py`!)*

---

## 12. Troubleshooting Quick Reference

| Symptom | Likely Cause | Fix |
|---|---|---|
| `PermissionError` opening `/dev/ttyACM0` or `/dev/ttyUSB0` | User not in `dialout` group | `sudo usermod -aG dialout $USER`, then log out and back in |
| No servos respond on scan | External 7.4 V / 12 V supply is off, or wrong baud rate | Turn on servo power (USB does not power servos); verify 1,000,000 baud |
| Servo stops short of target tick | Clamped by EEPROM `min_angle_limit` / `max_angle_limit` | Inspect registers 9 & 11; adjust with `set_angle_limits.py --execute` |
| Camera FPS stuck at 10 FPS | `fourcc` defaulted to `YUYV` at 720p | Set `"fourcc": "MJPG"` in `physical_atari_sample_config.json` |
| Servos move joystick, Pong paddle never moves | ESP32 running ASCII WASD sketch instead of binary `0x80\|bits` | Start `devbox_code/tools/esp32_wasd_bridge.py` and pass `--input=serial:/tmp/atari_joystick_pty`, or flash `esp32_joystick_bridge` firmware |
| Agent sees black frames / zero rewards | Camera cut off one of the 4 corner AprilTags, glare, or `T` hid tags | Reposition camera to fit all 4 corner + 2 side tags; ensure corner tags are visible; lock manual exposure & focus |
| CUDA OOM on startup | `ring_size` too large for GPU VRAM | Lower `ring_size` (see Section 10.2: `10k–35k` for 4 GB, `150k–180k` for 12 GB) |
| `torch.cuda.is_available()` is `False` | CPU-only PyTorch wheel installed | Reinstall CUDA build from `pytorch.org/get-started/locally/` |
