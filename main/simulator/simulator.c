//
// Interactive SDL2 offline simulator for the carcomputer firmware.
//

#if __has_include(<SDL.h>)
#include <SDL.h>
#else
#include <SDL2/SDL.h>
#endif

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include "../config.h"
#include "../state.h"
#include "../utils.h"
#include "../math.h"
#include "../control/control.h"
#include "../control/buttons.h"
#include "../peripherals/buttons.h"
#include "../peripherals/canbus/can_definitions.h"
#include "../peripherals/display/display.h"
#include "../peripherals/display/sh1106.h"
#include "../peripherals/display/font.h"
#include "../peripherals/mpu9250.h"
#include "../test/mocks/carcomputer/peripherals/display/sh1106_i2c.h"
#include "../test/mocks/carcomputer/peripherals/gas_pedal.h"
#include "../test/mocks/idf/esp_timer.h"
#include "../test/utils/common.h"

#define OLED_SCALE 6
#define OLED_PADDING 16
#define OLED_PIXEL_W (DISPLAY_WIDTH * OLED_SCALE)
#define OLED_PIXEL_H (DISPLAY_HEIGHT * OLED_SCALE)
#define HUD_HEIGHT 132
#define WINDOW_W (OLED_PIXEL_W + OLED_PADDING * 2)
#define WINDOW_H (OLED_PIXEL_H + OLED_PADDING * 2 + HUD_HEIGHT)

#define SIM_STEP_MS 10
#define CAR_MASS_KG 1150.0
#define ENGINE_FORCE_MAX_N 5200.0
#define BRAKE_DECEL_MS2 7.5
#define PARKING_BRAKE_DECEL_MS2 4.5
#define ENGINE_BRAKE_DECEL_MS2 0.35
#define MAX_SPEED_KMH 200.0
#define IDLE_RPM 820.0
#define MAX_RPM 6500.0

typedef enum {
    GearMode_Auto = 0,
    GearMode_Manual,
} GearMode;

typedef struct {
    bool held;
    int64_t press_time_ms;
    bool long_fired;
    Button short_btn;
    Button long_btn;
} HeldButton;

typedef enum {
    BTN_IDX_INCREASE = 0,
    BTN_IDX_DECREASE,
    BTN_IDX_CONFIRM,
    BTN_IDX_CANCEL,
    BTN_IDX_COUNT,
} ButtonIndex;

typedef struct {
    bool gas_held;
    bool brake_held;
    bool steer_left_held;
    bool steer_right_held;

    double dynamic_pedal;
    double pinned_pedal;

    GearMode gear_mode;
    CarGearPosition current_gear;

    double odometer_km;
    double heading_rad;
    int64_t reboot_started_ms;

    HeldButton buttons[BTN_IDX_COUNT];
} SimContext;

static double clamp_d(double v, double lo, double hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static double gear_ratio_for(CarGearPosition gear) {
    switch (gear) {
        case Gear1: return CAR_GEAR_1_RATIO;
        case Gear2: return CAR_GEAR_2_RATIO;
        case Gear3: return CAR_GEAR_3_RATIO;
        case Gear4: return CAR_GEAR_4_RATIO;
        case Gear5: return CAR_GEAR_5_RATIO;
        default: return 0.0;
    }
}

static const char *gear_label(CarGearPosition gear) {
    switch (gear) {
        case GearReverse: return "R";
        case GearNeutral: return "N";
        case Gear1: return "1";
        case Gear2: return "2";
        case Gear3: return "3";
        case Gear4: return "4";
        case Gear5: return "5";
        default: return "?";
    }
}

static CarGearPosition auto_select_gear(double speed_kmh, CarGearPosition current) {
    if (current == GearReverse) return Gear1;
    if (speed_kmh < 18.0) return Gear1;
    if (speed_kmh < 38.0) return (current == Gear1 && speed_kmh < 22.0) ? Gear1 : Gear2;
    if (speed_kmh < 62.0) return (current == Gear2 && speed_kmh < 42.0) ? Gear2 : Gear3;
    if (speed_kmh < 92.0) return (current == Gear3 && speed_kmh < 68.0) ? Gear3 : Gear4;
    return (current == Gear4 && speed_kmh < 98.0) ? Gear4 : Gear5;
}

static void sim_init_state(State *state, SimContext *sim) {
    memset(state, 0, sizeof(*state));
    memset(sim, 0, sizeof(*sim));

    state->boot.is_booting = false;
    state->boot.is_rebooting = false;
    state->power_off_count_down_sec = -1;
    state->device_name = "Simulator";

    state->speed_control.cruise_control.pidKp = CRUISE_CONTROL_PID_Kp;
    state->speed_control.cruise_control.pidKi = CRUISE_CONTROL_PID_Ki;
    state->speed_control.cruise_control.pidKd = CRUISE_CONTROL_PID_Kd;
    state->trip.fuel_price_per_liter = TRIP_DEFAULT_FUEL_PRICE_PER_LITER;

    state->car.is_connected = true;
    state->car.is_controller_connected = true;
    state->car.is_ignition_on = true;
    state->car.is_locked = true;
    state->car.is_seatbelt_on = true;
    state->car.gas_pedal_connected = true;
    state->car.gas_pedal_0_min_value_volts = CAR_GAS_PEDAL0_MIN_VOLTS;
    state->car.gas_pedal_1_min_value_volts = CAR_GAS_PEDAL1_MIN_VOLTS;
    state->car.gas_pedal_0_max_value_volts = CAR_GAS_PEDAL0_MAX_VOLTS;
    state->car.gas_pedal_1_max_value_volts = CAR_GAS_PEDAL1_MAX_VOLTS;
    state->car.coolant_temp = 88.0;
    state->car.battery_voltage = 14.2;
    state->car.fuel_level_liters = 36.0;
    state->car.fuel_avg_l100km = 6.2;
    state->car.fuel_range_km = 580.0;
    state->car.odometer_start = 123450;
    state->car.odometer = 123450;
    state->car.speed = 0.0;
    state->car.estimated_gear = Gear1;

    state->storage.is_connected = true;
    snprintf(state->storage.filename, sizeof(state->storage.filename), "sim_log.csv");

    state->a9g.initialized = true;
    state->location.is_gps_on = true;
    state->location.quality = 1;
    state->location.satellites = 8;
    state->location.is_effective_positioning = true;
    state->location.latitude = 52.3676;
    state->location.longitude = 4.9041;
    state->location.altitude = 12.0;
    state->location.time.timezone = 2;
    state->location.time.year = 2026;
    state->location.time.month = 12;
    state->location.time.day = 17;
    state->location.time.hours = 12;
    state->location.time.minutes = 0;

    state->motion.connected = true;
    state->motion.has_compass = true;
    state->motion.temperature = 21.5;
    state->motion.bias = (Vector3) {0.0, 0.0, -1.0};
    state->motion.forward = (Vector3) {0.0, 1.0, 0.0};
    mpu9250_init(state);

    state->display.current_screen = Screen_Speed;

    sim->gear_mode = GearMode_Auto;
    sim->current_gear = Gear1;
    sim->odometer_km = (double) state->car.odometer;
    sim->reboot_started_ms = -1;

    sim->buttons[BTN_IDX_INCREASE] = (HeldButton) {
        .short_btn = BUTTON_INCREASE, .long_btn = BUTTON_VOLUME_UP_LONG_PRESS
    };
    sim->buttons[BTN_IDX_DECREASE] = (HeldButton) {
        .short_btn = BUTTON_DECREASE, .long_btn = BUTTON_VOLUME_DOWN_LONG_PRESS
    };
    sim->buttons[BTN_IDX_CONFIRM] = (HeldButton) {
        .short_btn = BUTTON_CONFIRM, .long_btn = BUTTON_UP_LONG_PRESS
    };
    sim->buttons[BTN_IDX_CANCEL] = (HeldButton) {
        .short_btn = BUTTON_CANCEL, .long_btn = BUTTON_SOURCE_LONG_PRESS
    };
}

static void button_press(State *state, HeldButton *btn) {
    if (btn->held) return;
    btn->held = true;
    btn->press_time_ms = esp_timer_get_time_ms();
    btn->long_fired = false;
    control_buttons_handle(state, btn->short_btn);
}

static void button_release(HeldButton *btn) {
    btn->held = false;
    btn->long_fired = false;
}

static void update_held_buttons(State *state, SimContext *sim) {
    int64_t now = esp_timer_get_time_ms();
    for (int i = 0; i < BTN_IDX_COUNT; i++) {
        HeldButton *btn = &sim->buttons[i];
        if (!btn->held || btn->long_fired) continue;
        if (now >= btn->press_time_ms + BUTTON_LONG_PRESS_MS) {
            btn->long_fired = true;
            control_buttons_handle(state, btn->long_btn);
        }
    }
}

static void sim_step_physics(State *state, SimContext *sim, double dt_s) {
    if (sim->gas_held) {
        sim->dynamic_pedal = clamp_d(sim->dynamic_pedal + 1.5 * dt_s, 0.0, 1.0);
    } else {
        sim->dynamic_pedal = clamp_d(sim->dynamic_pedal - 3.0 * dt_s, 0.0, 1.0);
    }

    state->car.gas_pedal = clamp_d(sim->pinned_pedal + sim->dynamic_pedal, 0.0, 1.0);
    state->car.gas_pedal_0_volts = scale(state->car.gas_pedal, CAR_GAS_PEDAL0_MIN_VOLTS, CAR_GAS_PEDAL0_MAX_VOLTS);
    state->car.gas_pedal_1_volts = scale(state->car.gas_pedal, CAR_GAS_PEDAL1_MIN_VOLTS, CAR_GAS_PEDAL1_MAX_VOLTS);
    state->car.is_braking = sim->brake_held;

    if (sim->steer_left_held && !sim->steer_right_held) {
        state->car.steering_angle = clamp_d(state->car.steering_angle - 180.0 * dt_s, -360.0, 360.0);
    } else if (sim->steer_right_held && !sim->steer_left_held) {
        state->car.steering_angle = clamp_d(state->car.steering_angle + 180.0 * dt_s, -360.0, 360.0);
    } else if (fabs(state->car.steering_angle) > 0.5) {
        double step = 240.0 * dt_s;
        if (fabs(state->car.steering_angle) <= step) {
            state->car.steering_angle = 0.0;
        } else {
            state->car.steering_angle += (state->car.steering_angle > 0.0 ? -step : step);
        }
    }

    if (sim->gear_mode == GearMode_Auto) {
        sim->current_gear = auto_select_gear(state->car.speed, sim->current_gear);
    }
    state->car.is_in_reverse = (sim->current_gear == GearReverse);

    double effective_pedal = _get_gas_penal_enabled()
                                 ? state->speed_control.virtual_gas_pedal
                                 : state->car.gas_pedal;
    effective_pedal = clamp_d(effective_pedal, 0.0, 1.0);

    bool drive_engaged = state->car.is_ignition_on && sim->current_gear != GearNeutral;
    double v_ms = state->car.speed / 3.6;

    double aero_drag = 0.5 * 1.225 * 0.34 * 2.3 * v_ms * v_ms;
    double rolling_drag = v_ms > 0.05 ? (0.018 * CAR_MASS_KG * 9.81) : 0.0;
    double drivetrain_drag = v_ms > 0.05 ? (1.2 * v_ms) : 0.0;
    double engine_force = drive_engaged ? (effective_pedal * ENGINE_FORCE_MAX_N) : 0.0;

    // Gear torque scaling so higher gears accelerate more gently
    if (sim->current_gear >= Gear1 && sim->current_gear <= Gear5) {
        static const double gear_torque_scale[6] = {0.0, 1.0, 0.72, 0.56, 0.48, 0.45};
        engine_force *= gear_torque_scale[sim->current_gear];
    } else if (sim->current_gear == GearReverse) {
        engine_force *= 0.8;
    }

    double brake_force = 0.0;
    if (v_ms > 0.01) {
        if (state->car.is_braking) brake_force += BRAKE_DECEL_MS2 * CAR_MASS_KG;
        if (state->car.is_parking_brake_on) brake_force += PARKING_BRAKE_DECEL_MS2 * CAR_MASS_KG;
        if (drive_engaged && effective_pedal < 0.02) {
            brake_force += ENGINE_BRAKE_DECEL_MS2 * CAR_MASS_KG;
        }
    }

    double accel_ms2 = (engine_force - aero_drag - rolling_drag - drivetrain_drag - brake_force) / CAR_MASS_KG;
    v_ms += accel_ms2 * dt_s;
    if (v_ms < 0.0) {
        v_ms = 0.0;
        accel_ms2 = 0.0;
    }
    if (v_ms > MAX_SPEED_KMH / 3.6) {
        v_ms = MAX_SPEED_KMH / 3.6;
        accel_ms2 = 0.0;
    }

    state->car.speed = v_ms * 3.6;

    // RPM & gear ratio matching control.c::estimate_car_gear
    if (!state->car.is_ignition_on) {
        state->car.rpm = 0.0;
        state->car.rpm_raw = 0;
    } else {
        double ratio = gear_ratio_for(sim->current_gear);
        if (ratio > 0.0 && state->car.speed > 1.0) {
            double target_rpm_raw = (state->car.speed / ratio) * 10000.0;
            double target_rpm = clamp_d(target_rpm_raw / CAN_RPM_CALIBRATION, IDLE_RPM, MAX_RPM);
            state->car.rpm = target_rpm;
            state->car.rpm_raw = (uint16_t) clamp_d(target_rpm * CAN_RPM_CALIBRATION, 1.0, 65535.0);
        } else {
            double rev_rpm = IDLE_RPM + effective_pedal * 3200.0;
            state->car.rpm = clamp_d(rev_rpm, IDLE_RPM, MAX_RPM);
            state->car.rpm_raw = (uint16_t) (state->car.rpm * CAN_RPM_CALIBRATION);
        }
    }

    state->car.throttle_raw = (uint8_t) round(effective_pedal * 255.0);
    state->car.engine_load_raw = (uint8_t) round(clamp_d(0.15 + effective_pedal * 0.85, 0.0, 1.0) * 255.0);

    // Fuel & odometer
    double dist_km = (v_ms * dt_s) / 1000.0;
    sim->odometer_km += dist_km;
    state->car.odometer = (uint32_t) sim->odometer_km;

    if (state->car.is_ignition_on) {
        double lph = 0.65 + effective_pedal * 18.0 + (state->car.rpm / 6000.0) * 3.5;
        state->car.fuel_rate_lph = state->car.fuel_rate_lph * 0.9 + lph * 0.1;
        state->car.fuel_consumption_l100km = state->car.speed >= 5.0
                                                 ? (state->car.fuel_rate_lph / state->car.speed) * 100.0
                                                 : 0.0;
        double used = state->car.fuel_rate_lph * (dt_s / 3600.0);
        state->car.fuel_used_liters += used;
        state->car.fuel_level_liters = clamp_d(state->car.fuel_level_liters - used, 0.0, 50.0);
        state->car.fuel_range_km = state->car.fuel_avg_l100km > 0.1
                                       ? (state->car.fuel_level_liters / state->car.fuel_avg_l100km) * 100.0
                                       : 0.0;
    } else {
        state->car.fuel_rate_lph = 0.0;
        state->car.fuel_consumption_l100km = 0.0;
    }

    if (state->car.is_connected) {
        state->car.last_can_message_time = esp_timer_get_time_ms();
    }

    // GPS speed & heading
    state->location.ground_speed = state->car.speed;
    double yaw_rate_rad = 0.0;
    if (v_ms > 0.2) {
        double wheel_angle_rad = deg_to_rad(state->car.steering_angle / 16.0);
        yaw_rate_rad = (v_ms / 2.6) * tan(wheel_angle_rad);
        sim->heading_rad = fmod(sim->heading_rad + yaw_rate_rad * dt_s + 2.0 * M_PI, 2.0 * M_PI);
    }
    state->location.ground_heading = rad_to_deg(sim->heading_rad);

    // Motion & compass sensors
    double lat_g = clamp_d((v_ms * yaw_rate_rad) / 9.81, -1.5, 1.5);
    double lon_g = clamp_d(accel_ms2 / 9.81, -1.5, 1.5);
    state->motion.raw_accel = (Vector3) {lat_g, lon_g, -1.0};
    state->motion.raw_gyro = (Vector3) {0.0, 0.0, rad_to_deg(yaw_rate_rad)};
    state->motion.raw_compass = (Vector3) {
        100.0 * sin(sim->heading_rad),
        100.0 * cos(sim->heading_rad),
        -40.0
    };
    mpu9250_read(state);
}

static void draw_text(SDL_Renderer *renderer, int x, int y, int scale_px,
                      SDL_Color color, const char *text) {
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    int cursor_x = x;
    for (size_t i = 0; text[i] != '\0'; i++) {
        uint8_t c = (uint8_t) text[i];
        int base = c * font_width;
        for (int col = 0; col < font_width; col++) {
            uint8_t bits = font[base + col];
            for (int row = 0; row < 8; row++) {
                if ((bits >> row) & 1) {
                    SDL_Rect r = {
                        cursor_x + col * scale_px,
                        y + row * scale_px,
                        scale_px,
                        scale_px
                    };
                    SDL_RenderFillRect(renderer, &r);
                }
            }
        }
        cursor_x += (font_width + 1) * scale_px;
    }
}

static void draw_bar(SDL_Renderer *renderer, int x, int y, int w, int h,
                     double ratio, SDL_Color fill_color) {
    SDL_Rect bg = {x, y, w, h};
    SDL_SetRenderDrawColor(renderer, 34, 38, 46, 255);
    SDL_RenderFillRect(renderer, &bg);

    int fill_w = (int) round(clamp_d(ratio, 0.0, 1.0) * (w - 2));
    if (fill_w > 0) {
        SDL_Rect fg = {x + 1, y + 1, fill_w, h - 2};
        SDL_SetRenderDrawColor(renderer, fill_color.r, fill_color.g, fill_color.b, 255);
        SDL_RenderFillRect(renderer, &fg);
    }

    SDL_SetRenderDrawColor(renderer, 75, 85, 99, 255);
    SDL_RenderDrawRect(renderer, &bg);
}

static void render_frame(SDL_Renderer *renderer, const State *state, const SimContext *sim) {
    // Window background
    SDL_SetRenderDrawColor(renderer, 16, 18, 22, 255);
    SDL_RenderClear(renderer);

    // OLED bezel & screen background
    SDL_Rect bezel = {OLED_PADDING - 3, OLED_PADDING - 3, OLED_PIXEL_W + 6, OLED_PIXEL_H + 6};
    SDL_SetRenderDrawColor(renderer, 58, 66, 78, 255);
    SDL_RenderDrawRect(renderer, &bezel);

    SDL_Rect screen_bg = {OLED_PADDING, OLED_PADDING, OLED_PIXEL_W, OLED_PIXEL_H};
    SDL_SetRenderDrawColor(renderer, 4, 8, 12, 255);
    SDL_RenderFillRect(renderer, &screen_bg);

    // Blit SH1106 128x64 monochrome framebuffer
    SH1106Config *cfg = getConfig();
    if (cfg != NULL && cfg->buffer != NULL) {
        SDL_SetRenderDrawColor(renderer, 224, 246, 255, 255);
        for (int y = 0; y < cfg->height; y++) {
            for (int x = 0; x < cfg->width; x++) {
                if (sh1106_read_pixel(cfg, x, y) != FONT_WHITE) continue;
                SDL_Rect px = {
                    OLED_PADDING + x * OLED_SCALE,
                    OLED_PADDING + y * OLED_SCALE,
                    OLED_SCALE - 1,
                    OLED_SCALE - 1
                };
                SDL_RenderFillRect(renderer, &px);
            }
        }
    }

    // HUD divider & panel
    int hud_y = OLED_PADDING * 2 + OLED_PIXEL_H;
    SDL_SetRenderDrawColor(renderer, 24, 27, 34, 255);
    SDL_Rect hud_bg = {0, hud_y, WINDOW_W, HUD_HEIGHT};
    SDL_RenderFillRect(renderer, &hud_bg);

    SDL_SetRenderDrawColor(renderer, 58, 66, 78, 255);
    SDL_RenderDrawLine(renderer, 0, hud_y, WINDOW_W, hud_y);

    SDL_Color fg_main = {230, 236, 245, 255};
    SDL_Color fg_dim = {148, 163, 184, 255};
    SDL_Color fg_accent = {96, 165, 250, 255};
    SDL_Color bar_gas = {74, 222, 128, 255};
    SDL_Color bar_vgas = {56, 189, 248, 255};

    char line[160];
    snprintf(line, sizeof(line), "SPD:%5.1f km/h  RPM:%4.0f  GEAR:%s(%s)  STR:%+4.0f deg",
             state->car.speed,
             state->car.rpm,
             gear_label(sim->current_gear),
             sim->gear_mode == GearMode_Auto ? "A" : "M",
             state->car.steering_angle);
    draw_text(renderer, 16, hud_y + 10, 2, fg_main, line);

    // Pedal bars
    snprintf(line, sizeof(line), "PEDAL:%3.0f%%", state->car.gas_pedal * 100.0);
    draw_text(renderer, 16, hud_y + 34, 2, fg_dim, line);
    draw_bar(renderer, 146, hud_y + 34, 150, 14, state->car.gas_pedal, bar_gas);

    double v_pedal = _get_gas_penal_enabled() ? state->speed_control.virtual_gas_pedal : 0.0;
    snprintf(line, sizeof(line), "VPED:%3.0f%%", v_pedal * 100.0);
    draw_text(renderer, 316, hud_y + 34, 2, fg_dim, line);
    draw_bar(renderer, 434, hud_y + 34, 150, 14, v_pedal, bar_vgas);

    snprintf(line, sizeof(line), "BRK:%s PKB:%s",
             state->car.is_braking ? "ON " : "OFF",
             state->car.is_parking_brake_on ? "ON " : "OFF");
    draw_text(renderer, 600, hud_y + 34, 2, state->car.is_braking ? (SDL_Color) {248, 113, 113, 255} : fg_dim, line);

    snprintf(line, sizeof(line), "IGN:%s  LOCK:%s  CAN:%s  PED-CONN:%s  PIN:%3.0f%%",
             state->car.is_ignition_on ? "ON " : "OFF",
             state->car.is_locked ? "ON " : "OFF",
             state->car.is_connected ? "ON " : "OFF",
             state->car.gas_pedal_connected ? "ON " : "OFF",
             sim->pinned_pedal * 100.0);
    draw_text(renderer, 16, hud_y + 58, 2, fg_accent, line);

    // Controls legend
    draw_text(renderer, 16, hud_y + 84, 1, fg_dim,
              "MENU : Up/Down=Cycle  Right/Enter=Confirm  Left/Bksp=Cancel (Hold 0.5s = Long Press)");
    draw_text(renderer, 16, hud_y + 98, 1, fg_dim,
              "DRIVE: W=Gas  S/Space=Brake  A/D=Steer  [/]=PinPedal (\\=0)  -/==Speed +-5 km/h");
    draw_text(renderer, 16, hud_y + 112, 1, fg_dim,
              "CAR  : 1-5/N/R=Gear  0=AutoGear  P=ParkBrk  I=Ignition  L=Lock  C=CAN  G=PedalConn  Esc=Quit");

    SDL_RenderPresent(renderer);
}

static bool handle_events(State *state, SimContext *sim) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) return false;

        if (e.type == SDL_KEYDOWN) {
            SDL_Keycode key = e.key.keysym.sym;
            if (key == SDLK_ESCAPE) return false;

            if (!e.key.repeat) {
                switch (key) {
                    case SDLK_UP:
                        button_press(state, &sim->buttons[BTN_IDX_INCREASE]);
                        break;
                    case SDLK_DOWN:
                        button_press(state, &sim->buttons[BTN_IDX_DECREASE]);
                        break;
                    case SDLK_RIGHT:
                    case SDLK_RETURN:
                    case SDLK_KP_ENTER:
                        button_press(state, &sim->buttons[BTN_IDX_CONFIRM]);
                        break;
                    case SDLK_LEFT:
                    case SDLK_BACKSPACE:
                        button_press(state, &sim->buttons[BTN_IDX_CANCEL]);
                        break;
                    case SDLK_w:
                        sim->gas_held = true;
                        break;
                    case SDLK_s:
                    case SDLK_SPACE:
                        sim->brake_held = true;
                        break;
                    case SDLK_a:
                        sim->steer_left_held = true;
                        break;
                    case SDLK_d:
                        sim->steer_right_held = true;
                        break;
                    case SDLK_p:
                        state->car.is_parking_brake_on = !state->car.is_parking_brake_on;
                        break;
                    case SDLK_i:
                        state->car.is_ignition_on = !state->car.is_ignition_on;
                        break;
                    case SDLK_l:
                        state->car.is_locked = !state->car.is_locked;
                        break;
                    case SDLK_c:
                        state->car.is_connected = !state->car.is_connected;
                        break;
                    case SDLK_g:
                        state->car.gas_pedal_connected = !state->car.gas_pedal_connected;
                        break;
                    case SDLK_0:
                        sim->gear_mode = GearMode_Auto;
                        break;
                    case SDLK_1:
                        sim->gear_mode = GearMode_Manual;
                        sim->current_gear = Gear1;
                        break;
                    case SDLK_2:
                        sim->gear_mode = GearMode_Manual;
                        sim->current_gear = Gear2;
                        break;
                    case SDLK_3:
                        sim->gear_mode = GearMode_Manual;
                        sim->current_gear = Gear3;
                        break;
                    case SDLK_4:
                        sim->gear_mode = GearMode_Manual;
                        sim->current_gear = Gear4;
                        break;
                    case SDLK_5:
                        sim->gear_mode = GearMode_Manual;
                        sim->current_gear = Gear5;
                        break;
                    case SDLK_n:
                        sim->gear_mode = GearMode_Manual;
                        sim->current_gear = GearNeutral;
                        break;
                    case SDLK_r:
                        sim->gear_mode = GearMode_Manual;
                        sim->current_gear = GearReverse;
                        break;
                    case SDLK_BACKSLASH:
                        sim->pinned_pedal = 0.0;
                        break;
                    default:
                        break;
                }
            }

            // Repeatable adjustments
            switch (key) {
                case SDLK_RIGHTBRACKET:
                    sim->pinned_pedal = clamp_d(sim->pinned_pedal + 0.05, 0.0, 1.0);
                    break;
                case SDLK_LEFTBRACKET:
                    sim->pinned_pedal = clamp_d(sim->pinned_pedal - 0.05, 0.0, 1.0);
                    break;
                case SDLK_EQUALS:
                case SDLK_KP_PLUS:
                    state->car.speed = clamp_d(state->car.speed + 5.0, 0.0, MAX_SPEED_KMH);
                    break;
                case SDLK_MINUS:
                case SDLK_KP_MINUS:
                    state->car.speed = clamp_d(state->car.speed - 5.0, 0.0, MAX_SPEED_KMH);
                    break;
                default:
                    break;
            }
        } else if (e.type == SDL_KEYUP) {
            switch (e.key.keysym.sym) {
                case SDLK_UP:
                    button_release(&sim->buttons[BTN_IDX_INCREASE]);
                    break;
                case SDLK_DOWN:
                    button_release(&sim->buttons[BTN_IDX_DECREASE]);
                    break;
                case SDLK_RIGHT:
                case SDLK_RETURN:
                case SDLK_KP_ENTER:
                    button_release(&sim->buttons[BTN_IDX_CONFIRM]);
                    break;
                case SDLK_LEFT:
                case SDLK_BACKSPACE:
                    button_release(&sim->buttons[BTN_IDX_CANCEL]);
                    break;
                case SDLK_w:
                    sim->gas_held = false;
                    break;
                case SDLK_s:
                case SDLK_SPACE:
                    sim->brake_held = false;
                    break;
                case SDLK_a:
                    sim->steer_left_held = false;
                    break;
                case SDLK_d:
                    sim->steer_right_held = false;
                    break;
                default:
                    break;
            }
        }
    }
    return true;
}

int main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window *window = SDL_CreateWindow(
        "Carcomputer Simulator (SH1106 128x64)",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        WINDOW_W,
        WINDOW_H,
        SDL_WINDOW_SHOWN
    );
    if (window == NULL) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (renderer == NULL) {
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (renderer == NULL) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    _esp_timer_set_time(0);

    State state;
    SimContext sim;
    sim_init_state(&state, &sim);
    display_init();
    display_update(&state);

    uint32_t last_ticks = SDL_GetTicks();
    uint32_t sim_accum_ms = 0;
    int64_t last_display_ms = 0;

    bool running = true;
    while (running) {
        running = handle_events(&state, &sim);
        if (!running) break;

        uint32_t now_ticks = SDL_GetTicks();
        uint32_t frame_ms = now_ticks - last_ticks;
        last_ticks = now_ticks;
        if (frame_ms > 100) frame_ms = 100;
        sim_accum_ms += frame_ms;

        while (sim_accum_ms >= SIM_STEP_MS) {
            sim_accum_ms -= SIM_STEP_MS;
            step_time(SIM_STEP_MS);

            update_held_buttons(&state, &sim);
            sim_step_physics(&state, &sim, SIM_STEP_MS / 1000.0);

            if (state.diagnostics.status == DiagnosticsStep_Off) {
                control_cruise_control(&state);
            }
            control_mpu_power(&state);
            control_process_car(&state);
            control_run_diagnostics_activation(&state);
            control_run_motion_calibration(&state);
            control_run_compass_calibration(&state);
            control_manage_car_lock(&state);

            if (state.boot.is_rebooting) {
                if (sim.reboot_started_ms < 0) {
                    sim.reboot_started_ms = esp_timer_get_time_ms();
                } else if (esp_timer_get_time_ms() >= sim.reboot_started_ms + 1500) {
                    sim_init_state(&state, &sim);
                }
            }
        }

        int64_t sim_now_ms = esp_timer_get_time_ms();
        if (sim_now_ms >= last_display_ms + DISPLAY_UPDATE_MIN_INTERVAL) {
            last_display_ms = sim_now_ms;
            display_update(&state);
        }

        render_frame(renderer, &state, &sim);
        SDL_Delay(4);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
