#include <stdio.h>
#include <nvs.h>
#include <nvs_flash.h>
#include "settings.h"

#define SETTINGS_NVS_NAMESPACE "settings"
#define SETTINGS_NVS_KEY_FUEL_COST "fuel_cost"
#define SETTINGS_NVS_VERSION 1

typedef struct {
    uint32_t version;
    double fuel_cost_per_km;
} SettingsNvsData;

static bool settings_ensure_nvs_init(void) {
    static bool initialized = false;
    if (initialized) return true;

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        if (nvs_flash_erase() != ESP_OK) return false;
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        printf("[settings] NVS init failed: 0x%03x %s\n", err, esp_err_to_name(err));
        return false;
    }
    initialized = true;
    return true;
}

bool settings_load(State *state) {
    if (!settings_ensure_nvs_init()) return false;

    nvs_handle_t handle;
    esp_err_t err = nvs_open(SETTINGS_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) return false;

    SettingsNvsData data = {0};
    size_t size = sizeof(data);
    err = nvs_get_blob(handle, SETTINGS_NVS_KEY_FUEL_COST, &data, &size);
    nvs_close(handle);

    if (err != ESP_OK || size != sizeof(data) || data.version != SETTINGS_NVS_VERSION || data.fuel_cost_per_km < 0.0) {
        return false;
    }

    state->trip.fuel_cost_per_km = data.fuel_cost_per_km;
    printf("[settings] Loaded fuel_cost_per_km from NVS: %.3f\n", state->trip.fuel_cost_per_km);
    return true;
}

bool settings_save(const State *state) {
    if (!settings_ensure_nvs_init()) return false;

    nvs_handle_t handle;
    esp_err_t err = nvs_open(SETTINGS_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        printf("[settings] NVS open failed: 0x%03x %s\n", err, esp_err_to_name(err));
        return false;
    }

    SettingsNvsData data = {
        .version = SETTINGS_NVS_VERSION,
        .fuel_cost_per_km = state->trip.fuel_cost_per_km,
    };

    err = nvs_set_blob(handle, SETTINGS_NVS_KEY_FUEL_COST, &data, sizeof(data));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        printf("[settings] NVS save failed: 0x%03x %s\n", err, esp_err_to_name(err));
        return false;
    }

    printf("[settings] Saved fuel_cost_per_km to NVS: %.3f\n", state->trip.fuel_cost_per_km);
    return true;
}
