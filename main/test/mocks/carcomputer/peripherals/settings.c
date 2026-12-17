#include "settings.h"

static bool mock_nvs_has_settings = false;
static double mock_nvs_fuel_cost = TRIP_DEFAULT_FUEL_COST_PER_KM;

bool settings_load(State *state) {
    if (!mock_nvs_has_settings) return false;
    state->trip.fuel_cost_per_km = mock_nvs_fuel_cost;
    return true;
}

bool settings_save(const State *state) {
    mock_nvs_has_settings = true;
    mock_nvs_fuel_cost = state->trip.fuel_cost_per_km;
    return true;
}

void settings_mock_reset_nvs(void) {
    mock_nvs_has_settings = false;
    mock_nvs_fuel_cost = TRIP_DEFAULT_FUEL_COST_PER_KM;
}
