//
// Created by samuel on 9-12-22.
//

#include <math.h>
#include <stdio.h>
#include "display_screens.h"
#include "display.h"
#include "../../utils.h"
#include "../adc.h"
#include "special_chars.h"
#include "../../build_info.h"
#include "font.h"

/**
 * Display all available ASCII characters on the current screen.
 * @param state
 * @param display
 */
void content_alphabet(const State *state, SH1106Config *display) {
    int offset_y = STATUS_BAR_HEIGHT + 5;
    char buffer[64];

    static int64_t last_time = 0;
    static uint8_t last_char = 0;

    uint8_t current_char = last_char;
    for (int y = 0; y < (display->height - STATUS_BAR_HEIGHT) / 10; y++) {
        for (int x = 0; x < display->width / (font_width + 1); x++) {
            if ((x > 0 || y > 0) && current_char == 0) break;

            sprintf(buffer, "%c", current_char++);
            sh1106_draw_string(display, x * (font_width + 1), offset_y + y * 10, FONT_SMALL, FONT_WHITE, buffer);
        }
    }

    if (esp_timer_get_time_ms() < last_time + 10000) return;
    last_time = esp_timer_get_time_ms();

    last_char = current_char;
}

void draw_check_box(SH1106Config *sh1106, int x, int y, int size, bool checked) {
    sh1106_draw_rectangle(sh1106, x, y, size, size);
    if (!checked) return;
    sh1106_draw_filled_rectangle(sh1106, x + 2, y + 2, max(0, size - 2 * 2), max(0, size - 2 * 2));
}

void content_main_menu_option(SH1106Config *sh1106, int y, int height, const char *text, bool highlighted) {
    if (highlighted) {
        sh1106_draw_filled_rectangle(sh1106, 0, y, sh1106->width, height);
    }
    sh1106_draw_string(sh1106, 5, y + (height - 8) / 2, FONT_SMALL,
                       highlighted ? FONT_BLACK : FONT_WHITE, text);
}

int content_draw_option(SH1106Config *sh1106, int x, int y, int padding, const char *text, bool highlighted) {
    int width = sh1106_draw_string(sh1106, x + padding, y + padding, FONT_SMALL,
                                   highlighted ? FONT_BLACK : FONT_WHITE, text);
    if (highlighted) {
        sh1106_draw_filled_rectangle(sh1106, x, y, width + 2 * padding - 1, 8 + 2 * padding - 1);
    }
    sh1106_draw_string(sh1106, x + padding, y + padding, FONT_SMALL,
                       highlighted ? FONT_BLACK : FONT_WHITE, text);

    return width + 2 * padding;
}

char *content_main_menu_get_option_text(MainMenuScreenOptions option_index) {
    switch (option_index) {
        case ScreenMenuOption_CruiseControl:
            return "Cruise control";
        case ScreenMenuOption_Sensors:
            return "Sensors";
        case ScreenMenuOption_Actions:
            return "Actions";
        case ScreenMenuOption_Settings:
            return "Settings";
        case ScreenMenuOption_GPS:
            return "GPS";
        case ScreenMenuOption_About:
            return "About";
        default:
            return "";
    }
}

void content_main_menu(const State *state, SH1106Config *display) {
    static int options_start_index = 0;
    const int selection_item_height = 12;
    const int options_total_height = display->height - STATUS_BAR_HEIGHT - 2;
    const int total_displayable_options = options_total_height / selection_item_height;
    char *buffer = NULL;

    // Move window so it fits the selected option
    if (state->display.menu_option_selection >= options_start_index + total_displayable_options) {
        // If selection is beyond <start index> + <total amount of displayable options>, increase the <start index>
        options_start_index = (int) state->display.menu_option_selection - total_displayable_options + 1;
    } else if (state->display.menu_option_selection < options_start_index) {
        // If selection is less than the <start index>, decrease the <start index>
        options_start_index = state->display.menu_option_selection;
    }

    // Iterate up to options size, in order to force text overflow at the bottom of the display
    for (int i = 0; i <= total_displayable_options; i++) {
        int y = STATUS_BAR_HEIGHT + 2 + i * selection_item_height;
        buffer = content_main_menu_get_option_text(options_start_index + i);
        content_main_menu_option(display, y, selection_item_height, buffer,
                                 state->display.menu_option_selection == options_start_index + i);
    }
}

static void draw_label_value(SH1106Config *display, int x_left, int x_right, int y, const char *label, const char *value) {
    sh1106_draw_string(display, x_left, y, FONT_SMALL, FONT_WHITE, label);
    int val_width = sh1106_get_string_width(FONT_SMALL, value);
    sh1106_draw_string(display, x_right - val_width, y, FONT_SMALL, FONT_WHITE, value);
}

void content_power_off_count_down(State *state, SH1106Config *display) {
    int offset_y = 0;
    char buffer[32];
    int margin = 2;
    int row_height = 8 + 2 * margin;

    snprintf(buffer, sizeof buffer, "Powering off in %d...", state->power_off_count_down_sec);
    sh1106_draw_filled_rectangle(display, 0, offset_y,
                                 display->width, row_height);
    sh1106_draw_string_centered_x(display, offset_y + margin,
                                  FONT_SMALL, FONT_BLACK, buffer);
}

void content_power_off_trip_summary(const State *state, SH1106Config *display) {
    char buffer[32];
    int row_height = 12;

    long total_sec = (long) (state->trip.total_time_ms / 1000);
    int hours = (int) (total_sec / 3600);
    int minutes = (int) ((total_sec % 3600) / 60);
    int seconds = (int) (total_sec % 60);
    double fuel_cost = state->car.fuel_used_liters * state->trip.fuel_price_per_liter;

    int x_left = 0;
    int x_right = display->width;
    int y = row_height + 3;

    snprintf(buffer, sizeof buffer, "%02d:%02d:%02d", hours, minutes, seconds);
    draw_label_value(display, x_left, x_right, y, "Time:", buffer);

    y += 12;
    snprintf(buffer, sizeof buffer, "%.2f km", state->trip.distance_km);
    draw_label_value(display, x_left, x_right, y, "Distance:", buffer);

    y += 12;
    snprintf(buffer, sizeof buffer, "%.2f L / R %.2f", state->car.fuel_used_liters, fuel_cost);
    draw_label_value(display, x_left, x_right, y, "Fuel:", buffer);

    y += 12;
    snprintf(buffer, sizeof buffer, "%.0f / %.0f km/h", state->trip.max_speed, state->trip.avg_speed);
    draw_label_value(display, x_left, x_right, y, "Max/Avg:", buffer);
}

void content_motion_sensors_data(const State *state, SH1106Config *display) {
    int offset_x = 0;
    int offset_y = STATUS_BAR_HEIGHT + 5;
    char buffer[20];

    offset_y += 10;
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, "x");
    offset_y += 10;
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, "y");
    offset_y += 10;
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, "z");
    offset_x += 9;
    offset_y = STATUS_BAR_HEIGHT + 5;

    sh1106_draw_string(display, offset_x + 1 * 5, offset_y, FONT_SMALL, FONT_WHITE, " Accel");
    offset_y += 10;
    sprintf(buffer, "%7.2f", state->motion.accel_x);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y += 10;
    sprintf(buffer, "%7.2f", state->motion.accel_y);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y += 10;
    sprintf(buffer, "%7.2f", state->motion.accel_z);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_x += 7 * 5 + 1;
    offset_y += 12;

    sprintf(buffer, "G: %6.2f", sqrt(
                state->motion.accel_x * state->motion.accel_x
                + state->motion.accel_y * state->motion.accel_y));
    sh1106_draw_string(display, 0, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    snprintf(buffer, sizeof buffer, " Temp: %5.1f%c", state->motion.temperature, SPECIAL_CHAR_DEGREES);
    sh1106_draw_string(display, 11 * 5, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y = STATUS_BAR_HEIGHT + 5;

    sh1106_draw_string(display, offset_x + 2 * 5, offset_y, FONT_SMALL, FONT_WHITE, " Gyro");
    offset_y += 10;
    sprintf(buffer, " %7.1f", state->motion.gyro_x);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y += 10;
    sprintf(buffer, " %7.1f", state->motion.gyro_y);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y += 10;
    sprintf(buffer, " %7.1f", state->motion.gyro_z);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_x += 7 * 5 + 1;
    offset_y = STATUS_BAR_HEIGHT + 5;

    if (!state->motion.has_compass) return;
    sh1106_draw_string(display, offset_x + 2 * 5, offset_y, FONT_SMALL, FONT_WHITE, " Comp");
    offset_y += 10;
    sprintf(buffer, " %7.0f", state->motion.compass_x);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y += 10;
    sprintf(buffer, " %7.0f", state->motion.compass_y);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y += 10;
    sprintf(buffer, " %7.0f", state->motion.compass_z);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
}

void draw_level_circle(SH1106Config *display, int center_x, int center_y, int radius, double x, double y, double factor) {
    if (radius <= 2) return;

    double max_offset = radius - 1;
    double px = x * factor * max_offset;
    double py = y * factor * max_offset;
    double mag = sqrt(px * px + py * py);
    if (mag > max_offset) {
        px = px / mag * max_offset;
        py = py / mag * max_offset;
    }

    sh1106_draw_pixel(display, center_x, center_y, FONT_WHITE);
    sh1106_draw_circle(display, center_x, center_y, radius, FONT_WHITE);

    sh1106_draw_circle(display,
                       center_x + (int) round(px),
                       center_y + (int) round(py),
                       2, FONT_WHITE);
}

void content_motion_sensors_data_graphical(const State *state, SH1106Config *display) {
    char buffer[20];
    int radius = 16;
    int margin = (int) round(display->width / 3.0 - 2.0 * radius);
    int offset_x = margin / 2 + radius;
    int offset_y = STATUS_BAR_HEIGHT + (display->height - STATUS_BAR_HEIGHT - 8) / 2;

    draw_level_circle(display, offset_x, offset_y, radius,
                      state->motion.accel_x, state->motion.accel_y, 1.0 / 0.15);
    double horizontal_g = sqrt(state->motion.accel_x * state->motion.accel_x
                               + state->motion.accel_y * state->motion.accel_y);
    int length = snprintf(buffer, sizeof buffer, "%3.1f", horizontal_g);
    sh1106_draw_string(display, offset_x - font_width * length / 2, display->height - 8,
                       FONT_SMALL, FONT_WHITE, buffer);

    offset_x += margin + 2 * radius;
    draw_level_circle(display, offset_x, offset_y, radius,
                      state->motion.gyro_z, state->motion.gyro_x, 1.0 / 7);
    double gyro_xz = sqrt(state->motion.gyro_x * state->motion.gyro_x
                          + state->motion.gyro_z * state->motion.gyro_z);
    length = snprintf(buffer, sizeof buffer, "%3.0f", gyro_xz);
    sh1106_draw_string(display, offset_x - font_width * length / 2, display->height - 8,
                       FONT_SMALL, FONT_WHITE, buffer);

    if (!state->motion.has_compass) return;
    offset_x += margin + 2 * radius;
    draw_level_circle(display, offset_x, offset_y, radius,
                      state->motion.compass_y, state->motion.compass_x, 1.0 / 10);
    double heading = atan2(state->motion.compass_y, state->motion.compass_x) * 180.0 / M_PI;
    int heading_deg = ((int) round(heading) % 360 + 360) % 360;
    length = snprintf(buffer, sizeof buffer, "%3d", heading_deg);
    sh1106_draw_string(display, offset_x - font_width * length / 2, display->height - 8,
                       FONT_SMALL, FONT_WHITE, buffer);
}

void content_sensors_input(const State *state, SH1106Config *display) {
    int offset_x = 2;
    int offset_y = STATUS_BAR_HEIGHT + 5;
    char buffer[64];

    snprintf(buffer, sizeof buffer, "Pedal: %3.0f %%", state->car.gas_pedal * 100);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 10;
    offset_x += 7 * (font_width + 1);
    snprintf(buffer, sizeof buffer, "%4.2f", state->car.gas_pedal_0_volts);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_x += 5 * (font_width + 1);
    snprintf(buffer, sizeof buffer, "%4.2f", state->car.gas_pedal_1_volts);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_x += 5 * (font_width + 1);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, "V");

    offset_x = 2;
    offset_y += 10;
    snprintf(buffer, sizeof buffer, "Buttons: %4d", state->buttons.button0);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_x += 14 * (font_width + 1);
    snprintf(buffer, sizeof buffer, "%4d", state->buttons.button1);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_x = 2;
    offset_y += 10;
    snprintf(buffer, sizeof buffer, "Steer: %+6.1f%c", state->car.steering_angle, SPECIAL_CHAR_DEGREES);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
}

void content_sensors_engine(const State *state, SH1106Config *display) {
    int offset_x = 2;
    int offset_y = STATUS_BAR_HEIGHT + 5;
    char buffer[64];

    snprintf(buffer, sizeof buffer, "Cool:%3.0f%cC  %4.1fV",
             state->car.coolant_temp, SPECIAL_CHAR_DEGREES, state->car.battery_voltage);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 10;
    snprintf(buffer, sizeof buffer, "Thr:%3u  Load:%3u",
             state->car.throttle_raw, state->car.engine_load_raw);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 10;
    snprintf(buffer, sizeof buffer, "Blower: %s", state->car.is_blower_on ? "ON" : "OFF");
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 10;
    snprintf(buffer, sizeof buffer, "AC:%-3s  Comp:%-3s",
             state->car.is_ac_on ? "ON" : "OFF",
             state->car.is_ac_compressor_on ? "ON" : "OFF");
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
}

void content_sensors_fuel(const State *state, SH1106Config *display) {
    int offset_x = 2;
    int offset_y = STATUS_BAR_HEIGHT + 5;
    char buffer[64];

    snprintf(buffer, sizeof buffer, "Tank:%2.0fL  Rng:%3.0fkm",
             state->car.fuel_level_liters, state->car.fuel_range_km);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 10;
    snprintf(buffer, sizeof buffer, "Fuel: %4.2f L/h", state->car.fuel_rate_lph);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 10;
    if (state->car.speed >= 5.0) {
        snprintf(buffer, sizeof buffer, "Cons: %4.1f L/100km", state->car.fuel_consumption_l100km);
    } else {
        snprintf(buffer, sizeof buffer, "Cons:  --.- L/100km");
    }
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 10;
    snprintf(buffer, sizeof buffer, "Avg:  %4.1f L/100km", state->car.fuel_avg_l100km);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 10;
    snprintf(buffer, sizeof buffer, "Used: %4.2f L", state->car.fuel_used_liters);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
}

char *content_actions_get_option_text(ActionsScreenOptions option_index) {
    switch (option_index) {
        case ScreenActionsOptions_LockDoors:
            return "Lock doors";
        case ScreenActionsOptions_BcmActions:
            return "Car actions";
        case ScreenActionsOptions_ReadDtcs:
            return "Read DTCs";
        case ScreenActionsOptions_ActivateDiagnostics:
            return "Initialize diagnostics";
        case ScreenActionsOptions_ActivateSim:
            return "Activate SIM";
        case ScreenActionsOptions_Reboot:
            return "Reboot";
        case ScreenActionsOptions_PidConfig:
            return "PID config";
        case ScreenActionsOptions_CalibrateMotion:
            return "Calibrate motion";
        case ScreenActionsOptions_CalibrateCompass:
            return "Calibrate compass";
        default:
            return "";
    }
}

void content_actions(const State *state, SH1106Config *display) {
    static int options_start_index = 0;
    const int selection_item_height = 12;
    const int options_total_height = display->height - STATUS_BAR_HEIGHT - 2;
    const int total_displayable_options = options_total_height / selection_item_height;
    char *buffer = NULL;

    // Move window so it fits the selected option
    if (state->display.actions_option_selection >= options_start_index + total_displayable_options) {
        // If selection is beyond <start index> + <total amount of displayable options>, increase the <start index>
        options_start_index = (int) state->display.actions_option_selection - total_displayable_options + 1;
    } else if (state->display.actions_option_selection < options_start_index) {
        // If selection is less than the <start index>, decrease the <start index>
        options_start_index = state->display.actions_option_selection;
    }

    // Iterate up to options size, in order to force text overflow at the bottom of the display
    for (int i = 0; i <= total_displayable_options; i++) {
        int y = STATUS_BAR_HEIGHT + 2 + i * selection_item_height;
        buffer = content_actions_get_option_text(options_start_index + i);
        content_main_menu_option(display, y, selection_item_height, buffer,
                                 state->display.actions_option_selection == options_start_index + i);
    }
}

void content_location_data(const State *state, SH1106Config *display) {
    int offset_x = 1;
    int offset_y;
    char buffer[64];

    // Display GSM state
    offset_y = display->height - 10;
    if (state->gsm.time.year > 2000) {
        snprintf(buffer, sizeof buffer, "%2d:%02d:%02d",
                 state->gsm.time.hours,
                 state->gsm.time.minutes,
                 state->gsm.time.seconds
        );
        sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    }

    offset_x += 9 * (font_width + 1);
    if (state->gsm.time.year > 2000) {
        snprintf(buffer, sizeof buffer, "%2d-%02d",
                 state->gsm.time.day,
                 state->gsm.time.month
        );
        sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    }

    offset_x = display->width - 6 * (font_width + 1);
    if (state->gsm.sim_status != SIM_UNKNOWN) {
        sprintf(buffer, "%c SIM",
                state->gsm.sim_status == SIM_PRESENT ? SPECIAL_CHAR_TICK_MARK : SPECIAL_CHAR_CROSS_MARK);
        sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    }

    offset_x = 1;
    offset_y = STATUS_BAR_HEIGHT + 5;

    if (!state->a9g.gps_logging_started) {
        if (state->a9g.gps_logging_enabled) {
            sprintf(buffer, "Waiting for GPS logs...");
        } else if (state->a9g.agps_enabled) {
            sprintf(buffer, "Enabling GPS logging...");
        } else if (state->a9g.pnp_activated) {
            sprintf(buffer, "Enabling GPS...");
        } else if (state->a9g.pnp_parameters_set) {
            sprintf(buffer, "Activating PNP...");
        } else if (state->a9g.network_attached) {
            sprintf(buffer, "Setting PNP parameters...");
        } else if (state->a9g.initialized) {
            sprintf(buffer, "Attaching to network...");
        } else {
            sprintf(buffer, "GPS module booting...");
        }
        sh1106_draw_string(display, 1, offset_y + 5, FONT_SMALL, FONT_WHITE, buffer);
        return;
    }

    snprintf(buffer, sizeof buffer, "%2d:%02d:%02d",
             state->location.time.hours,
             state->location.time.minutes,
             state->location.time.seconds
    );
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    snprintf(buffer, sizeof buffer, "%2d-%02d-%04d",
             state->location.time.day,
             state->location.time.month,
             state->location.time.year
    );
    sh1106_draw_string(display, display->width / 2, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y += 10;

    snprintf(buffer, sizeof buffer, "%.5lf", state->location.latitude);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    snprintf(buffer, sizeof buffer, "%.5lf", state->location.longitude);
    sh1106_draw_string(display, display->width / 2, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 10;
    snprintf(buffer, sizeof buffer, "Q:%d S:%d E:%d A:%.0lf",
             state->location.quality,
             state->location.satellites,
             state->location.is_effective_positioning,
             state->location.altitude);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 10;
    snprintf(buffer, sizeof buffer, "%6.2lf km/h", state->location.ground_speed);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    snprintf(buffer, sizeof buffer, "%3.0lf%c", state->location.ground_heading, SPECIAL_CHAR_DEGREES);
    sh1106_draw_string(display, display->width - 7 * (font_width + 1), offset_y, FONT_SMALL, FONT_WHITE, buffer);
}

void content_activate_diagnostics(const State *state, SH1106Config *display) {
    int offset_y = STATUS_BAR_HEIGHT + 5;

    offset_y += 10;
    switch (state->diagnostics.status) {
        case DiagnosticsStep_IgnitionOff:
            if (state->car.speed > 0) {
                sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Park the car.");
            } else if (state->car.is_braking) {
                sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Release the brakes.");
            } else {
                sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Turn ignition off.");
            }
            return;
        case DiagnosticsStep_IgnitionOffWait5Sec:
            sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Just a moment...");
            return;
        case DiagnosticsStep_IgnitionOn:
            sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Turn ignition on.");
            offset_y += 15;
            sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Do NOT start the car!");
            return;
        case DiagnosticsStep_ReleasePedal:
            sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Done.");
            return;
        default:
            break;
    }
    offset_y -= 10;

    double total_time = (double) (state->diagnostics.process_estimated_end_time -
                                  state->diagnostics.process_start_time);
    double current_time = (double) (esp_timer_get_time_ms() - state->diagnostics.process_start_time);
    double progress = min(1.0, max(0, current_time / total_time));

    sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Running procedure...");
    offset_y += 15;

    // Animate progress
    // Draw the container
    int virtual_pedal_container_x = 20;
    int virtual_pedal_container_width = display->width - virtual_pedal_container_x * 2;
    sh1106_draw_horizontal_line(display, virtual_pedal_container_x, offset_y, virtual_pedal_container_width);
    sh1106_draw_horizontal_line(display, virtual_pedal_container_x, offset_y + 5, virtual_pedal_container_width);
    sh1106_draw_vertical_line(display, virtual_pedal_container_x - 1, offset_y + 1, 4);
    sh1106_draw_vertical_line(display, virtual_pedal_container_x + virtual_pedal_container_width, offset_y + 1, 4);

    // Draw the value
    int virtual_pedal_value_width = (int) (progress * (virtual_pedal_container_width - 2));
    int virtual_pedal_value_x = virtual_pedal_container_x + 1;
    sh1106_draw_filled_rectangle(display, virtual_pedal_value_x, offset_y + 2, virtual_pedal_value_width, 2);

    offset_y += 15;


    offset_y += 13;
    sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Do NOT start the car!");
}

void content_about(const State *state, SH1106Config *display) {
    int offset_x = 0;
    int offset_y = STATUS_BAR_HEIGHT + 4;
    char buffer[64];

    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, "By: Samuel-Anton Jansen");

    offset_y += 10;
    char runtime[32];
    format_time(esp_timer_get_time_ms(), runtime);
    sprintf(buffer, "Runtime: %s", runtime);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 10;
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, "SD card file:");
    offset_y += 9;

    if (strlen(state->storage.filename) < display->width / FONT_SMALL) {
        sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, state->storage.filename);
    } else {
        int max_string_length = min((int) sizeof(buffer) - 1, display->width / FONT_SMALL + 1);

        strncpy(buffer, state->storage.filename, max_string_length);
        buffer[max_string_length] = '\0';
        sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

        offset_y += 9;
        if ((int) strlen(state->storage.filename) > max_string_length) {
            strncpy(buffer, state->storage.filename + max_string_length, sizeof(buffer) - 1);
            buffer[sizeof(buffer) - 1] = '\0';
            sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
        }
    }

    offset_y += 10;
    sprintf(buffer, "Session ID: %lu", state->logging_session_id);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

}

void content_about_errors(const State *state, SH1106Config *display) {
    const ErrorLogState *log = &state->error_log;
    char buffer[32];

    if (log->count == 0) {
        sh1106_draw_string_centered_x(display, STATUS_BAR_HEIGHT + 4, FONT_SMALL, FONT_WHITE, "Errors (0)");
        sh1106_draw_string_centered_x(display, 30, FONT_SMALL, FONT_WHITE, "No errors logged");
        return;
    }

    uint8_t idx = log->scroll_index;
    if (idx >= log->count) {
        idx = log->count - 1;
    }

    uint8_t ring_idx = (log->head + ERROR_LOG_MAX_ENTRIES - 1 - idx) % ERROR_LOG_MAX_ENTRIES;
    const ErrorLogEntry *entry = &log->entries[ring_idx];

    uint32_t mins = entry->timestamp_sec / 60;
    uint32_t secs = entry->timestamp_sec % 60;
    if (entry->count > 1) {
        snprintf(buffer, sizeof(buffer), "%u/%u %02lu:%02lu x%u",
                 idx + 1, log->count, (unsigned long) mins, (unsigned long) secs, entry->count);
    } else {
        snprintf(buffer, sizeof(buffer), "%u/%u %02lu:%02lu",
                 idx + 1, log->count, (unsigned long) mins, (unsigned long) secs);
    }
    sh1106_draw_string(display, 0, STATUS_BAR_HEIGHT + 2, FONT_SMALL, FONT_WHITE, buffer);

    const int chars_per_line = 21;
    char line[22];
    strncpy(line, entry->text, chars_per_line);
    line[chars_per_line] = '\0';
    sh1106_draw_string(display, 0, 23, FONT_SMALL, FONT_WHITE, line);

    size_t len = strlen(entry->text);
    if (len > chars_per_line) {
        strncpy(line, entry->text + chars_per_line, chars_per_line);
        line[chars_per_line] = '\0';
        sh1106_draw_string(display, 0, 33, FONT_SMALL, FONT_WHITE, line);
    }

    sh1106_draw_string_centered_x(display, 54, FONT_SMALL, FONT_WHITE, "OK:clear");
}

void content_about_car(const State *state, SH1106Config *display) {
    int offset_x = 0;
    int offset_y = STATUS_BAR_HEIGHT + 5;
    char buffer[64];

    sprintf(buffer, "%c Brake", state->car.is_braking ? SPECIAL_CHAR_CIRCLE_CLOSED : SPECIAL_CHAR_CIRCLE_OPEN);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y += 9;
    sprintf(buffer, "%c Ignition", state->car.is_ignition_on ? SPECIAL_CHAR_CIRCLE_CLOSED : SPECIAL_CHAR_CIRCLE_OPEN);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y += 9;
    sprintf(buffer, "%c Blower", state->car.is_blower_on ? SPECIAL_CHAR_CIRCLE_CLOSED : SPECIAL_CHAR_CIRCLE_OPEN);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y += 9;
    sprintf(buffer, "%c Driver door locked",
            state->car.is_drivers_door_locked ? SPECIAL_CHAR_CIRCLE_CLOSED : SPECIAL_CHAR_CIRCLE_OPEN);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_y += 9;
    sprintf(buffer, "%c Other doors locked",
            state->car.is_other_doors_locked ? SPECIAL_CHAR_CIRCLE_CLOSED : SPECIAL_CHAR_CIRCLE_OPEN);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    //    offset_y += 9;
    //    sprintf(buffer, "[%c] Parking brake", state->car.is_parking_brake_on ? 'Y' : ' ');
    //    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_x = display->width / 2;
    offset_y = STATUS_BAR_HEIGHT + 5;
    sprintf(buffer, "%c Locked", state->car.is_locked ? SPECIAL_CHAR_CIRCLE_CLOSED : SPECIAL_CHAR_CIRCLE_OPEN);
    sh1106_draw_string(display, offset_x, offset_y, FONT_SMALL, FONT_WHITE, buffer);
}

void content_boot_screen(const State *state, SH1106Config *display) {
    int offset_y = STATUS_BAR_HEIGHT + 5;
    char buffer[32];

    offset_y = STATUS_BAR_HEIGHT + (display->height - STATUS_BAR_HEIGHT - 8) / 2 - 10;
    sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Booting...");
    offset_y += 11;
    snprintf(buffer, sizeof buffer, "%s", APP_BUILD_VERSION);
    sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 20;

    // Animate progress
    if (state->boot.max_progress == 0) return;
    double progress = (double) state->boot.progress / state->boot.max_progress;

    // Draw the container
    int virtual_pedal_container_x = 20;
    int virtual_pedal_container_height = 5;
    int virtual_pedal_container_width = display->width - virtual_pedal_container_x * 2;
    sh1106_draw_horizontal_line(display, virtual_pedal_container_x, offset_y, virtual_pedal_container_width);
    sh1106_draw_horizontal_line(display, virtual_pedal_container_x, offset_y + virtual_pedal_container_height - 1,
                                virtual_pedal_container_width);
    sh1106_draw_vertical_line(display, virtual_pedal_container_x - 1, offset_y + 1, virtual_pedal_container_height - 2);
    sh1106_draw_vertical_line(display, virtual_pedal_container_x + virtual_pedal_container_width, offset_y + 1,
                              virtual_pedal_container_height - 2);

    // Draw the value
    int virtual_pedal_value_width = (int) (progress * (virtual_pedal_container_width - 2));
    int virtual_pedal_value_x = virtual_pedal_container_x + 1;
    sh1106_draw_filled_rectangle(display, virtual_pedal_value_x, offset_y + 2, virtual_pedal_value_width,
                                 virtual_pedal_container_height - 4);
}

void content_pid_config(const State *state, SH1106Config *display) {
    const int selection_item_height = 12;
    char buffer[32];

    snprintf(buffer, sizeof buffer, "P: %.4f", state->speed_control.cruise_control.pidKp);
    int y = STATUS_BAR_HEIGHT + 2 + 0 * selection_item_height;
    content_main_menu_option(display, y, selection_item_height, buffer,
                             state->display.pid_config.selected_type == PidConfigScreenOptionsType_P);

    snprintf(buffer, sizeof buffer, "I: %.7f", state->speed_control.cruise_control.pidKi);
    y = STATUS_BAR_HEIGHT + 2 + 1 * selection_item_height;
    content_main_menu_option(display, y, selection_item_height, buffer,
                             state->display.pid_config.selected_type == PidConfigScreenOptionsType_I);

    snprintf(buffer, sizeof buffer, "D: %.1f", state->speed_control.cruise_control.pidKd);
    y = STATUS_BAR_HEIGHT + 2 + 2 * selection_item_height;
    content_main_menu_option(display, y, selection_item_height, buffer,
                             state->display.pid_config.selected_type == PidConfigScreenOptionsType_D);

    switch (state->speed_control.cruise_control.speed_limiter_type) {
        case CruiseControlSpeedLimiterType_Proportional:
            snprintf(buffer, sizeof buffer, "Limiter: Proportional");
            break;
        case CruiseControlSpeedLimiterType_Amplified:
            snprintf(buffer, sizeof buffer, "Limiter: Amplified");
            break;
        case CruiseControlSpeedLimiterType_None:
            snprintf(buffer, sizeof buffer, "Limiter: Disabled");
            break;
        case CruiseControlSpeedLimiterType_MAX_VALUE:
            break;
    }
    y = STATUS_BAR_HEIGHT + 2 + 3 * selection_item_height;
    content_main_menu_option(display, y, selection_item_height, buffer,
                             state->display.pid_config.selected_type == PidConfigScreenOptionsType_SpeedLimiter);
}

void content_pid_config_edit(const State *state, SH1106Config *display) {
    int offset_y = STATUS_BAR_HEIGHT + 5;
    int offset_x, width, padding = 4;
    int print_precision;
    void (*draw_rectangle)(SH1106Config *, int, int, int, int);
    char buffer[32];

    char type = 'P';
    double value = state->speed_control.cruise_control.pidKp;
    print_precision = 4;
    if (state->display.pid_config.selected_type == PidConfigScreenOptionsType_I) {
        type = 'I';
        value = state->speed_control.cruise_control.pidKi;
        print_precision = 7;
    }
    if (state->display.pid_config.selected_type == PidConfigScreenOptionsType_D) {
        type = 'D';
        value = state->speed_control.cruise_control.pidKd;
        print_precision = 1;
    }

    sh1106_draw_char(display, 5, offset_y, FONT_SMALL, FONT_WHITE, type);
    snprintf(buffer, sizeof buffer, "%.*f", print_precision, value);
    sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 12 + padding;
    print_precision = 0;
    if (state->display.pid_config.factor < 0) {
        print_precision = -1 * state->display.pid_config.factor;
    }
    snprintf(buffer, sizeof buffer, "%.*f", print_precision, pow(10, state->display.pid_config.factor));
    width = sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_x = (display->width - width) / 2;
    draw_rectangle = state->display.pid_config.edit_selection == PidConfigScreenOptionsEditField_Factor ? &sh1106_draw_filled_rectangle : &sh1106_draw_rectangle;
    draw_rectangle(display, offset_x - padding - 1, offset_y - padding, width + 2 * padding - 1, 8 + 2 * padding - 1);
    if (draw_rectangle == &sh1106_draw_filled_rectangle) {
        sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_BLACK, buffer);
    }

    offset_y += 15 + padding;
    width = sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Apply +/-");
    offset_x = (display->width - width) / 2;
    draw_rectangle = state->display.pid_config.edit_selection == PidConfigScreenOptionsEditField_Apply ? &sh1106_draw_filled_rectangle : &sh1106_draw_rectangle;
    draw_rectangle(display, offset_x - padding - 1, offset_y - padding, width + 2 * padding - 1, 8 + 2 * padding - 1);
    if (draw_rectangle == &sh1106_draw_filled_rectangle) {
        sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_BLACK, "Apply +/-");
    }
}

void content_settings(const State *state, SH1106Config *display) {
    const int selection_item_height = 12;
    char buffer[32];

    snprintf(buffer, sizeof buffer, "Fuel: %.2f R/L", state->trip.fuel_price_per_liter);
    int y = STATUS_BAR_HEIGHT + 2;
    content_main_menu_option(display, y, selection_item_height, buffer,
                             state->display.settings.selected_option == SettingsScreenOption_FuelCost);

    y += selection_item_height;
    content_main_menu_option(display, y, selection_item_height, "PID config",
                             state->display.settings.selected_option == SettingsScreenOption_PidConfig);
}

void content_settings_edit(const State *state, SH1106Config *display) {
    int offset_y = STATUS_BAR_HEIGHT + 5;
    int offset_x, width, padding = 4;
    int print_precision;
    void (*draw_rectangle)(SH1106Config *, int, int, int, int);
    char buffer[32];

    snprintf(buffer, sizeof buffer, "Fuel: %.2f R/L", state->trip.fuel_price_per_liter);
    sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, buffer);

    offset_y += 12 + padding;
    print_precision = state->display.settings.factor < 0 ? -state->display.settings.factor : 0;
    snprintf(buffer, sizeof buffer, "%.*f", print_precision, pow(10, state->display.settings.factor));
    width = sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, buffer);
    offset_x = (display->width - width) / 2;
    draw_rectangle = state->display.settings.edit_selection == SettingsScreenOptionsEditField_Factor ? &sh1106_draw_filled_rectangle : &sh1106_draw_rectangle;
    draw_rectangle(display, offset_x - padding - 1, offset_y - padding, width + 2 * padding - 1, 8 + 2 * padding - 1);
    if (draw_rectangle == &sh1106_draw_filled_rectangle) {
        sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_BLACK, buffer);
    }

    offset_y += 15 + padding;
    width = sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Apply +/-");
    offset_x = (display->width - width) / 2;
    draw_rectangle = state->display.settings.edit_selection == SettingsScreenOptionsEditField_Apply ? &sh1106_draw_filled_rectangle : &sh1106_draw_rectangle;
    draw_rectangle(display, offset_x - padding - 1, offset_y - padding, width + 2 * padding - 1, 8 + 2 * padding - 1);
    if (draw_rectangle == &sh1106_draw_filled_rectangle) {
        sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_BLACK, "Apply +/-");
    }
}

void draw_progress_bar(SH1106Config *display, int offset_y, double progress) {
    int bar_x = 20;
    int bar_width = display->width - bar_x * 2;
    sh1106_draw_horizontal_line(display, bar_x, offset_y, bar_width);
    sh1106_draw_horizontal_line(display, bar_x, offset_y + 5, bar_width);
    sh1106_draw_vertical_line(display, bar_x - 1, offset_y + 1, 4);
    sh1106_draw_vertical_line(display, bar_x + bar_width, offset_y + 1, 4);

    int fill_width = (int) (min(1.0, max(0.0, progress)) * (bar_width - 2));
    sh1106_draw_filled_rectangle(display, bar_x + 1, offset_y + 2, fill_width, 2);
}

void draw_motion_calibration_values(const State *state, SH1106Config *display) {
    char buffer[32];

    snprintf(buffer, sizeof buffer, "R:%+.2f %+.2f %+.2f",
             state->motion.raw_accel.x,
             state->motion.raw_accel.y,
             state->motion.raw_accel.z);
    sh1106_draw_string_centered_x(display, 41, FONT_SMALL, FONT_WHITE, buffer);

    snprintf(buffer, sizeof buffer, "C:%+.2f %+.2f %+.2f",
             state->motion.accel_x,
             state->motion.accel_y,
             state->motion.accel_z);
    sh1106_draw_string_centered_x(display, 52, FONT_SMALL, FONT_WHITE, buffer);
}

void content_motion_calibration(const State *state, SH1106Config *display) {
    int offset_y = STATUS_BAR_HEIGHT + 5;

    if (!state->motion.connected) {
        sh1106_draw_string_centered_x(display, offset_y + 8, FONT_SMALL, FONT_WHITE, "Sensor disconnected");
        return;
    }

    const MotionCalibrationState *cal = &state->motion.calibration;

    if (cal->status == MotionCalibrationStep_WaitStationary) {
        sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Stop on level road.");
        draw_motion_calibration_values(state, display);
        return;
    }

    if (cal->status == MotionCalibrationStep_WaitMovement) {
        sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Level set.");
        sh1106_draw_string_centered_x(display, offset_y + 11, FONT_SMALL, FONT_WHITE, "Drive straight...");
        draw_motion_calibration_values(state, display);
        return;
    }

    if (cal->status == MotionCalibrationStep_Done) {
        sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Calibration saved!");
        draw_motion_calibration_values(state, display);
        return;
    }

    double progress = 0.0;
    if (cal->step_duration_ms > 0) {
        progress = (double) (esp_timer_get_time_ms() - cal->step_start_time) / (double) cal->step_duration_ms;
    }

    const char *label = "Calibrating level...";
    if (cal->status == MotionCalibrationStep_SamplingForward) {
        label = cal->is_in_reverse ? "Reading reverse..." : "Reading forward...";
    }

    sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, label);
    draw_progress_bar(display, offset_y + 12, progress);
    draw_motion_calibration_values(state, display);
}

void content_compass_calibration(const State *state, SH1106Config *display) {
    int offset_y = STATUS_BAR_HEIGHT + 5;

    if (!state->motion.connected || !state->motion.has_compass) {
        sh1106_draw_string_centered_x(display, offset_y + 8, FONT_SMALL, FONT_WHITE, "No compass sensor");
        return;
    }

    char buffer[32];
    sh1106_draw_string_centered_x(display, offset_y, FONT_SMALL, FONT_WHITE, "Turn car 360 deg");
    sh1106_draw_string_centered_x(display, offset_y + 11, FONT_SMALL, FONT_WHITE, "OK:save  BACK:cancel");

    snprintf(buffer, sizeof buffer, "O:%+.0f %+.0f %+.0f",
             state->motion.compass_offset.x,
             state->motion.compass_offset.y,
             state->motion.compass_offset.z);
    sh1106_draw_string_centered_x(display, 41, FONT_SMALL, FONT_WHITE, buffer);

    snprintf(buffer, sizeof buffer, "C:%+.0f %+.0f %+.0f",
             state->motion.compass_x,
             state->motion.compass_y,
             state->motion.compass_z);
    sh1106_draw_string_centered_x(display, 52, FONT_SMALL, FONT_WHITE, buffer);
}

static char *content_bcm_actions_get_option_text(BcmActionsScreenOptions option_index) {
    switch (option_index) {
        case ScreenBcmActionsOptions_LockAllDoors:
            return "Lock all doors";
        case ScreenBcmActionsOptions_LockOtherDoors:
            return "Lock other doors";
        case ScreenBcmActionsOptions_OpenBoot:
            return "Open boot";
        case ScreenBcmActionsOptions_RearHeater:
            return "Rear heater (5s)";
        case ScreenBcmActionsOptions_Beep1:
            return "Beep 1 (5s)";
        case ScreenBcmActionsOptions_TripleBeep:
            return "Triple beep (5s)";
        case ScreenBcmActionsOptions_Beep2:
            return "Beep 2 (5s)";
        case ScreenBcmActionsOptions_RightBlinker:
            return "Right blinker (5s)";
        case ScreenBcmActionsOptions_Daylights:
            return "Daylights (5s)";
        case ScreenBcmActionsOptions_Headlights:
            return "Headlights (5s)";
        case ScreenBcmActionsOptions_RearFog:
            return "Rear fog (5s)";
        case ScreenBcmActionsOptions_FrontWipers:
            return "Front wipers (5s)";
        case ScreenBcmActionsOptions_RearWiper:
            return "Rear wiper (5s)";
        case ScreenBcmActionsOptions_KeyLight:
            return "Key light (5s)";
        case ScreenBcmActionsOptions_DoorLight:
            return "Door light (5s)";
        default:
            return "";
    }
}

void content_bcm_actions(const State *state, SH1106Config *display) {
    static int options_start_index = 0;
    const int selection_item_height = 12;
    const int options_total_height = display->height - STATUS_BAR_HEIGHT - 2;
    const int total_displayable_options = options_total_height / selection_item_height;

    if ((int) state->display.bcm_actions_option_selection >= options_start_index + total_displayable_options) {
        options_start_index = (int) state->display.bcm_actions_option_selection - total_displayable_options + 1;
    } else if ((int) state->display.bcm_actions_option_selection < options_start_index) {
        options_start_index = (int) state->display.bcm_actions_option_selection;
    }

    for (int i = 0; i <= total_displayable_options; i++) {
        int y = STATUS_BAR_HEIGHT + 2 + i * selection_item_height;
        char *label = content_bcm_actions_get_option_text(options_start_index + i);
        content_main_menu_option(display, y, selection_item_height, label,
                                 (int) state->display.bcm_actions_option_selection == options_start_index + i);
    }
}

void content_dtc_read(const State *state, SH1106Config *display) {
    const DtcReadState *dtc = &state->dtc_read;
    char buffer[32];

    if (dtc->step == DtcReadStep_BcmWaitReady
        || dtc->step == DtcReadStep_BcmSession
        || dtc->step == DtcReadStep_BcmRead17
        || dtc->step == DtcReadStep_BcmRead17Alt) {
        sh1106_draw_string_centered_x(display, 26, FONT_SMALL, FONT_WHITE, "Reading BCM...");
        sh1106_draw_string_centered_x(display, 52, FONT_SMALL, FONT_WHITE, "BACK:cancel");
        return;
    }

    if (dtc->step == DtcReadStep_Failed) {
        sh1106_draw_string_centered_x(display, 26, FONT_SMALL, FONT_WHITE, "CAN filter failed");
        sh1106_draw_string_centered_x(display, 52, FONT_SMALL, FONT_WHITE, "OK:retry");
        return;
    }

    if (dtc->bcm_responded) {
        snprintf(buffer, sizeof buffer, "BCM DTCs: %u", dtc->bcm_count);
    } else {
        snprintf(buffer, sizeof buffer, "BCM: no reply");
    }
    sh1106_draw_string_centered_x(display, STATUS_BAR_HEIGHT + 5, FONT_SMALL, FONT_WHITE, buffer);

    if (dtc->entry_count == 0) {
        sh1106_draw_string_centered_x(display, 30, FONT_SMALL, FONT_WHITE, "No error codes");
    } else {
        for (int i = 0; i < 2; i++) {
            int idx = dtc->scroll_index + i;
            if (idx >= dtc->entry_count) break;
            snprintf(buffer, sizeof buffer, "%d/%u %s", idx + 1, dtc->entry_count, dtc->entries[idx].label);
            sh1106_draw_string(display, 2, 26 + i * 12, FONT_SMALL, FONT_WHITE, buffer);
        }
    }

    sh1106_draw_string_centered_x(display, 52, FONT_SMALL, FONT_WHITE, "OK:retry");
}
