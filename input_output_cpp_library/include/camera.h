// Copyright 2026 Keen Technologies, Inc.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#ifndef CAMERA_H
#define CAMERA_H

#include <opencv2/opencv.hpp>
#include <string>
#include <mutex>
#include <thread>
#include <atomic>
#include <condition_variable>
#include <cstdint>

class Camera
{
private:
    cv::VideoCapture capture;
    cv::Mat current_frame;
    std::mutex frame_mutex;
    std::condition_variable frame_ready;
    bool new_frame_available;
    std::thread capture_thread;
    std::atomic<bool> is_running;
    std::atomic<uint64_t> frames_delivered{0};
    
    int camera_index;
    int width;
    int height;
    int focus;
    int zoom;
    int fps;
    int exposure;
    int brightness;
    int contrast;
    // Pixel format as a FOURCC, e.g. "YUYV" or "MJPG". Not every camera can do
    // every format at every resolution: a webcam that manages 30 fps YUYV at
    // 640x480 may drop to 10 fps at 720p, where MJPG still holds 30.
    std::string fourcc;
    // Number of V4L2 driver buffers. With only 1, the driver has nowhere to put
    // a frame that starts while the previous one is being decoded, so it can
    // drop every other frame. More buffers add no latency here: the capture
    // thread drains the queue continuously and getFrame() returns the newest.
    int buffer_size;
    
    void captureLoop();

public:
    // Constructor with default values
    Camera(int camera_index, 
           int width = 1280, 
           int height = 720, 
           int focus_value = 370, 
           int zoom_value = 100,
           int fps_value = 30,
           int exposure_value = 20,
           int brightness_value = 128,
           int contrast_value = 128,
           const std::string& fourcc_value = "YUYV",
           int buffer_size_value = 4);
    ~Camera();
    
    void start();
    void stop();
    // Blocks until a frame newer than the last one returned is available.
    cv::Mat getFrame();
    // Frames received from the driver since start(), including any the caller
    // was too slow to read. Its rate is the camera's real frame rate.
    uint64_t getFramesDelivered() const;
    
    // Setters
    void setFocus(int focus_value);
    void setZoom(int zoom_value);
    void setFps(int fps_value);
    void setExposure(int exposure_value);
    void setBrightness(int brightness_value);
    void setContrast(int contrast_value);
    
    // Getters
    int getFocus() const;
    int getZoom() const;
    int getFps() const;
    int getExposure() const;
    int getBrightness() const;
    int getContrast() const;
    int getWidth() const;
    int getHeight() const;
};

#endif // CAMERA_H

