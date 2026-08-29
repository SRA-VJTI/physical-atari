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

// robotroller.h
//
// Drives the three bus servos that actuate an unmodified Atari CX40 joystick.
//
// setAction() is non-blocking; a background thread carries out the move and
// runs the high-current reflex. All three positions go out in a single
// SyncWritePosEx packet, for consistent actuation latency and less contention
// with the reflex's telemetry reads on the same half-duplex bus.

#ifndef ROBOTROLLER_H
#define ROBOTROLLER_H

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <scservo/SMS_STS.h>

#include "servo.h"

// Servo IDs on the bus.
#define ROBOTROLLER_FIRE_SERVO_ID 50
#define ROBOTROLLER_LEFT_RIGHT_SERVO_ID 51
#define ROBOTROLLER_UP_DOWN_SERVO_ID 52

class Robotroller
{
  public:
    // `position_*_gain` are 1-byte EEPROM coefficients (0-254); negative
    // leaves the servo's programmed value alone. `overcurrent_counts` is the
    // reflex threshold in raw current counts (~6.5 mA each) and must be
    // calibrated per build. `goal_speed` is steps/s (max ~3400); `goal_acc` is
    // in units of 100 steps/s^2, where 0 disables acceleration limiting.
    // Acceleration limiting softens the throw but costs reaction time, since
    // a limited move follows a triangular profile t = 2*sqrt((counts/2)/a).
    Robotroller(std::string device_path, int baud_rate, int position_d_gain, int position_i_gain,
                int position_p_gain, int dpad_lr_default, int dpad_ud_default,
                int dpad_servo_right,
                int dpad_servo_left, int dpad_servo_up, int dpad_servo_down,
                int button_servo_default, int button_deflection, int goal_speed, int goal_acc,
                int torque_limit, int overcurrent_counts);
    ~Robotroller();

    Robotroller(const Robotroller&) = delete;
    Robotroller& operator=(const Robotroller&) = delete;

    // Hand the servo thread a new action (0-17). Non-blocking: if a write is
    // already in flight, or the action matches what is already commanded, the
    // request is dropped so the caller's real-time loop never stalls on serial
    // I/O. Some commanded actions therefore never reach the joystick.
    void setAction(int action);

  private:
    struct ServoPositions
    {
        int left_right;
        int up_down;
        int fire;
    };

    ServoPositions getPositionsForAction(int action);
    void sendCommandsToServos();
    void applyOvercurrentReflex();

    SMS_STS bus_;

    Servo* fire_servo_;
    Servo* left_right_servo_;
    Servo* up_down_servo_;
    std::vector<Servo*> list_of_servos_;

    int new_action_to_execute_;
    int last_action_executed_;
    std::mutex command_mutex_;
    std::atomic<bool> robotroller_thread_is_running_;
    std::thread robotroller_thread_;

    // Servo position parameters (encoder counts, 0-4095). Per-robot
    // calibration; the paper's values are for a different body and a different
    // servo family.
    // The two dpad axes get independent neutrals: there is no reason a
    // left/right servo and an up/down servo rest on the same encoder count
    // unless the horns happen to be indexed that way (the paper's build put
    // both at 2048; this one rests 324 counts apart).
    int dpad_lr_default_;
    int dpad_ud_default_;
    int dpad_servo_right_;
    int dpad_servo_left_;
    int dpad_servo_up_;
    int dpad_servo_down_;
    int button_servo_default_;
    int button_deflection_;

    // Motion profile and safety.
    int goal_speed_;
    int goal_acc_;
    int overcurrent_counts_;
};

#endif // ROBOTROLLER_H
