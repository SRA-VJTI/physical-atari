# 3D model files

<p align="center"><img src="../docs/media/robotroller_sts.svg" alt="STS3215 Robotroller CAD" width="640"></p>

The Robotroller in this fork is Keen's original design adapted for **Feetech STS3215** servos.
The live CAD is on [Onshape](https://cad.onshape.com/documents/5ea005cc6980436f3bf79a03/w/f3df0ccd0d4f21672eb9ee2d/e/ba80d3d8e4229a79e3051567).

## What to print

Print everything in [`3d_printer_files/robotroller/`](3d_printer_files/robotroller/). Four parts are new for the STS servos:

| File | Qty | What it is | Replaces |
|---|---|---|---|
| `sts_connector.stl` | 2 | D-pad arm with the STS3215 horn pattern | `motor_attachment.stl` |
| `sts_fire_finger.stl` | 1 | Fire finger with the STS3215 horn pattern | `fire_finger.stl` |
| `sts_motor_mount_1.stl` | 2 | Bracket for a D-pad STS3215 servo | — (new) |
| `sts_motor_mount_2.stl` | 1 | Bracket for the fire-button STS3215 servo | — (new) |

All other parts are Keen's, unchanged. The Devbox parts in [`3d_printer_files/devbox/`](3d_printer_files/devbox/) are unchanged too, and only needed if you build the Raspberry Pi devbox.

## Folders

| Folder | Contents |
|---|---|
| `3d_printer_files/` | Printable STLs (mm) |
| `other_formats/robotroller_sts.step` | Full STS3215 Robotroller assembly, exported from Onshape |
| `other_formats/sts_parts/` | STEP files of the four STS parts, for editing |
| `other_formats/robotroller.*`, `devbox.*` | Keen's original models (Dynamixel XC330 version) in STEP and OBJ |
| `blender_files/`, `fusion_archive_files/` | Keen's original Blender and Fusion 360 files |
