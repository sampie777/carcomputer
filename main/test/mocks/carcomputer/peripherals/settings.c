#include "settings.h"

static bool mock_nvs_has_settings = false;
static double mock_nvs_fuel_cost = TRIP_DEFAULT_FUEL_PRICE_PER_LITER;
static double mock_nvs_pid_kp = CRUISE_CONTROL_PID_Kp;
static double mock_nvs_pid_ki = CRUISE_CONTROL_PID_Ki;
static double mock_nvs_pid_kd = CRUISE_CONTROL_PID_Kd;
static CruiseControlSpeedLimiterType mock_nvs_speed_limiter_type = CruiseControlSpeedLimiterType_Amplified;

bool settings_load(State *state) {
    if (!mock_nvs_has_settings) return false;
    state->trip.fuel_price_per_liter = mock_nvs_fuel_cost;
    state->speed_control.cruise_control.pidKp = mock_nvs_pid_kp;
    state->speed_control.cruise_control.pidKi = mock_nvs_pid_ki;
    state->speed_control.cruise_control.pidKd = mock_nvs_pid_kd;
    state->speed_control.cruise_control.speed_limiter_type = mock_nvs_speed_limiter_type;
    return true;
}

bool settings_save(const State *state) {
    mock_nvs_has_settings = true;
    mock_nvs_fuel_cost = state->trip.fuel_price_per_liter;
    mock_nvs_pid_kp = state->speed_control.cruise_control.pidKp;
    mock_nvs_pid_ki = state->speed_control.cruise_control.pidKi;
    mock_nvs_pid_kd = state->speed_control.cruise_control.pidKd;
    mock_nvs_speed_limiter_type = state->speed_control.cruise_control.speed_limiter_type;
    return true;
}

void settings_mock_reset_nvs(void) {
    mock_nvs_has_settings = false;
    mock_nvs_fuel_cost = TRIP_DEFAULT_FUEL_PRICE_PER_LITER;
    mock_nvs_pid_kp = CRUISE_CONTROL_PID_Kp;
    mock_nvs_pid_ki = CRUISE_CONTROL_PID_Ki;
    mock_nvs_pid_kd = CRUISE_CONTROL_PID_Kd;
    mock_nvs_speed_limiter_type = CruiseControlSpeedLimiterType_Amplified;
}
