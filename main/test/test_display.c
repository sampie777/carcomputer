//
// Created by Samuel-Anton Jansen on 2025/11/07.
//


#define STEP (50)
#define RUN_TIME (15000)

#include "test_display.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_cruisecontrol.h"
#include "../utils.h"
#include "../peripherals/display/display.h"
#include "../peripherals/settings.h"
#include "mocks/carcomputer/peripherals/display/sh1106_i2c.h"
#include "mocks/idf/esp_timer.h"
#include "utils/common.h"
#include "../control/cruise_control.h"
#include "../control/control.h"
#include "../control/buttons.h"
#include "utils/graph.h"
#include "utils/video.h"


void test_display_cruisecontrol() {
    system("rm ../../../test_output/screen*.bmp");

    State state = {0};
    video_init(&state);
    state.boot.is_booting = false;
    state.power_off_count_down_sec = -1;
    state.speed_control.cruise_control.pidKp = CRUISE_CONTROL_PID_Kp;
    state.speed_control.cruise_control.pidKi = CRUISE_CONTROL_PID_Ki;
    state.speed_control.cruise_control.pidKd = CRUISE_CONTROL_PID_Kd;
    state.device_name = "Default";
    state.location.time.timezone = 2; // GMT+2
    state.motion.bias.x = 1.1;
    state.motion.bias.y = -0.04;
    state.motion.bias.z = 0.01;
    state.a9g.initialized = true;
    state.location.is_gps_on = true;

    state.car.gas_pedal_connected = true;
    state.car.is_connected = true;
    state.car.is_braking = false;
    state.car.estimated_gear = Gear1;
    state.car.is_parking_brake_on = false;

    state.car.speed = 50;
    state.car.gas_pedal = 0;
    state.speed_control.cruise_control.enabled = true;
    cruise_control_step(&state);
    state.car.speed = 35;

    display_init();

    for (int i = 0; i < RUN_TIME / STEP; i++) {
        simulate_car_step(&state, STEP);

        control_cruise_control(&state);
        control_process_car(&state);

        video_display_update();
        step_time(STEP);
    }

    video_render(1000 / STEP);
    video_display_update();
}

void test_display_error_log() {
    State state = {0};
    display_init();

    // Test duplicate coalescing (including interleaved duplicates)
    error_log_add(&state, "CANbus timeout");
    error_log_add(&state, "CAN readMessage error = ERROR_FAIL");
    error_log_add(&state, "CANbus timeout");
    error_log_add(&state, "CAN readMessage error = ERROR_FAIL");
    assert(state.error_log.count == 2);
    assert(state.error_log.has_unread == true);
    assert(state.error_log.entries[0].count == 2);
    assert(state.error_log.entries[1].count == 2);

    // Test set_error logs into error_log
    set_error(&state, ERROR_SPI_FAILED);
    assert(state.error_log.count == 3);

    // Test ring buffer wraparound
    for (int i = 0; i < ERROR_LOG_MAX_ENTRIES + 3; i++) {
        error_log_add(&state, "Err %d", i);
    }
    assert(state.error_log.count == ERROR_LOG_MAX_ENTRIES);

    // Viewing ScreenAbout_Errors clears has_unread
    state.display.current_screen = Screen_About;
    state.display.subscreen.about = ScreenAbout_Errors;
    display_update(&state);
    assert(state.error_log.has_unread == false);

    // BUTTON_DECREASE scrolls through entries, BUTTON_CONFIRM clears log
    control_buttons_handle(&state, BUTTON_DECREASE);
    assert(state.error_log.scroll_index == 1);
    control_buttons_handle(&state, BUTTON_CONFIRM);
    assert(state.error_log.count == 0);
    assert(state.error_log.scroll_index == 0);
}

void test_display_shutdown_trip_summary() {
    State state = {0};
    settings_mock_reset_nvs();
    state.boot.is_booting = false;
    state.power_off_count_down_sec = -1;
    state.trip.fuel_price_per_liter = TRIP_DEFAULT_FUEL_PRICE_PER_LITER;

    // Navigate Main Menu -> Settings -> Edit fuel cost and save to NVS
    state.display.current_screen = Screen_Menu;
    state.display.menu_option_selection = ScreenMenuOption_Settings;
    control_buttons_handle(&state, BUTTON_CONFIRM);
    assert(state.display.current_screen == Screen_Settings);
    assert(state.display.subscreen.settings == SubScreenSettings_Select);

    control_buttons_handle(&state, BUTTON_CONFIRM);
    assert(state.display.subscreen.settings == SubScreenSettings_Edit);

    // Move from Factor to Apply and increase by 0.01 (default factor = -2)
    control_buttons_handle(&state, BUTTON_CONFIRM);
    control_buttons_handle(&state, BUTTON_INCREASE);
    assert(state.trip.fuel_price_per_liter > 22.509 && state.trip.fuel_price_per_liter < 22.511);

    // Verify NVS reload restores saved value
    State reloaded = {0};
    reloaded.trip.fuel_price_per_liter = TRIP_DEFAULT_FUEL_PRICE_PER_LITER;
    assert(settings_load(&reloaded) == true);
    assert(reloaded.trip.fuel_price_per_liter == state.trip.fuel_price_per_liter);

    // Simulate driving and rendering shutdown trip summary
    state.trip.total_time_ms = 3661000; // 01:01:01
    state.trip.distance_km = 50.0;
    state.trip.max_speed = 110.0;
    state.trip.avg_speed = 49.2;
    state.car.fuel_used_liters = 4.25;
    state.power_off_count_down_sec = 3;

    display_init();
    display_update(&state);
}

void test_display_sms() {
    system("rm ../../../test_output/screen*.bmp");

    State state = {0};
    video_init(&state);
    state.boot.is_booting = false;
    state.power_off_count_down_sec = -1;
    state.device_name = "Default";
    state.car.gas_pedal_connected = true;
    state.car.is_connected = true;
    state.car.is_braking = false;
    state.car.estimated_gear = Gear1;
    state.car.is_parking_brake_on = false;

    state.display.current_screen = Screen_Actions;
    state.display.actions_option_selection = ScreenActionsOptions_ActivateSim;

    display_init();


    for (int i = 0; i < RUN_TIME / STEP; i++) {
        if (i == 5) {
            control_buttons_handle(&state, BUTTON_CONFIRM);
            state.display.actions_option_selection = ScreenActionsOptions_ActivateDiagnostics;
        }

        simulate_car_step(&state, STEP);

        control_cruise_control(&state);
        control_process_car(&state);

        video_display_update();
        step_time(STEP);
    }

    video_render(1000 / STEP);
}

void test_display_aboutcar() {
    State state = {0};
    video_init(&state);
    state.boot.is_booting = false;
    state.power_off_count_down_sec = -1;
    state.speed_control.cruise_control.pidKp = CRUISE_CONTROL_PID_Kp;
    state.speed_control.cruise_control.pidKi = CRUISE_CONTROL_PID_Ki;
    state.speed_control.cruise_control.pidKd = CRUISE_CONTROL_PID_Kd;
    state.device_name = "Default";
    state.location.time.timezone = 2; // GMT+2
    state.motion.bias.x = 1.1;
    state.motion.bias.y = -0.04;
    state.motion.bias.z = 0.01;
    state.a9g.initialized = true;
    state.location.is_gps_on = true;

    state.car.gas_pedal_connected = true;
    state.car.is_connected = true;
    state.car.is_braking = false;
    state.car.estimated_gear = Gear1;
    state.car.is_parking_brake_on = false;
    sprintf(state.storage.filename, "file.csv");

    display_init();

    for (int i = 0; i < RUN_TIME / STEP; i++) {
        if (next_button(i)) control_buttons_handle(&state, BUTTON_CANCEL);  // Go to main menu
        if (next_button(i)) control_buttons_handle(&state, BUTTON_INCREASE);
        if (next_button(i)) control_buttons_handle(&state, BUTTON_CONFIRM); // About menu

        simulate_car_step(&state, STEP);

        control_cruise_control(&state);
        control_process_car(&state);

        video_display_update();
        step_time(STEP);
    }

    // video_render(1000 / STEP);
    video_init(&state);
    video_display_update();
}

void test_display_lock_car() {
    _esp_timer_set_time(100 * 1000);
    State state = {
        .power_off_count_down_sec = -1,
        .car.is_ignition_on = true,
        .car.is_braking = true,
        .storage.is_connected = true,
        .car.speed = 100,
        .car.odometer_start = 100,
        .car.odometer = 110,
        .car.is_locked = false,
        .speed_control.cruise_control.target_speed = 120,
        .speed_control.virtual_gas_pedal = 0.3,
    };
    video_init(&state);
    sprintf(state.storage.filename, "file.csv");

    display_init();

    for (int i = 0; i < RUN_TIME / STEP; i++) {
        simulate_car_step(&state, STEP);
        if (esp_timer_get_time_ms() == 7000) {
            state.car.odometer += 10;
        }

        if (esp_timer_get_time_ms() == 4000) {
            printf("Unlock car\n");
            state.car.is_locked = false;
        }
        if (esp_timer_get_time_ms() == 3000) {
            printf("Lock car\n");
            state.car.is_locked = true;
        }

        control_manage_car_lock(&state);
        control_cruise_control(&state);
        control_process_car(&state);

        video_display_update();
        step_time(STEP);
    }

    video_render(1000 / STEP);
}

void test_display_cruisecontrol_subscreen_graph() {
    State state = {0};
    video_init(&state);
    state.boot.is_booting = false;
    state.power_off_count_down_sec = -1;
    state.speed_control.cruise_control.pidKp = CRUISE_CONTROL_PID_Kp;
    state.speed_control.cruise_control.pidKi = CRUISE_CONTROL_PID_Ki;
    state.speed_control.cruise_control.pidKd = CRUISE_CONTROL_PID_Kd;
    state.device_name = "Default";
    state.location.time.timezone = 2; // GMT+2
    state.motion.bias.x = 1.1;
    state.motion.bias.y = -0.04;
    state.motion.bias.z = 0.01;
    state.a9g.initialized = true;
    state.location.is_gps_on = true;

    state.car.gas_pedal_connected = true;
    state.car.is_connected = true;
    state.car.is_braking = false;
    state.car.estimated_gear = Gear1;
    state.car.is_parking_brake_on = false;

    state.car.speed = 50;
    state.car.gas_pedal = 0;
    state.speed_control.cruise_control.enabled = true;
    cruise_control_step(&state);
    state.car.speed = 35;


    display_init();
    Graph gas_pedal_graph = {.max = 1, .min = 0, .size = 0};

    for (int i = 0; i < RUN_TIME / STEP; i++) {
        if (esp_timer_get_time_ms() == 2000) control_buttons_handle(&state, BUTTON_CONFIRM);
        if (esp_timer_get_time_ms() == 3000) control_buttons_handle(&state, BUTTON_CANCEL);
        if (esp_timer_get_time_ms() == 4000) control_buttons_handle(&state, BUTTON_DECREASE);
        if (esp_timer_get_time_ms() == 5000) control_buttons_handle(&state, BUTTON_DECREASE);
        if (esp_timer_get_time_ms() == 6000) control_buttons_handle(&state, BUTTON_CANCEL);
        if (esp_timer_get_time_ms() == 7000) control_buttons_handle(&state, BUTTON_CONFIRM);
        if (esp_timer_get_time_ms() == 8000) control_buttons_handle(&state, BUTTON_CONFIRM);
        if (esp_timer_get_time_ms() == 9000) state.car.gas_pedal = 0.5;
        if (esp_timer_get_time_ms() == 10000) state.car.gas_pedal = 0.0;

        simulate_car_step(&state, STEP);

        control_cruise_control(&state);
        control_process_car(&state);

        graph_add(&gas_pedal_graph, state.speed_control.virtual_gas_pedal);
        video_display_update();
        step_time(STEP);
    }

    video_render(1000 / STEP);
    video_display_update();
    graph_render(&gas_pedal_graph, "../../../test_output/gas_pedal_graph.bmp");
}

void test_display_cruisecontrol_subscreen_eta() {
    system("rm ../../../test_output/screen*.bmp");

    State state = {0};
    video_init(&state);
    state.boot.is_booting = false;
    state.power_off_count_down_sec = -1;
    state.speed_control.cruise_control.pidKp = CRUISE_CONTROL_PID_Kp;
    state.speed_control.cruise_control.pidKi = CRUISE_CONTROL_PID_Ki;
    state.speed_control.cruise_control.pidKd = CRUISE_CONTROL_PID_Kd;
    state.device_name = "Default";
    state.location.time.timezone = 2; // GMT+2
    state.motion.bias.x = 1.1;
    state.motion.bias.y = -0.04;
    state.motion.bias.z = 0.01;
    state.a9g.initialized = true;
    state.location.is_gps_on = true;

    state.car.gas_pedal_connected = true;
    state.car.is_connected = true;
    state.car.is_braking = false;
    state.car.estimated_gear = Gear1;
    state.car.is_parking_brake_on = false;

    state.car.speed = 50;
    state.speed_control.cruise_control.enabled = true;
    cruise_control_step(&state);
    state.car.speed = 35;

    display_init();

    for (int i = 0; i < RUN_TIME / STEP; i++) {
        if (esp_timer_get_time_ms() == 100) control_buttons_handle(&state, BUTTON_CONFIRM);
        if (esp_timer_get_time_ms() == 300) control_buttons_handle(&state, BUTTON_CONFIRM);
        if (esp_timer_get_time_ms() == 4000) state.speed_control.cruise_control.eta_target_speed = 1;
        if (esp_timer_get_time_ms() == 5000) control_buttons_handle(&state, BUTTON_DECREASE);
        if (esp_timer_get_time_ms() == 7000) control_buttons_handle(&state, BUTTON_VOLUME_DOWN_LONG_PRESS);
        if (esp_timer_get_time_ms() == 6000) control_buttons_handle(&state, BUTTON_CANCEL);

        simulate_car_step(&state, STEP);

        control_cruise_control(&state);
        control_process_car(&state);

        // display_update(_state);
        video_display_update();
        step_time(STEP);
    }

    video_render(1000 / STEP);
}

void test_display_speed_pedal_control() {
    system("rm ../../../test_output/screen*.bmp");

    State state = {0};
    video_init(&state);
    state.boot.is_booting = false;
    state.power_off_count_down_sec = -1;
    state.speed_control.cruise_control.pidKp = CRUISE_CONTROL_PID_Kp;
    state.speed_control.cruise_control.pidKi = CRUISE_CONTROL_PID_Ki;
    state.speed_control.cruise_control.pidKd = CRUISE_CONTROL_PID_Kd;
    state.device_name = "Default";
    state.location.time.timezone = 2; // GMT+2
    state.motion.bias.x = 1.1;
    state.motion.bias.y = -0.04;
    state.motion.bias.z = 0.01;
    state.a9g.initialized = true;
    state.location.is_gps_on = true;

    state.car.gas_pedal_connected = true;
    state.car.is_connected = true;
    state.car.is_braking = false;
    state.car.estimated_gear = Gear1;
    state.car.is_parking_brake_on = false;

    state.car.speed = 50;
    state.car.gas_pedal = 0.3;

    display_init();

    for (int i = 0; i < RUN_TIME / STEP; i++) {
        if (esp_timer_get_time_ms() == 1000) control_buttons_handle(&state, BUTTON_DECREASE);
        if (esp_timer_get_time_ms() == 2000) control_buttons_handle(&state, BUTTON_CONFIRM);
        if (esp_timer_get_time_ms() == 4200) state.car.gas_pedal *= 0.75;
        if (esp_timer_get_time_ms() == 4500) state.car.gas_pedal *= 0.5;
        if (esp_timer_get_time_ms() == 4700) state.car.gas_pedal *= 0.5;
        if (esp_timer_get_time_ms() == 5000) state.car.gas_pedal = 0;
        if (esp_timer_get_time_ms() == 9000) state.car.gas_pedal = 0.3;
        if (esp_timer_get_time_ms() == 11200) state.car.gas_pedal *= 0.75;
        if (esp_timer_get_time_ms() == 11500) state.car.gas_pedal *= 0.5;
        if (esp_timer_get_time_ms() == 11700) state.car.gas_pedal *= 0.5;
        if (esp_timer_get_time_ms() == 12000) state.car.gas_pedal = 0;
        if (esp_timer_get_time_ms() == 14000) control_buttons_handle(&state, BUTTON_CANCEL);

        simulate_car_step(&state, STEP);

        control_cruise_control(&state);
        control_process_car(&state);

        video_display_update();
        step_time(STEP);
    }

    video_render(1000 / STEP);
    video_display_update();
}

void test_display_error_log() {
    State state = {0};
    display_init();

    // Test duplicate coalescing (including interleaved duplicates)
    error_log_add(&state, "CANbus timeout");
    error_log_add(&state, "CAN readMessage error = ERROR_FAIL");
    error_log_add(&state, "CANbus timeout");
    error_log_add(&state, "CAN readMessage error = ERROR_FAIL");
    assert(state.error_log.count == 2);
    assert(state.error_log.has_unread == true);
    assert(state.error_log.entries[0].count == 2);
    assert(state.error_log.entries[1].count == 2);

    // Test set_error logs into error_log
    set_error(&state, ERROR_SPI_FAILED);
    assert(state.error_log.count == 3);

    // Test ring buffer wraparound
    for (int i = 0; i < ERROR_LOG_MAX_ENTRIES + 3; i++) {
        error_log_add(&state, "Err %d", i);
    }
    assert(state.error_log.count == ERROR_LOG_MAX_ENTRIES);

    // Viewing ScreenAbout_Errors clears has_unread
    state.display.current_screen = Screen_About;
    state.display.subscreen.about = ScreenAbout_Errors;
    display_update(&state);
    assert(state.error_log.has_unread == false);

    // BUTTON_DECREASE scrolls through entries, BUTTON_CONFIRM clears log
    control_buttons_handle(&state, BUTTON_DECREASE);
    assert(state.error_log.scroll_index == 1);
    control_buttons_handle(&state, BUTTON_CONFIRM);
    assert(state.error_log.count == 0);
    assert(state.error_log.scroll_index == 0);
}

void test_display_shutdown_trip_summary() {
    State state = {0};
    settings_mock_reset_nvs();
    state.boot.is_booting = false;
    state.power_off_count_down_sec = -1;
    state.trip.fuel_price_per_liter = TRIP_DEFAULT_FUEL_PRICE_PER_LITER;

    // Navigate Main Menu -> Settings -> Edit fuel cost and save to NVS
    state.display.current_screen = Screen_Menu;
    state.display.menu_option_selection = ScreenMenuOption_Settings;
    control_buttons_handle(&state, BUTTON_CONFIRM);
    assert(state.display.current_screen == Screen_Settings);
    assert(state.display.subscreen.settings == SubScreenSettings_Select);

    control_buttons_handle(&state, BUTTON_CONFIRM);
    assert(state.display.subscreen.settings == SubScreenSettings_Edit);

    // Move from Factor to Apply and increase by 0.01 (default factor = -2)
    control_buttons_handle(&state, BUTTON_CONFIRM);
    control_buttons_handle(&state, BUTTON_INCREASE);
    assert(state.trip.fuel_price_per_liter > 22.509 && state.trip.fuel_price_per_liter < 22.511);

    // Verify NVS reload restores saved value
    State reloaded = {0};
    reloaded.trip.fuel_price_per_liter = TRIP_DEFAULT_FUEL_PRICE_PER_LITER;
    assert(settings_load(&reloaded) == true);
    assert(reloaded.trip.fuel_price_per_liter == state.trip.fuel_price_per_liter);

    // Simulate driving and rendering shutdown trip summary
    state.trip.total_time_ms = 3661000; // 01:01:01
    state.trip.distance_km = 50.0;
    state.trip.max_speed = 110.0;
    state.trip.avg_speed = 49.2;
    state.car.fuel_used_liters = 4.25;
    state.power_off_count_down_sec = 3;

    display_init();
    display_update(&state);
}
