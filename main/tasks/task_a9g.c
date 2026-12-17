//
// Created by samuel on 2026/12/17.
//

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "../state.h"
#include "../peripherals/gpsgsm/a9g.h"
#include "task_a9g.h"

_Noreturn void task_a9g(void *args) {
    printf("A9G task started on core: %d\n", xPortGetCoreID());
    State *state = args;

    while (state->boot.is_booting) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    a9g_init(state);

    while (1) {
        a9g_process(state);
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    vTaskDelete(NULL);
}
