//
// Created by samuel on 2026/12/17.
//

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "../state.h"
#include "../control/control.h"
#include "task_tertiary.h"

_Noreturn void task_tertiary(void *args) {
    printf("Tertiary task started on core: %d\n", xPortGetCoreID());
    State *state = args;

    // Wait for primary task hardware initialization (SPI, CAN, GPIO, ADC) to complete.
    while (state->boot.is_booting) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // Wait for first CAN messages to arrive
    vTaskDelay(pdMS_TO_TICKS(1000));

    while (1) {
        control_mpu_power(state);
        control_manage_car_lock(state);
        control_run_diagnostics_activation(state);
        control_run_motion_calibration(state);
        control_run_compass_calibration(state);

        vTaskDelay(pdMS_TO_TICKS(20));
    }

    vTaskDelete(NULL);
}
