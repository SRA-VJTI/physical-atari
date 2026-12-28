<div align="center">

# Physical Atari, on low-cost servos

**A robot that learns to play Atari from a camera, with a real joystick, in real time.**<br>
This fork rebuilds the Robotroller with Feetech STS3215 servos instead of Dynamixel XC330s:<br>
the same research platform, about 6× cheaper to actuate.

[Original project](https://keenagi.com/research/physical-atari/) · [CAD (Onshape)](https://cad.onshape.com/documents/5ea005cc6980436f3bf79a03/w/f3df0ccd0d4f21672eb9ee2d/e/ba80d3d8e4229a79e3051567) · [3D files](3d_model_files/)

</div>

<table>
<tr>
<td width="50%" align="center"><img src="docs/media/eval.gif" alt="Trained agent playing Pong through the Robotroller" width="100%"></td>
<td width="50%" align="center"><img src="docs/media/train.gif" alt="Agent learning Pong on the physical setup" width="100%"></td>
</tr>
<tr>
<td align="center"><sub><b>Evaluation:</b> the trained agent plays Pong through the joystick</sub></td>
<td align="center"><sub><b>Training:</b> learning online, on the real hardware</sub></td>
</tr>
</table>

<p align="center"><sub>Full-resolution videos: <a href="docs/media/eval.mp4">evaluation</a> · <a href="docs/media/train.mp4">training</a></sub></p>

## What is Physical Atari?

[Physical Atari](https://keenagi.com/research/physical-atari/) (Keen Technologies) takes reinforcement learning off the emulator and into the real world.
A camera watches a screen running an Atari 2600 game. An agent reads the frames and moves a real CX40 joystick through a small robot, the **Robotroller**.
Camera noise, motor latency and wear are all part of the problem, just like on a real robot.

The original build drives the joystick with Dynamixel XC330 servos. We ported the whole stack to **Feetech STS3215** servos, the cheap bus servos used by the LeRobot SO-100/SO-101 arms, so more labs and students can build it.

## What changed in this fork

| | Original | This fork |
|---|---|---|
| **Joystick servos** | 3 × Dynamixel XC330-T288 (~$100 each) | 3 × Feetech STS3215 (~$15 each) |
| **USB adapter** | ROBOTIS U2D2 (~$44) | Waveshare bus servo adapter (~$10) |
| **Actuation cost** | **~$345** | **~$55** |
| **Servo driver** | DynamixelSDK | Feetech protocol via [SCServo_Linux](https://github.com/adityakamath/SCServo_Linux) |
| **Printed parts** | Keen's Robotroller | Same, plus 2 servo mounts and 2 STS horn adapters |
| **Devbox** | Raspberry Pi 5 + GPIO | Raspberry Pi **or any x86 Linux laptop**, with an ESP32 reading the joystick over USB |
| **Setup tools** | ID and baud-rate scripts | + servo identification, angle limits, deflection calibration, throw-time measurement, a preflight check, and fake servo/joystick buses for testing without hardware |

Prices are approximate retail prices in 2026. Servo positions, PID gains and current limits are per-rig: calibrate your own, since the paper's values do not transfer.

## The hardware

<table>
<tr>
<td width="42%" align="center"><img src="docs/media/robotroller.jpg" alt="Robotroller built with Feetech STS3215 servos" width="100%"></td>
<td width="58%" align="center"><img src="docs/media/setup.jpg" alt="Full Physical Atari setup: screen with AprilTags, camera, devbox laptop and Robotroller" width="100%"></td>
</tr>
<tr>
<td align="center"><sub>The Robotroller with three STS3215 servos</sub></td>
<td align="center"><sub>Full setup: camera, AprilTag-framed screen, devbox and Robotroller</sub></td>
</tr>
</table>

<p align="center">
  <img src="docs/media/robotroller_sts.svg" alt="CAD line drawing of the STS3215 Robotroller" width="720">
  <br><sub>STS3215 Robotroller CAD (<a href="https://cad.onshape.com/documents/5ea005cc6980436f3bf79a03/w/f3df0ccd0d4f21672eb9ee2d/e/ba80d3d8e4229a79e3051567">open in Onshape</a>)</sub>
</p>

**Printed parts.** Print the Robotroller from [`3d_model_files/3d_printer_files/robotroller/`](3d_model_files/3d_printer_files/robotroller/). The four STS parts are already in that folder; [`3d_model_files/README.md`](3d_model_files/README.md) lists what replaced what.

**Electronics.** You need 3 × STS3215 (7.4 V), a Waveshare bus servo adapter, a 7.4 V supply (USB does not power the servos), a USB camera (60 fps at 1280×720, usually as MJPG), and an ESP32 if the devbox is a laptop.

## How it fits together

```
 Devbox (Pi or laptop)          Agent machine (Linux + GPU)
 ┌───────────────────────┐      ┌──────────────────────────────┐
 │ PhysicalALE: game +   │ ───► │ camera → AprilTags → frames  │
 │ AprilTags on screen   │ cam  │ RL agent picks an action     │
 └──────────▲────────────┘      └──────────────┬───────────────┘
            │ CX40 joystick                    │ USB serial
            │ (ESP32 or GPIO)                  ▼
            └──────────────────────── Robotroller (3 × STS3215)
```

## Quick start

**1. Build the hardware.** Follow Keen's [Robotroller](https://keenagi.com/research/physical-atari/robotroller.html) and [Devbox](https://keenagi.com/research/physical-atari/devbox.html) guides, using the STS parts above.

**2. Set the servo IDs.** Every STS3215 ships as ID 1. Connect one at a time and give them IDs 52 (up/down), 51 (left/right) and 50 (fire):

```bash
pip install -r setup_scripts/requirements.txt
python3 setup_scripts/change_id.py --path /dev/serial/by-id/<adapter> --new_id 52 --execute
```

**3. Set up the agent machine.** This installs everything, builds the I/O library, and checks that the camera and servos answer:

```bash
./setup_scripts/setup_agent_machine.sh
python3 setup_scripts/preflight_agent.py
```

**4. Play.** Start a game on the devbox, then train on the agent machine:

```bash
PhysicalALE ./games/ pong                                                       # devbox
cd agent_code && python learn_policy.py --config experiment_configs/agent_action_input_real_60fps.json --run 0   # agent machine
```

This is the 60 fps setup: about 6 hours of training if the rig holds 60 steps/s. For a 30 fps camera, see [camera frame rate](agent_code/README.md#camera-frame-rate).

Before training, copy and calibrate the Robotroller config: [agent_code/README.md](agent_code/README.md#robotroller-config).

<details>
<summary><b>Servo setup in detail</b></summary>

<br>

| ID | Role |
|----|------|
| 50 | Fire button |
| 51 | Left / right |
| 52 | Up / down |

- Factory defaults are ID 1 at 1,000,000 baud, which is already the rate the Robotroller uses.
- Put only **one** servo on the bus while assigning IDs. Assign in descending order: 52, 51, then 50.
- All setup scripts are **dry-run by default**: they print the plan and change nothing until you add `--execute`.
- Only if a servo is not at 1 Mbps, run [`change_baud_rate.py`](setup_scripts/change_baud_rate.py).
- After assembly:
  - [`identify_servos.py`](setup_scripts/identify_servos.py) confirms which ID is which joint.
  - [`set_angle_limits.py`](setup_scripts/set_angle_limits.py) and [`creep_calibrate.py`](setup_scripts/creep_calibrate.py) find safe joystick deflections.
  - [`verify_actions_hw.py`](setup_scripts/verify_actions_hw.py) drives all 18 Atari actions and checks each pose.

</details>

<details>
<summary><b>No hardware yet? Run it in simulation</b></summary>

<br>

```bash
cd agent_code
python learn_policy.py --config experiment_configs/agent_random_sim.json --run 0
```

The `tools/` folders also hold fake servo and joystick buses, so the C++ and Python stacks can be tested end to end on a laptop. See [agent_code/README.md](agent_code/README.md).

</details>

## Repository layout

| Folder | What's inside |
|---|---|
| [`agent_code/`](agent_code/) | RL agent: training, evaluation, finetuning, sim env |
| [`devbox_code/`](devbox_code/) | `PhysicalALE` emulator and the ESP32 joystick bridge |
| [`input_output_cpp_library/`](input_output_cpp_library/) | Camera, AprilTag and Feetech servo I/O (`robotroller` Python module) |
| [`setup_scripts/`](setup_scripts/) | Servo setup and calibration, machine setup, preflight checks |
| [`3d_model_files/`](3d_model_files/) | Printable STLs, STEP assemblies (original and STS), Blender and Fusion files |

## Credits

Physical Atari was created by Khurram Javed, Joseph Modayil, Gloria Kennickell, Richard S. Sutton and John Carmack at [Keen Technologies](https://keenagi.com/research/physical-atari/). The original code is at [Keen-Technologies/physical-atari-rlc](https://github.com/Keen-Technologies/physical-atari-rlc).

The Feetech STS3215 port is by [SRA VJTI](https://github.com/SRA-VJTI).

Licensed under the Apache License 2.0. See [LICENSE](LICENSE).
