//
// Created by samuel on 21-7-22.
//

#include <driver/spi_common.h>
#include <hal/gpio_types.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "spi.h"
#include "../return_codes.h"
#include "../utils.h"
#include "../error_codes.h"

static SemaphoreHandle_t spi_bus_mutex = NULL;

void spi_lock(void) {
    if (spi_bus_mutex != NULL) {
        xSemaphoreTakeRecursive(spi_bus_mutex, portMAX_DELAY);
    }
}

void spi_unlock(void) {
    if (spi_bus_mutex != NULL) {
        xSemaphoreGiveRecursive(spi_bus_mutex);
    }
}


int spi_init(State *state) {
    if (spi_bus_mutex == NULL) {
        spi_bus_mutex = xSemaphoreCreateRecursiveMutex();
    }

    spi_bus_config_t config = {
        .mosi_io_num = SPI_MOSI_PIN,
        .miso_io_num = SPI_MISO_PIN,
        .sclk_io_num = SPI_CLK_PIN,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096
    };
    int error = spi_bus_initialize(SPI_DEFAULT_HOST, &config, SPI_DMA_CH_AUTO);

    if (error != ESP_OK) {
        printf("Return code for spi_bus_initialize: 0x%03x %s\n", error, esp_err_to_name(error));
        set_error(state, ERROR_SPI_FAILED);
        return RESULT_FAILED;
    }
    return RESULT_OK;
}

int spi_register_device(spi_device_handle_t *handle, int cs_pin) {
    spi_device_interface_config_t device_config = {
        .mode = 0,
        .clock_speed_hz = 8 * 1000 * 1000,
        .spics_io_num = cs_pin,
        .queue_size = 1
    };
    int error = spi_bus_add_device(SPI_DEFAULT_HOST, &device_config, handle);

    if (error != ESP_OK) {
        printf("Return code for spi_bus_add_device: 0x%03x %s\n", error, esp_err_to_name(error));
        return RESULT_FAILED;
    }
    return RESULT_OK;
}