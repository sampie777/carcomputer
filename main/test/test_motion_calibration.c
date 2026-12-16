//
// Created by samuel on 2026/12/16.
//

#include "test_motion_calibration.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../control/buttons.h"
#include "../control/control.h"
#include "../math.h"
#include "../peripherals/display/display.h"
#include "../utils.h"
#include "mocks/carcomputer/peripherals/mpu9250.h"
#include "utils/common.h"
#include "utils/video.h"

#define STEP_MS (50)
#define GRAVITY_MS2 (9.81)
#define EPSILON (0.03)

// Build a 3x3 car-to-sensor mounting rotation matrix from arbitrary Euler angles (degrees)
static void build_mount_matrix(double mount[3][3], double yaw_deg, double pitch_deg, double roll_deg) {
    double cy = cos(deg_to_rad(yaw_deg)), sy = sin(deg_to_rad(yaw_deg));
    double cp = cos(deg_to_rad(pitch_deg)), sp = sin(deg_to_rad(pitch_deg));
    double cr = cos(deg_to_rad(roll_deg)), sr = sin(deg_to_rad(roll_deg));

    // R = Rz(yaw) * Ry(pitch) * Rx(roll)
    mount[0][0] = cy * cp;
    mount[0][1] = cy * sp * sr - sy * cr;
    mount[0][2] = cy * sp * cr + sy * sr;

    mount[1][0] = sy * cp;
    mount[1][1] = sy * sp * sr + cy * cr;
    mount[1][2] = sy * sp * cr - cy * sr;

    mount[2][0] = -sp;
    mount[2][1] = cp * sr;
    mount[2][2] = cp * cr;
}

// Convert a car-frame proper acceleration vector (left, forward, down) in g to sensor raw_accel
static Vector3 car_to_sensor(const double mount[3][3], double left_g, double forward_g, double down_g) {
    Vector3 out = {
        .x = mount[0][0] * left_g + mount[0][1] * forward_g + mount[0][2] * down_g,
        .y = mount[1][0] * left_g + mount[1][1] * forward_g + mount[1][2] * down_g,
        .z = mount[2][0] * left_g + mount[2][1] * forward_g + mount[2][2] * down_g,
    };
    return out;
}

static void assert_near(const char *label, double actual, double expected, double tol) {
    if (fabs(actual - expected) <= tol) return;
    printf("[FAIL] %s: actual=%.4f expected=%.4f (tol=%.4f)\n", label, actual, expected, tol);
    assert(fabs(actual - expected) <= tol);
}

static void init_sim_state(State *state) {
    state->boot.is_booting = false;
    state->power_off_count_down_sec = -1;
    state->device_name = "Default";
    state->location.time.timezone = 2;
    state->a9g.initialized = true;
    state->location.is_gps_on = true;
    state->car.gas_pedal_connected = true;
    state->car.is_connected = true;
    state->car.is_ignition_on = true;
    state->car.speed = 0;
    state->display.current_screen = Screen_Speed;

    // Arbitrary uncalibrated default bias before calibration runs
    state->motion.bias = (Vector3) {1.1, -0.04, 0.01};
    mpu9250_init(state);
}

static void verify_calibrated_axes(State *state, const double mount[3][3], const char *tag) {
    // 1. At rest on level ground -> (0, 0, -1)
    state->motion.raw_accel = car_to_sensor(mount, 0.0, 0.0, -1.0);
    mpu9250_read(state);
    assert_near("rest accel_x", state->motion.accel_x, 0.0, EPSILON);
    assert_near("rest accel_y", state->motion.accel_y, 0.0, EPSILON);
    assert_near("rest accel_z", state->motion.accel_z, -1.0, EPSILON);

    // 2. Accelerating forward at 0.25g -> (0, +0.25, -1)
    state->motion.raw_accel = car_to_sensor(mount, 0.0, 0.25, -1.0);
    mpu9250_read(state);
    assert_near("forward accel_x", state->motion.accel_x, 0.0, EPSILON);
    assert_near("forward accel_y", state->motion.accel_y, 0.25, EPSILON);
    assert_near("forward accel_z", state->motion.accel_z, -1.0, EPSILON);

    // 3. Braking at 0.30g -> (0, -0.30, -1)
    state->motion.raw_accel = car_to_sensor(mount, 0.0, -0.30, -1.0);
    mpu9250_read(state);
    assert_near("brake accel_x", state->motion.accel_x, 0.0, EPSILON);
    assert_near("brake accel_y", state->motion.accel_y, -0.30, EPSILON);
    assert_near("brake accel_z", state->motion.accel_z, -1.0, EPSILON);

    // 4. Turning left at 0.20g -> (+0.20, 0, -1)
    state->motion.raw_accel = car_to_sensor(mount, 0.20, 0.0, -1.0);
    mpu9250_read(state);
    assert_near("left turn accel_x", state->motion.accel_x, 0.20, EPSILON);
    assert_near("left turn accel_y", state->motion.accel_y, 0.0, EPSILON);
    assert_near("left turn accel_z", state->motion.accel_z, -1.0, EPSILON);

    printf("[PASS] %s: level, forward, braking, and left turn verified!\n", tag);
}

static void run_calibration_simulation(bool in_reverse, bool render_video) {
    mpu9250_mock_reset_nvs();

    // Mount sensor at an arbitrary tilted/rotated orientation (yaw=115, pitch=35, roll=25)
    double mount[3][3];
    build_mount_matrix(mount, 115.0, 35.0, 25.0);

    State state = {0};
    if (render_video) video_init(&state);
    init_sim_state(&state);
    display_init();

    // Establish baseline sensor reading at rest
    state.motion.raw_accel = car_to_sensor(mount, 0.0, 0.0, -1.0);
    mpu9250_read(&state);

    bool saw_sampling_level = false;
    bool saw_wait_movement = false;
    bool saw_sampling_forward = false;
    bool saw_done = false;

    const int total_duration_ms = 14000;
    for (int elapsed = 0; elapsed <= total_duration_ms; elapsed += STEP_MS) {
        // --- Menu navigation via buttons ---
        // 0.3s: Open Main Menu from Speed screen
        if (elapsed == 300) {
            control_buttons_handle(&state, BUTTON_CANCEL);
            assert(state.display.current_screen == Screen_Menu);
        }
        // 0.6s -> 0.9s: Scroll to Actions (Sensors -> Actions)
        if (elapsed == 600) control_buttons_handle(&state, BUTTON_DECREASE);
        if (elapsed == 900) control_buttons_handle(&state, BUTTON_DECREASE);
        // 1.2s: Open Actions menu
        if (elapsed == 1200) {
            control_buttons_handle(&state, BUTTON_CONFIRM);
            assert(state.display.current_screen == Screen_Actions);
        }
        // 1.5s: Scroll up twice to wrap to "Calibrate motion"
        if (elapsed == 1500) {
            control_buttons_handle(&state, BUTTON_INCREASE);
            control_buttons_handle(&state, BUTTON_INCREASE);
            assert(state.display.actions_option_selection == ScreenActionsOptions_CalibrateMotion);
        }
        // 1.8s: Click "Calibrate motion"
        if (elapsed == 1800) {
            control_buttons_handle(&state, BUTTON_CONFIRM);
            assert(state.display.current_screen == Screen_MotionCalibration);
            assert(state.motion.calibration.status == MotionCalibrationStep_WaitStationary);
        }

        // --- Simulated driving ---
        double a_fwd_ms2 = 0.0;
        double a_left_g = 0.0;
        state.car.is_braking = false;

        if (elapsed >= 4800 && elapsed < 8200) {
            // Pull away smoothly after level calibration completes (~3.8s)
            state.car.is_in_reverse = in_reverse;
            if (in_reverse && elapsed >= 7400) {
                // Simulate braking at the end of reversing out of a spot
                state.car.is_braking = true;
                a_fwd_ms2 = -2.2;
            } else {
                a_fwd_ms2 = in_reverse ? 1.5 : 1.8;
            }
            state.car.speed += a_fwd_ms2 * (STEP_MS / 1000.0) * 3.6;
            if (state.car.speed < 0.0) {
                state.car.speed = 0.0;
                a_fwd_ms2 = 0.0;
            }
        } else if (elapsed >= 8200 && elapsed < 9200) {
            // Decelerate back to a stop
            state.car.is_braking = true;
            double decel = -3.0;
            double prev_speed = state.car.speed;
            state.car.speed += decel * (STEP_MS / 1000.0) * 3.6;
            if (state.car.speed < 0.0) state.car.speed = 0.0;
            a_fwd_ms2 = (state.car.speed - prev_speed) / 3.6 / (STEP_MS / 1000.0);
        } else if (elapsed >= 9200) {
            state.car.speed = 0.0;
            state.car.is_in_reverse = false;
            a_fwd_ms2 = 0.0;
        }

        // After returning to Actions (~10.5s), open Sensors -> Graphical level screen to show level bubble
        if (elapsed == 11000) {
            assert(state.display.current_screen == Screen_Actions);
            control_buttons_handle(&state, BUTTON_CANCEL); // Back to Menu (still on Actions)
        }
        if (elapsed == 11300) control_buttons_handle(&state, BUTTON_INCREASE); // Actions -> Sensors
        if (elapsed == 11600) {
            control_buttons_handle(&state, BUTTON_CONFIRM); // Open Sensors (numeric values)
            assert(state.display.current_screen == Screen_Sensors);
        }
        if (elapsed == 12400) control_buttons_handle(&state, BUTTON_DECREASE); // Graphical level bubble

        // Briefly apply a left turn G-force on the graphical screen to visualize response
        if (elapsed >= 12900 && elapsed < 13500) {
            a_left_g = 0.25;
        }

        double signed_fwd_g = (state.car.is_in_reverse ? -1.0 : 1.0) * (a_fwd_ms2 / GRAVITY_MS2);
        state.motion.raw_accel = car_to_sensor(mount, a_left_g, signed_fwd_g, -1.0);

        mpu9250_read(&state);
        control_process_car(&state);
        control_run_motion_calibration(&state);

        if (state.motion.calibration.status == MotionCalibrationStep_SamplingLevel) saw_sampling_level = true;
        if (state.motion.calibration.status == MotionCalibrationStep_WaitMovement) saw_wait_movement = true;
        if (state.motion.calibration.status == MotionCalibrationStep_SamplingForward) saw_sampling_forward = true;
        if (state.motion.calibration.status == MotionCalibrationStep_Done) saw_done = true;

        if (render_video) video_display_update();
        step_time(STEP_MS);
    }

    assert(saw_sampling_level);
    assert(saw_wait_movement);
    assert(saw_sampling_forward);
    assert(saw_done);
    assert(state.motion.calibration.status == MotionCalibrationStep_Off);

    // Verify calibrated rotation on current state
    verify_calibrated_axes(&state, mount, in_reverse ? "reverse calibration" : "forward calibration");

    // Simulate reboot: fresh State loads saved calibration from NVS via mpu9250_init()
    State rebooted = {0};
    init_sim_state(&rebooted);
    verify_calibrated_axes(&rebooted, mount, in_reverse ? "reverse reboot NVS reload" : "forward reboot NVS reload");

    // Verify cancelling calibration leaves saved calibration intact and returns to Actions
    rebooted.display.current_screen = Screen_Actions;
    rebooted.display.actions_option_selection = ScreenActionsOptions_CalibrateMotion;
    control_buttons_handle(&rebooted, BUTTON_CONFIRM);
    assert(rebooted.display.current_screen == Screen_MotionCalibration);
    control_buttons_handle(&rebooted, BUTTON_CANCEL);
    assert(rebooted.display.current_screen == Screen_Actions);
    assert(rebooted.motion.calibration.status == MotionCalibrationStep_Off);
    verify_calibrated_axes(&rebooted, mount, "post-cancel intact");

    if (render_video) {
        video_render(1000 / STEP_MS);
    }
}

void test_motion_calibration() {
    run_calibration_simulation(false, true);
}

void test_motion_calibration_reverse() {
    run_calibration_simulation(true, true);
}
