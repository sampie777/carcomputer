#include <math.h>
#include <stdio.h>
#include <nvs.h>
#include <nvs_flash.h>
#include "settings.h"

#define SETTINGS_NVS_NAMESPACE "settings"
#define SETTINGS_NVS_KEY_FUEL_COST "fuel_price"
#define SETTINGS_NVS_KEY_PID "pid_cfg"
#define SETTINGS_NVS_VERSION 1

typedef struct {
    uint32_t version;
    double fuel_price_per_liter;
} SettingsNvsData;

typedef struct {
    uint32_t version;
    double pid_kp;
    double pid_ki;
    double pid_kd;
    uint32_t speed_limiter_type;
} PidSettingsNvsData;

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

    bool loaded = false;

    SettingsNvsData data = {0};
    size_t size = sizeof(data);
    err = nvs_get_blob(handle, SETTINGS_NVS_KEY_FUEL_COST, &data, &size);
    if (err == ESP_OK && size == sizeof(data) && data.version == SETTINGS_NVS_VERSION && data.fuel_price_per_liter >= 0.0) {
        state->trip.fuel_price_per_liter = data.fuel_price_per_liter;
        printf("[settings] Loaded fuel_price_per_liter from NVS: %.2f\n", state->trip.fuel_price_per_liter);
        loaded = true;
    }

    PidSettingsNvsData pid_data = {0};
    size_t pid_size = sizeof(pid_data);
    err = nvs_get_blob(handle, SETTINGS_NVS_KEY_PID, &pid_data, &pid_size);
    if (err == ESP_OK && pid_size == sizeof(pid_data) && pid_data.version == SETTINGS_NVS_VERSION
        && isfinite(pid_data.pid_kp) && pid_data.pid_kp >= 0.0
        && isfinite(pid_data.pid_ki) && pid_data.pid_ki >= 0.0
        && isfinite(pid_data.pid_kd) && pid_data.pid_kd >= 0.0
        && pid_data.speed_limiter_type < CruiseControlSpeedLimiterType_MAX_VALUE) {
        state->speed_control.cruise_control.pidKp = pid_data.pid_kp;
        state->speed_control.cruise_control.pidKi = pid_data.pid_ki;
        state->speed_control.cruise_control.pidKd = pid_data.pid_kd;
        state->speed_control.cruise_control.speed_limiter_type = (CruiseControlSpeedLimiterType) pid_data.speed_limiter_type;
        printf("[settings] Loaded PID from NVS: P=%.4f I=%.7f D=%.1f limiter=%u\n",
               state->speed_control.cruise_control.pidKp,
               state->speed_control.cruise_control.pidKi,
               state->speed_control.cruise_control.pidKd,
               (unsigned) state->speed_control.cruise_control.speed_limiter_type);
        loaded = true;
    }

    nvs_close(handle);
    return loaded;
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
        .fuel_price_per_liter = state->trip.fuel_price_per_liter,
    };

    PidSettingsNvsData pid_data = {
        .version = SETTINGS_NVS_VERSION,
        .pid_kp = state->speed_control.cruise_control.pidKp,
        .pid_ki = state->speed_control.cruise_control.pidKi,
        .pid_kd = state->speed_control.cruise_control.pidKd,
        .speed_limiter_type = (uint32_t) state->speed_control.cruise_control.speed_limiter_type,
    };

    err = nvs_set_blob(handle, SETTINGS_NVS_KEY_FUEL_COST, &data, sizeof(data));
    if (err == ESP_OK) {
        err = nvs_set_blob(handle, SETTINGS_NVS_KEY_PID, &pid_data, sizeof(pid_data));
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        printf("[settings] NVS save failed: 0x%03x %s\n", err, esp_err_to_name(err));
        return false;
    }

    printf("[settings] Saved fuel_price_per_liter=%.2f, PID=(%.4f, %.7f, %.1f) limiter=%u\n",
           state->trip.fuel_price_per_liter,
           state->speed_control.cruise_control.pidKp,
           state->speed_control.cruise_control.pidKi,
           state->speed_control.cruise_control.pidKd,
           (unsigned) state->speed_control.cruise_control.speed_limiter_type);
    return true;
}
