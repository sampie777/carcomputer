//
// Created by samuel on 2026/12/17.
//

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "../state.h"
#include "../control/data_logger.h"
#include "task_data_logger.h"

_Noreturn void task_data_logger(void *args) {
    printf("Data logger task started on core: %d\n", xPortGetCoreID());
    State *state = args;

    while (state->boot.is_booting) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    data_logger_init(state);

    while (1) {
        data_logger_process(state);
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    vTaskDelete(NULL);
}
