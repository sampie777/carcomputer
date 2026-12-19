#include "freertos/FreeRTOS.h"
#include "config.h"
#include "state.h"
#include "version.h"
#include "build_info.h"
#include "tasks/task_primary.h"
#include "tasks/task_display.h"
#include "tasks/task_tertiary.h"
#include "tasks/task_data_logger.h"
#include "tasks/task_a9g.h"
#include "connectivity/i2c.h"
#include "utils.h"

#define PRIMARY_TASK_STACK_SIZE (32000)
#define DISPLAY_TASK_STACK_SIZE (8000)
#define TERTIARY_TASK_STACK_SIZE (4096)
#define DATA_LOGGER_TASK_STACK_SIZE (8192)
#define A9G_TASK_STACK_SIZE (8192)

// Setting up the different tasks
void app_main(void) {
    printf("APP_VERSION %s (build %s)\n", APP_VERSION, APP_BUILD_VERSION);

    // Install the I2C drivers before any task starts using them (both the primary and secondary task use I2C)
    i2c_init();

    static State state = {0};
    error_log_install_idf_hook(&state);
    state.boot.is_booting = true;
    state.power_off_count_down_sec = -1;
    state.speed_control.cruise_control.pidKp = CRUISE_CONTROL_PID_Kp;
    state.speed_control.cruise_control.pidKi = CRUISE_CONTROL_PID_Ki;
    state.speed_control.cruise_control.pidKd = CRUISE_CONTROL_PID_Kd;
    state.trip.fuel_price_per_liter = TRIP_DEFAULT_FUEL_PRICE_PER_LITER;
    state.device_name = "Default";
    state.location.time.timezone = 2; // GMT+2
    state.motion.bias.x = 1.1;
    state.motion.bias.y = -0.04;
    state.motion.bias.z = 0.01;

    xTaskCreatePinnedToCore(
        task_primary,
        "task_primary",
        PRIMARY_TASK_STACK_SIZE,
        &state,
        4,
        NULL,
        0);

    xTaskCreatePinnedToCore(
        task_tertiary,
        "task_tertiary",
        TERTIARY_TASK_STACK_SIZE,
        &state,
        3,
        NULL,
        tskNO_AFFINITY);

    xTaskCreatePinnedToCore(
        task_display,
        "task_display",
        DISPLAY_TASK_STACK_SIZE,
        &state,
        2,
        NULL,
        1);

    // xTaskCreatePinnedToCore(
    //     task_data_logger,
    //     "task_data_logger",
    //     DATA_LOGGER_TASK_STACK_SIZE,
    //     &state,
    //     1,
    //     NULL,
    //     1);

    // No active SIM card or GPS antenna present, so no use having this:
    // xTaskCreatePinnedToCore(
    //     task_a9g,
    //     "task_a9g",
    //     A9G_TASK_STACK_SIZE,
    //     &state,
    //     1,
    //     NULL,
    //     1);
}
