//
// Created by samuel on 19-7-22.
//

#include <math.h>
#include <driver/gpio.h>
#include "../config.h"
#include "control.h"
#include "buttons.h"
#include "../peripherals/canbus/canbus.h"
#include "../peripherals/mpu9250.h"
#include "../peripherals/settings.h"
#include "../return_codes.h"
#include "../utils.h"
#include "../error_codes.h"
#include "../peripherals/gas_pedal.h"
#include "cruise_control.h"
#include "speed_control.h"

void control_read_can_bus(State *state) {
    canbus_check_controller_connection(state);
    if (state->car.is_controller_connected) {
        canbus_check_messages(state);
    }

    if (esp_timer_get_time_ms() < state->car.last_can_message_time + CAR_CAN_MAX_MESSAGE_RECEIVE_TIMEOUT) {
        state->car.is_connected = true;
    } else {
        state->car.is_connected = false;
    }
}

void control_read_analog_sensors(State *state) {
    if (gas_pedal_read(state) == RESULT_DISCONNECTED) {
        set_error(state, ERROR_PEDAL_DISCONNECTED);
    }

    mpu9250_read(state);
}

void control_read_user_input(State *state) {
    static int64_t last_read_time = 0;

    if (esp_timer_get_time_ms() < last_read_time + BUTTONS_READ_INTERVAL_MS) return;
    last_read_time = esp_timer_get_time_ms();

    Button button = buttons_get_pressed(&state->buttons, &state->motion);
    control_buttons_handle(state, button);
}

void control_cruise_control(State *state) {
    cruise_control_step(state);
    speed_control_step(state);

    if (!state->speed_control.cruise_control.enabled && !state->speed_control.pedal_control.enabled) {
        gas_pedal_enable(false);
    }

    if (!state->speed_control.cruise_control.enabled) {
        state->display.subscreen.cruise_control = 0;
    }
}

void control_init(State *state) {
    gpio_set_direction(POWER_PIN, GPIO_MODE_OUTPUT);
    gpio_set_direction(CAR_ENGINE_SHUTOFF_DISABLE_PIN, GPIO_MODE_OUTPUT);
    gpio_set_direction(CAR_CLAXON_PIN, GPIO_MODE_OUTPUT);

    canbus_init();
    gas_pedal_init(state, 0);
    buttons_init();
    mpu9250_init(state);
    if (state->trip.fuel_price_per_liter <= 0.0) {
        state->trip.fuel_price_per_liter = TRIP_DEFAULT_FUEL_PRICE_PER_LITER;
    }
    settings_load(state);
}

CarGearPosition estimate_car_gear(CarState *car) {
    static double ratio = 0;

    if (car->is_in_reverse) {
        return GearReverse;
    }

    if (car->rpm == 0) {
        return GearNeutral;
    }

    ratio = ratio * 0.8 + 0.2 * (car->speed / car->rpm_raw * 10000);
    if (ratio > CAR_GEAR_1_RATIO - CAR_GEAR_RATIO_SLACK && ratio < CAR_GEAR_1_RATIO + CAR_GEAR_RATIO_SLACK)
        return Gear1;
    if (ratio > CAR_GEAR_2_RATIO - CAR_GEAR_RATIO_SLACK && ratio < CAR_GEAR_2_RATIO + CAR_GEAR_RATIO_SLACK)
        return Gear2;
    if (ratio > CAR_GEAR_3_RATIO - CAR_GEAR_RATIO_SLACK && ratio < CAR_GEAR_3_RATIO + CAR_GEAR_RATIO_SLACK)
        return Gear3;
    if (ratio > CAR_GEAR_4_RATIO - CAR_GEAR_RATIO_SLACK && ratio < CAR_GEAR_4_RATIO + CAR_GEAR_RATIO_SLACK)
        return Gear4;
    if (ratio > CAR_GEAR_5_RATIO - CAR_GEAR_RATIO_SLACK && ratio < CAR_GEAR_5_RATIO + CAR_GEAR_RATIO_SLACK)
        return Gear5;
    return GearNeutral;
}

void calculate_acceleration(CarState *car) {
    static int64_t last_speed_update_time = 0;
    static double last_speed_ms = -999;

    int64_t current_time = esp_timer_get_time_ms();
    if (current_time < last_speed_update_time + CAR_SPEED_AVERAGE_PERIOD_MS) return;

    double current_speed_ms = car->speed * 1000.0 / 3600.0; // Convert km/h to m/s
    if (last_speed_ms < -900) {
        last_speed_ms = current_speed_ms;
        last_speed_update_time = current_time;
        return;
    }

    double delta_time_s = (double) (current_time - last_speed_update_time) / 1000.0;
    if (delta_time_s <= 0) return;

    double instant_acceleration = (current_speed_ms - last_speed_ms) / delta_time_s;
    car->acceleration = instant_acceleration * 0.4 + car->acceleration * 0.6;

    last_speed_update_time = current_time;
    last_speed_ms = current_speed_ms;
}

static void update_trip_stats(State *state) {
    static int64_t last_update_ms = 0;

    if (state->boot.is_booting) return;

    int64_t now = esp_timer_get_time_ms();
    if (last_update_ms == 0) {
        last_update_ms = now;
        return;
    }

    int64_t dt_ms = now - last_update_ms;
    last_update_ms = now;
    if (dt_ms <= 0) return;

    if (state->power_off_count_down_sec >= 0) return;

    state->trip.total_time_ms += dt_ms;
    state->trip.distance_km += state->car.speed * ((double) dt_ms / 3600000.0);
    if (state->car.speed > state->trip.max_speed) {
        state->trip.max_speed = state->car.speed;
    }
    if (state->trip.total_time_ms > 0) {
        state->trip.avg_speed = state->trip.distance_km / ((double) state->trip.total_time_ms / 3600000.0);
    }
}

void control_process_car(State *state) {
    state->car.estimated_gear = estimate_car_gear(&state->car);
    calculate_acceleration(&state->car);
    update_trip_stats(state);
}

void control_mpu_power(State *state) {
    static int64_t ignition_off_time = 0;

    bool is_engine_or_vehicle_active = state->car.is_connected && (state->car.rpm > 1 || state->car.speed > 1.0);

    if (!state->boot.is_rebooting && (
            state->car.is_ignition_on ||
            is_engine_or_vehicle_active ||
            state->diagnostics.status != DiagnosticsStep_Off // Whether diagnostics is running
        )) {
        gpio_set_level(POWER_PIN, 1);
        ignition_off_time = 0;
        state->power_off_count_down_sec = -1;
        state->display.trip_summary_dismissed = false;
        return;
    }

    if (ignition_off_time == 0) {
        ignition_off_time = esp_timer_get_time_ms();
    }

    state->speed_control.cruise_control.enabled = false;
    long remaining_ms = (long) (ignition_off_time + POWER_OFF_MIN_TIMEOUT_MS - esp_timer_get_time_ms());
    state->power_off_count_down_sec = max(0, (int16_t) ceil(remaining_ms / 1000.0));

    if (remaining_ms > 0 && esp_timer_get_time_ms() < ignition_off_time + POWER_OFF_MIN_TIMEOUT_MS) return;

    state->power_off_count_down_sec = 0;

    if (state->boot.is_rebooting) {
        esp_restart();
    } else {
        gpio_set_level(POWER_PIN, 0);
    }
}

void control_crash_detection(State *state) {
    static int64_t last_sent = 0;
    double total_force = sqrt(
        state->motion.accel_x * state->motion.accel_x
        + state->motion.accel_y * state->motion.accel_y
        + state->motion.accel_z * state->motion.accel_z
    );
    if (total_force < CRASH_DETECTION_CRASH_MIN_G) return;

    if (esp_timer_get_time_ms() < last_sent + CRASH_DETECTION_CRASH_MAX_DURATION_MS) return;
    last_sent = esp_timer_get_time_ms();

    printf("[LOG] control_crash_detection crash detected\n");

#ifdef ICE_CONTACT_NUMBER
    char message[158]; // Max SMS length

    set_error(state, ERROR_CRASH_DETECTED);

    char timestamp[64];
    Time time = state->location.time.year > 2021 ? state->location.time : state->gsm.time;
    if (time.year < 2000) {
        timestamp[0] = '\0';
    } else {
        snprintf(timestamp, sizeof timestamp, "%04d-%02d-%02d'T'%02d:%02d:%02d.000%+d",
                 time.year,
                 time.month,
                 time.day,
                 time.hours,
                 time.minutes,
                 time.seconds,
                 time.timezone);
    }

    printf("[LOG] control_crash_detection constructing message\n");
    snprintf(message, sizeof message, "CRASH! Location: %.5f,%.5f at %s (accuracy: %d%%). Force: %.1f g.",
             state->location.latitude,
             state->location.longitude,
             timestamp,
             state->location.satellites / 4 * 100,
             total_force
    );

    // Loop over all specified numbers and send them
    char numbers[] = ICE_CONTACT_NUMBER;
    char *number = strtok(numbers, ";");
    while (number != NULL) {
        printf("[LOG] control_crash_detection sending message\n");
        gsm_send_sms(&state->gsm, number, message);
        number = strtok(NULL, ";");
    }
#else
    set_error(state, ERROR_CRASH_NO_ICE);
#endif
}

void control_run_diagnostics_activation(State *state) {
    static DiagnosticsStepStatus previous_status = DiagnosticsStep_Off;
    static int64_t wait_timer_end = 0;
    static int64_t press_timer_start = 0;
    static int8_t depressed_count = 0;

    if (state->diagnostics.status != previous_status) {
        if (state->diagnostics.status == DiagnosticsStep_Off) {
            gas_pedal_enable(false);
            state->speed_control.virtual_gas_pedal = 0;
            // Go back to Actions screen
            state->display.current_screen = Screen_Actions;
        } else if (previous_status == DiagnosticsStep_Off) {
            // Start of a new process cycle
            state->display.current_screen = Screen_ActivateDiagnostics;
        }

        wait_timer_end = 0;
        press_timer_start = 0;
        depressed_count = 0;
        previous_status = state->diagnostics.status;
    }

    if (state->diagnostics.status == DiagnosticsStep_Off) {
        return;
    }

    // Init checks
    if (!state->car.is_connected) {
        printf("[Diagnostics] Car not connected\n");
        set_error(state, ERROR_CAR_DISCONNECTED);
        state->diagnostics.status = DiagnosticsStep_Off;
        return;
    }

    if (!state->car.is_controller_connected) {
        printf("[Diagnostics] Car controller not connected\n");
        set_error(state, ERROR_CAR_DISCONNECTED);
        state->diagnostics.status = DiagnosticsStep_Off;
        return;
    }

    if (!state->car.gas_pedal_connected) {
        printf("[Diagnostics] Gas pedal not connected\n");
        set_error(state, ERROR_PEDAL_DISCONNECTED);
        state->diagnostics.status = DiagnosticsStep_Off;
        return;
    }

    // Check if ignition is off before going to the next state
    if (state->diagnostics.status == DiagnosticsStep_IgnitionOff) {
        state->speed_control.virtual_gas_pedal = 0;
        gas_pedal_write(state);
        gas_pedal_enable(true);

        if (state->car.is_ignition_on) return;
        if (state->car.speed > 0) return;
        if (state->car.rpm > 0) return;
        if (state->car.is_braking) return;

        state->diagnostics.status++;
        return;
    }

    if (state->diagnostics.status == DiagnosticsStep_IgnitionOffWait5Sec) {
        if (wait_timer_end <= 0) {
            wait_timer_end = esp_timer_get_time_ms() + DIAGNOSTICS_0_WAIT5SEC_MS;
        }

        if (esp_timer_get_time_ms() >= wait_timer_end) {
            state->diagnostics.status++;
            return;
        }

        if (state->car.is_ignition_on) {
            error_log_add(state, "Diag: ignition unexpectedly on");
            state->diagnostics.status = DiagnosticsStep_IgnitionOff;
            return;
        }
        return;
    }

    // Put car in reset/boot mode
    if (state->diagnostics.status == DiagnosticsStep_IgnitionOn) {
        if (!state->car.is_ignition_on) return;

        state->diagnostics.status++;
        state->diagnostics.process_start_time = esp_timer_get_time_ms();
        state->diagnostics.process_estimated_end_time = state->diagnostics.process_start_time +
                                                        DIAGNOSTICS_1_WAIT3SEC_MS +
                                                        DIAGNOSTICS_2_DEPRESS_PEDAL_COUNT * 2 * DIAGNOSTICS_2_DEPRESS_PEDAL_INTERVAL +
                                                        DIAGNOSTICS_3_WAIT7SEC_MS +
                                                        DIAGNOSTICS_4_DEPRESS_PEDAL_FULLY_TIME;

        return;
    }

    // Safety checks
    if (!state->car.is_ignition_on) {
        error_log_add(state, "Diag: ignition unexpectedly off");
        state->diagnostics.status = DiagnosticsStep_IgnitionOff;
        return;
    }

    if (state->car.rpm > 0) {
        error_log_add(state, "Diag: engine unexpectedly on");
        state->diagnostics.status = DiagnosticsStep_IgnitionOff;
        return;
    }

    // Continue normal procedure
    if (state->diagnostics.status == DiagnosticsStep_IgnitionOnWait3Sec) {
        if (wait_timer_end <= 0) {
            wait_timer_end = esp_timer_get_time_ms() + DIAGNOSTICS_1_WAIT3SEC_MS;
        }

        if (esp_timer_get_time_ms() >= wait_timer_end) {
            state->diagnostics.status++;
            return;
        }
    }

    if (state->diagnostics.status == DiagnosticsStep_DepressPedal5Times) {
        if (depressed_count >= DIAGNOSTICS_2_DEPRESS_PEDAL_COUNT) {
            state->speed_control.virtual_gas_pedal = 0;
            gas_pedal_write(state);
            state->diagnostics.status++;
            return;
        }

        if (esp_timer_get_time_ms() < press_timer_start + DIAGNOSTICS_2_DEPRESS_PEDAL_INTERVAL) return;
        press_timer_start = esp_timer_get_time_ms();

        if (state->speed_control.virtual_gas_pedal < 0.5) {
            printf("[Diagnostics] Pedal in...\n");
            state->speed_control.virtual_gas_pedal = 1;
        } else {
            printf("[Diagnostics] Pedal out...\n");
            state->speed_control.virtual_gas_pedal = 0;
            depressed_count++;
        }
        gas_pedal_write(state);
    }

    if (state->diagnostics.status == DiagnosticsStep_OnWait7Sec) {
        if (wait_timer_end <= 0) {
            wait_timer_end = esp_timer_get_time_ms() + DIAGNOSTICS_3_WAIT7SEC_MS;
        }

        if (esp_timer_get_time_ms() >= wait_timer_end) {
            state->diagnostics.status++;
            return;
        }
    }

    if (state->diagnostics.status == DiagnosticsStep_DepressPedal10Sec) {
        if (wait_timer_end <= 0) {
            state->speed_control.virtual_gas_pedal = 1;
            gas_pedal_write(state);
            // Add some extra time (1000 ms) to make sure
            wait_timer_end = esp_timer_get_time_ms() + DIAGNOSTICS_4_DEPRESS_PEDAL_FULLY_TIME + 1000;
        }

        if (esp_timer_get_time_ms() >= wait_timer_end) {
            state->diagnostics.status++;
            return;
        }
    }

    if (state->diagnostics.status == DiagnosticsStep_ReleasePedal) {
        if (wait_timer_end <= 0) {
            wait_timer_end = esp_timer_get_time_ms() + 3000;
            state->speed_control.virtual_gas_pedal = 0;
            gas_pedal_write(state);
            gas_pedal_enable(false);
        }

        if (esp_timer_get_time_ms() >= wait_timer_end) {
            state->diagnostics.status = DiagnosticsStep_Off;
            return;
        }
    }
}

void control_run_motion_calibration(State *state) {
    MotionCalibrationState *cal = &state->motion.calibration;
    if (cal->status == MotionCalibrationStep_Off) return;
    if (!state->motion.connected) return;

    int64_t now = esp_timer_get_time_ms();

    if (cal->status == MotionCalibrationStep_WaitStationary) {
        if (state->car.speed > MOTION_CALIBRATION_STATIONARY_MAX_SPEED) return;

        cal->gravity_sum = (Vector3) {0, 0, 0};
        cal->gravity_samples = 0;
        cal->last_sample_time = 0;
        cal->step_start_time = now;
        cal->step_duration_ms = MOTION_CALIBRATION_LEVEL_DURATION_MS;
        cal->status = MotionCalibrationStep_SamplingLevel;
        return;
    }

    if (cal->status == MotionCalibrationStep_SamplingLevel) {
        if (state->car.speed > MOTION_CALIBRATION_STATIONARY_MAX_SPEED) {
            cal->status = MotionCalibrationStep_WaitStationary;
            return;
        }

        if (now >= cal->last_sample_time + MOTION_SENSOR_READ_INTERVAL_MS) {
            cal->last_sample_time = now;
            cal->gravity_sum.x += state->motion.raw_accel.x;
            cal->gravity_sum.y += state->motion.raw_accel.y;
            cal->gravity_sum.z += state->motion.raw_accel.z;
            cal->gravity_samples++;
        }

        if (now < cal->step_start_time + cal->step_duration_ms) return;
        if (cal->gravity_samples == 0) {
            cal->status = MotionCalibrationStep_WaitStationary;
            return;
        }

        cal->gravity.x = cal->gravity_sum.x / cal->gravity_samples;
        cal->gravity.y = cal->gravity_sum.y / cal->gravity_samples;
        cal->gravity.z = cal->gravity_sum.z / cal->gravity_samples;

        if (vector3_length(cal->gravity.x, cal->gravity.y, cal->gravity.z) < 0.5) {
            cal->status = MotionCalibrationStep_WaitStationary;
            return;
        }

        printf("[MotionCal] Level captured: (%.3f, %.3f, %.3f)\n",
               cal->gravity.x, cal->gravity.y, cal->gravity.z);
        cal->step_start_time = now;
        cal->status = MotionCalibrationStep_WaitMovement;
        return;
    }

    if (cal->status == MotionCalibrationStep_WaitMovement) {
        if (state->car.speed < MOTION_CALIBRATION_MOVEMENT_MIN_SPEED) return;

        cal->is_in_reverse = state->car.is_in_reverse;
        cal->forward_sum = (Vector3) {0, 0, 0};
        cal->forward_samples = 0;
        cal->last_sample_time = 0;
        cal->step_start_time = now;
        cal->step_duration_ms = MOTION_CALIBRATION_FORWARD_DURATION_MS;
        cal->status = MotionCalibrationStep_SamplingForward;
        printf("[MotionCal] Movement detected (%s), sampling for %d ms\n",
               cal->is_in_reverse ? "reverse" : "forward",
               MOTION_CALIBRATION_FORWARD_DURATION_MS);
        return;
    }

    if (cal->status == MotionCalibrationStep_SamplingForward) {
        cal->is_in_reverse = state->car.is_in_reverse;

        if (now >= cal->last_sample_time + MOTION_SENSOR_READ_INTERVAL_MS) {
            cal->last_sample_time = now;

            if (!state->car.is_braking && state->car.acceleration >= -0.05) {
                Vector3 up = cal->gravity;
                normalize(&up);

                Vector3 delta = {
                    .x = state->motion.raw_accel.x - cal->gravity.x,
                    .y = state->motion.raw_accel.y - cal->gravity.y,
                    .z = state->motion.raw_accel.z - cal->gravity.z,
                };
                double vertical = dot_product(delta, up);
                double dir_sign = state->car.is_in_reverse ? -1.0 : 1.0;

                cal->forward_sum.x += (delta.x - vertical * up.x) * dir_sign;
                cal->forward_sum.y += (delta.y - vertical * up.y) * dir_sign;
                cal->forward_sum.z += (delta.z - vertical * up.z) * dir_sign;
                cal->forward_samples++;
            }
        }

        if (now < cal->step_start_time + cal->step_duration_ms) return;

        if (cal->forward_samples == 0) {
            cal->status = MotionCalibrationStep_WaitMovement;
            return;
        }

        Vector3 forward_avg = {
            .x = cal->forward_sum.x / cal->forward_samples,
            .y = cal->forward_sum.y / cal->forward_samples,
            .z = cal->forward_sum.z / cal->forward_samples,
        };

        if (vector3_length(forward_avg.x, forward_avg.y, forward_avg.z) < MOTION_CALIBRATION_MIN_FORWARD_ACCEL_G) {
            printf("[MotionCal] Forward acceleration signal too weak, waiting for movement again\n");
            cal->status = MotionCalibrationStep_WaitMovement;
            return;
        }

        normalize(&forward_avg);
        state->motion.bias = cal->gravity;
        state->motion.forward = forward_avg;
        compute_rotation_matrix_with_forward(state->motion.rotation_matrix, state->motion.bias, state->motion.forward);
        mpu9250_save_calibration(state);

        cal->step_start_time = now;
        cal->step_duration_ms = MOTION_CALIBRATION_DONE_DISPLAY_MS;
        cal->status = MotionCalibrationStep_Done;
        return;
    }

    if (cal->status == MotionCalibrationStep_Done) {
        if (now < cal->step_start_time + cal->step_duration_ms) return;

        cal->status = MotionCalibrationStep_Off;
        if (state->display.current_screen == Screen_MotionCalibration) {
            state->display.current_screen = Screen_Actions;
        }
    }
}

void control_run_compass_calibration(State *state) {
    CompassCalibrationState *cal = &state->motion.compass_calibration;
    if (!cal->active) return;
    if (!state->motion.connected || !state->motion.has_compass) return;
    if (state->car.is_braking) return;

    Vector3 raw = state->motion.raw_compass;
    if (vector3_length(raw.x, raw.y, raw.z) < 1e-3) return;

    if (!cal->has_samples) {
        cal->min = raw;
        cal->max = raw;
        cal->has_samples = true;
        return;
    }

    if (raw.x < cal->min.x) cal->min.x = raw.x;
    if (raw.y < cal->min.y) cal->min.y = raw.y;
    if (raw.z < cal->min.z) cal->min.z = raw.z;

    if (raw.x > cal->max.x) cal->max.x = raw.x;
    if (raw.y > cal->max.y) cal->max.y = raw.y;
    if (raw.z > cal->max.z) cal->max.z = raw.z;

    state->motion.compass_offset.x = (cal->min.x + cal->max.x) / 2.0;
    state->motion.compass_offset.y = (cal->min.y + cal->max.y) / 2.0;
    state->motion.compass_offset.z = (cal->min.z + cal->max.z) / 2.0;
}

void control_manage_car_lock(State *state) {
    static uint32_t last_unlocked_odometer = 0;
    static bool was_locked = false;
    static bool has_auto_locked = false;
    state->car.should_be_locked = false;

    if (state->car.speed < 30) {
        has_auto_locked = false;
    } else if (state->car.speed > 35 && !has_auto_locked) {
        has_auto_locked = true;
        if (!state->car.is_locked) {
            canbus_send_lock_doors(state, true);
        }
    }

    if ((!state->car.is_locked && was_locked) || (last_unlocked_odometer == 0 && state->car.odometer > 0)) {
        last_unlocked_odometer = state->car.odometer;
    }
    was_locked = state->car.is_locked;

    if (state->car.is_locked) return;
    if (state->car.speed < 30) return;
    // Dismiss alert after 30 km of driving
    if (state->car.odometer_start > 0 && state->car.odometer - last_unlocked_odometer > 30) return;

    state->car.should_be_locked = true;
}
