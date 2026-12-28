#!/usr/bin/env python3
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

"""Measure the frame rate the camera really delivers, with 1 and 4 driver buffers.

The rate a camera reports is only what it was asked for. Training speed depends
on what arrives, so run this before a long run. Touches nothing but the camera.

    python3 setup_scripts/measure_camera_fps.py --config <robotroller config>
"""
import argparse
import json
import time

import cv2


def measure(device, cam, fps, buffers, seconds):
    cap = cv2.VideoCapture(device, cv2.CAP_V4L2)
    if not cap.isOpened():
        raise SystemExit(f"could not open camera {device} (is something else using it?)")
    try:
        # Same order as input_output_cpp_library/src/camera.cpp.
        cap.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter.fourcc(*cam.get("fourcc", "YUYV")))
        cap.set(cv2.CAP_PROP_FPS, fps)
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, cam["width"])
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, cam["height"])
        cap.set(cv2.CAP_PROP_AUTO_EXPOSURE, 1)
        cap.set(cv2.CAP_PROP_EXPOSURE, cam["exposure"])
        cap.set(cv2.CAP_PROP_BUFFERSIZE, buffers)

        for _ in range(15):  # let streaming settle
            cap.read()
        frames, start = 0, time.perf_counter()
        while time.perf_counter() - start < seconds:
            ok, _ = cap.read()
            frames += ok
        rate = frames / (time.perf_counter() - start)
        size = (int(cap.get(cv2.CAP_PROP_FRAME_WIDTH)), int(cap.get(cv2.CAP_PROP_FRAME_HEIGHT)))
        return rate, cap.get(cv2.CAP_PROP_FPS), size
    finally:
        cap.release()


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--config", required=True, help="robotroller config JSON")
    ap.add_argument("--fps", type=int, default=None, help="rate to request (default: from config)")
    ap.add_argument("--seconds", type=float, default=5.0, help="time per measurement")
    args = ap.parse_args()

    with open(args.config) as f:
        cam = json.load(f)["camera"]
    dev = str(cam["device"])
    device = int(dev.rsplit("video", 1)[-1])
    fps = args.fps or cam.get("fps", 30)

    print(f"requesting {cam['width']}x{cam['height']} {cam.get('fourcc', 'YUYV')} at {fps} fps")
    best = 0.0
    for buffers in (1, 4):
        rate, reported, size = measure(device, cam, fps, buffers, args.seconds)
        best = max(best, rate)
        print(f"  {buffers} buffer(s): {rate:5.1f} fps delivered "
              f"(driver reports {reported:.0f}, {size[0]}x{size[1]})")
    if best < 0.95 * fps:
        print(f"The camera does not reach {fps} fps in this mode. List what it supports with\n"
              f"  v4l2-ctl -d /dev/video{device} --list-formats-ext")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
