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

#include "../include/camera.h"
#include <chrono>
#include <cmath>
#include <iostream>

Camera::Camera(int camera_index, int width, int height, int focus_value, int zoom_value,
               int fps_value, int exposure_value, int brightness_value, int contrast_value,
               const std::string& fourcc_value, int buffer_size_value)
    : camera_index(camera_index), width(width), height(height), focus(focus_value), zoom(zoom_value),
      fps(fps_value), exposure(exposure_value), brightness(brightness_value), contrast(contrast_value),
      fourcc(fourcc_value.size() == 4 ? fourcc_value : "YUYV"),
      buffer_size(buffer_size_value),
      is_running(false), new_frame_available(false)
{
    // Open the camera with V4L2 backend
    capture.open(camera_index, cv::CAP_V4L2);


    if (!capture.isOpened())
    {
        std::cerr << "Error: Unable to open camera " << camera_index << std::endl;
        throw std::runtime_error("Failed to open camera");
    }
    
    // Set camera properties
    // Set the pixel format. Must be applied BEFORE the resolution and rate: the
    // driver picks the frame-interval table from the format it currently holds.
    if (fourcc_value.size() != 4)
    {
        std::cerr << "Warning: fourcc \"" << fourcc_value
                  << "\" is not 4 characters; falling back to YUYV" << std::endl;
    }
    capture.set(cv::CAP_PROP_FOURCC,
                cv::VideoWriter::fourcc(fourcc[0], fourcc[1], fourcc[2], fourcc[3]));
    
    // Set FPS
    capture.set(cv::CAP_PROP_FPS, fps);
    
    // Set resolution
    capture.set(cv::CAP_PROP_FRAME_WIDTH, width);
    capture.set(cv::CAP_PROP_FRAME_HEIGHT, height);
    
    // Set manual focus mode (disable autofocus)
    capture.set(cv::CAP_PROP_AUTOFOCUS, 0);
    
    // Set focus value
    capture.set(cv::CAP_PROP_FOCUS, focus);
    
    // Set zoom value
    capture.set(cv::CAP_PROP_ZOOM, zoom);
    
    // Set manual exposure mode (disable auto exposure).
    //
    // For V4L2: 1 = Manual Mode, 3 = Aperture Priority Mode (auto). Older
    // OpenCV remapped these onto 0.25 / 0.75; OpenCV 5's V4L2 backend passes
    // the enum straight through, so 0.25 is silently ignored and the camera
    // stays on auto -- verified on a Lenovo FHD Webcam, where 0.25 read back as
    // 3 and every subsequent exposure write failed. Try the enum first, fall
    // back to the legacy encoding, then check we actually got manual.
    //
    // This matters more than it looks: auto-exposure hunts as the game screen
    // changes brightness, which moves the goalposts for the tag detector and
    // makes the reward channel intermittent.
    if (!capture.set(cv::CAP_PROP_AUTO_EXPOSURE, 1) ||
        capture.get(cv::CAP_PROP_AUTO_EXPOSURE) != 1)
    {
        capture.set(cv::CAP_PROP_AUTO_EXPOSURE, 0.25);
    }
    const double auto_exposure_mode = capture.get(cv::CAP_PROP_AUTO_EXPOSURE);
    if (auto_exposure_mode != 1)
    {
        std::cerr << "Warning: could not put the camera in manual exposure mode "
                  << "(auto_exposure reads " << auto_exposure_mode << "). Exposure "
                  << "will drift with screen brightness." << std::endl;
    }

    // Set exposure time (exposure_time_absolute). Must come AFTER manual mode:
    // the control is inactive while auto-exposure owns it, and the write fails.
    if (!capture.set(cv::CAP_PROP_EXPOSURE, exposure))
    {
        std::cerr << "Warning: exposure write rejected; camera is choosing its own."
                  << std::endl;
    }
    
    // Set brightness
    capture.set(cv::CAP_PROP_BRIGHTNESS, brightness);
    
    // Set contrast
    capture.set(cv::CAP_PROP_CONTRAST, contrast);
    
    // Set the driver buffer count (see buffer_size in camera.h)
    if (!capture.set(cv::CAP_PROP_BUFFERSIZE, buffer_size))
    {
        std::cerr << "Warning: camera rejected buffer_size " << buffer_size << std::endl;
    }
    
    // Print actual settings that were applied
    std::cout << "Camera " << camera_index << " initialized successfully" << std::endl;
    std::cout << "Requested settings:" << std::endl;
    std::cout << "  Resolution: " << width << "x" << height << std::endl;
    std::cout << "  FPS: " << fps << std::endl;
    std::cout << "  Focus: " << focus << " (manual)" << std::endl;
    std::cout << "  Zoom: " << zoom << std::endl;
    std::cout << "  Exposure: " << exposure << " (manual)" << std::endl;
    std::cout << "  Brightness: " << brightness << std::endl;
    std::cout << "  Contrast: " << contrast << std::endl;
    
    std::cout << "Actual settings:" << std::endl;
    std::cout << "  Resolution: " << capture.get(cv::CAP_PROP_FRAME_WIDTH) << "x" 
              << capture.get(cv::CAP_PROP_FRAME_HEIGHT) << std::endl;
    std::cout << "  FPS: " << capture.get(cv::CAP_PROP_FPS) << std::endl;
    std::cout << "  Format: " << capture.get(cv::CAP_PROP_FOURCC) << std::endl;
    std::cout << "  Buffer size: " << capture.get(cv::CAP_PROP_BUFFERSIZE) << std::endl;
    std::cout << "  Zoom: " << capture.get(cv::CAP_PROP_ZOOM) << std::endl;
    std::cout << "  Focus: " << capture.get(cv::CAP_PROP_FOCUS) << std::endl;
    std::cout << "  Auto Exposure: " << capture.get(cv::CAP_PROP_AUTO_EXPOSURE) << std::endl;
    std::cout << "  Exposure: " << capture.get(cv::CAP_PROP_EXPOSURE) << std::endl;
    std::cout << "  Brightness: " << capture.get(cv::CAP_PROP_BRIGHTNESS) << std::endl;
    std::cout << "  Contrast: " << capture.get(cv::CAP_PROP_CONTRAST) << std::endl;

    // The driver silently picks the nearest mode it supports, and every time
    // constant in the agent assumes the configured rate.
    const double actual_fps = capture.get(cv::CAP_PROP_FPS);
    if (std::abs(actual_fps - fps) > 1.0)
    {
        std::cerr << "Warning: asked the camera for " << fps << " fps but it chose " << actual_fps
                  << ". Check `v4l2-ctl --list-formats-ext`: " << fourcc << " at " << width << "x"
                  << height << " may not support that rate (try MJPG)." << std::endl;
    }
}

Camera::~Camera()
{
    // Stop the capture thread if still running
    if (is_running)
    {
        stop();
    }
    
    // Release the camera
    if (capture.isOpened())
    {
        capture.release();
    }
}

void Camera::start()
{
    if (is_running)
    {
        std::cerr << "Warning: Camera capture is already running" << std::endl;
        return;
    }
    
    is_running = true;
    capture_thread = std::thread(&Camera::captureLoop, this);
}

void Camera::stop()
{
    if (!is_running)
    {
        return;
    }
    
    is_running = false;
    frame_ready.notify_all();
    
    if (capture_thread.joinable())
    {
        capture_thread.join();
    }
}

void Camera::captureLoop()
{
    while (is_running)
    {
        // read() blocks until the driver has a frame, so this loop is paced by
        // the camera. A fresh Mat each time lets us hand it over without a copy.
        cv::Mat frame;
        if (!capture.read(frame))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }

        {
            std::lock_guard<std::mutex> lock(frame_mutex);
            current_frame = frame;
            new_frame_available = true;
        }
        frames_delivered++;
        frame_ready.notify_one();
    }
}

cv::Mat Camera::getFrame()
{
    const int max_timeout_ms = 10000;  // 10 second timeout

    std::unique_lock<std::mutex> lock(frame_mutex);
    const bool ready = frame_ready.wait_for(lock, std::chrono::milliseconds(max_timeout_ms),
                                            [this] { return new_frame_available || !is_running; });
    if (!ready)
    {
        std::cerr << "Warning: Frame timeout after " << max_timeout_ms << "ms" << std::endl;
        return cv::Mat();  // Return empty frame on timeout
    }
    if (!new_frame_available)
    {
        return cv::Mat();  // Camera stopped
    }

    new_frame_available = false;
    // The capture thread never writes to a frame after publishing it, so the
    // caller can own this one without a copy.
    return std::move(current_frame);
}

uint64_t Camera::getFramesDelivered() const
{
    return frames_delivered;
}

void Camera::setFocus(int focus_value)
{
    focus = focus_value;
    capture.set(cv::CAP_PROP_FOCUS, focus_value);
}

void Camera::setZoom(int zoom_value)
{
    zoom = zoom_value;
    capture.set(cv::CAP_PROP_ZOOM, zoom_value);
}

void Camera::setFps(int fps_value)
{
    fps = fps_value;
    capture.set(cv::CAP_PROP_FPS, fps_value);
}

void Camera::setExposure(int exposure_value)
{
    exposure = exposure_value;
    capture.set(cv::CAP_PROP_EXPOSURE, exposure_value);
}

void Camera::setBrightness(int brightness_value)
{
    brightness = brightness_value;
    capture.set(cv::CAP_PROP_BRIGHTNESS, brightness_value);
}

void Camera::setContrast(int contrast_value)
{
    contrast = contrast_value;
    capture.set(cv::CAP_PROP_CONTRAST, contrast_value);
}

int Camera::getFocus() const
{
    return focus;
}

int Camera::getZoom() const
{
    return zoom;
}

int Camera::getFps() const
{
    return fps;
}

int Camera::getExposure() const
{
    return exposure;
}

int Camera::getBrightness() const
{
    return brightness;
}

int Camera::getContrast() const
{
    return contrast;
}

int Camera::getWidth() const
{
    return width;
}

int Camera::getHeight() const
{
    return height;
}

