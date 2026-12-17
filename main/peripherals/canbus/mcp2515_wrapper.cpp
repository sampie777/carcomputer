//
// Created by samuel on 21-7-22.
//

#include <cstring>
#include <hal/gpio_types.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "../../config.h"
#include "mcp2515_wrapper.h"

#include "../../lib/esp32-mcp2515/mcp2515.h"
#include "../../connectivity/spi.h"
#include "../../return_codes.h"
#include "can_definitions.h"

static MCP2515 *mcp2515;
static SemaphoreHandle_t mcp2515_mutex = NULL;

class Mcp2515Lock {
public:
    explicit Mcp2515Lock() : locked_(false) {
        if (mcp2515_mutex != NULL) {
            locked_ = xSemaphoreTake(mcp2515_mutex, portMAX_DELAY) == pdTRUE;
        }
    }
    ~Mcp2515Lock() {
        if (locked_) {
            xSemaphoreGive(mcp2515_mutex);
        }
    }
private:
    bool locked_;
};

static int mcp2515_apply_default_filters() {
    // High priority buffer (MASK0=0x07f2 so RXF0 matches 0x354, 0x358, and 0x35d)
    if (mcp2515->setFilterMask(MCP2515::MASK0, false, 0x07f2) != MCP2515::ERROR_OK)
        printf("[mcp2515] Failed to set filter mask 0\n");
    if (mcp2515->setFilter(MCP2515::RXF0, false, CAN_ID_SPEED_AND_BRAKE & 0x07f2) != MCP2515::ERROR_OK)
        printf("[mcp2515] Failed to set filter 0\n");
    if (mcp2515->setFilter(MCP2515::RXF1, false, CAN_ID_RPM & 0x07f2) != MCP2515::ERROR_OK)
        printf("[mcp2515] Failed to set filter 1\n");

    // Low priority buffer (MASK1=0x0701 groups: 0x0c2, 0x280+0x2de, 0x551+0x5c5, 0x60d+0x625)
    if (mcp2515->setFilterMask(MCP2515::MASK1, false, 0x0701) != MCP2515::ERROR_OK)
        printf("[mcp2515] Failed to set filter mask 1\n");
    if (mcp2515->setFilter(MCP2515::RXF2, false, CAN_ID_STEERING_ANGLE & 0x0701) != MCP2515::ERROR_OK)
        printf("[mcp2515] Failed to set filter 2\n");
    if (mcp2515->setFilter(MCP2515::RXF3, false, CAN_ID_IGNITION & 0x0701) != MCP2515::ERROR_OK)
        printf("[mcp2515] Failed to set filter 3\n");
    if (mcp2515->setFilter(MCP2515::RXF4, false, CAN_ID_ODOMETER & 0x0701) != MCP2515::ERROR_OK)
        printf("[mcp2515] Failed to set filter 4\n");
    if (mcp2515->setFilter(MCP2515::RXF5, false, CAN_ID_GEAR_LIGHTS & 0x0701) != MCP2515::ERROR_OK)
        printf("[mcp2515] Failed to set filter 5\n");

    return RESULT_OK;
}

int mcp2515_init(bool listen_only) {
    static bool was_disconnected = false;
    static bool is_registered = false;
    static spi_device_handle_t spi_handle;

    if (!is_registered) {
        if (mcp2515_mutex == NULL) {
            mcp2515_mutex = xSemaphoreCreateMutex();
        }
        spi_register_device(&spi_handle, CANBUS_CHIP_SELECT_PIN);
        mcp2515 = new MCP2515(&spi_handle);
        is_registered = true;
    }

    Mcp2515Lock lock;

    if (mcp2515->reset() != MCP2515::ERROR_OK) {
        // Reduce logging
        if (!was_disconnected) {
            printf("[mcp2515] Failed to reset\n");
            was_disconnected = true;
        }
        return RESULT_DISCONNECTED;
    }
    was_disconnected = false;

    if (mcp2515->setBitrate(CAN_500KBPS, MCP_8MHZ) != MCP2515::ERROR_OK)
        printf("[mcp2515] Failed to set bitrate\n");

    if (listen_only) {
        if (mcp2515->setListenOnlyMode() != MCP2515::ERROR_OK)
            printf("[mcp2515] Failed to set setListenOnlyMode\n");
    } else {
        if (mcp2515->setNormalMode() != MCP2515::ERROR_OK)
            printf("[mcp2515] Failed to set setNormalMode\n");
    }

    mcp2515_apply_default_filters();

    if (listen_only) {
        if (mcp2515->setListenOnlyMode() != MCP2515::ERROR_OK)
            printf("[mcp2515] Failed to set setListenOnlyMode\n");
    } else {
        if (mcp2515->setNormalMode() != MCP2515::ERROR_OK)
            printf("[mcp2515] Failed to set setNormalMode\n");
    }

    return RESULT_OK;
}

int mcp2515_read_message(CanMessage *message) {
    Mcp2515Lock lock;
    can_frame frame = {};
    MCP2515::ERROR result = mcp2515->readMessage(&frame);

    if (result == MCP2515::ERROR_NOMSG) {
        mcp2515->clearERRIF();
        mcp2515->clearMERR();
        return RESULT_EMPTY;
    }
    if (result != MCP2515::ERROR_OK) {
        mcp2515->clearERRIF();
        mcp2515->clearMERR();
        printf("CAN readMessage error = ");
        switch (result) {
            case MCP2515::ERROR_FAIL:
                printf("ERROR_FAIL");
                break;
            case MCP2515::ERROR_ALLTXBUSY:
                printf("ERROR_ALLTX");
                break;
            case MCP2515::ERROR_FAILINIT:
                printf("ERROR_FAILI");
                break;
            case MCP2515::ERROR_FAILTX:
                printf("ERROR_FAILT");
                break;
            default:
                printf("%i", result);
        }
        printf("\n");
        return RESULT_FAILED;
    }
    message->id = frame.can_id;
    message->length = frame.can_dlc;
    memcpy(message->data, frame.data, 8);
    return RESULT_OK;
}

int mcp2515_send_message(const CanMessage *message) {
    Mcp2515Lock lock;
    struct can_frame frame = {
        .can_id = message->id,
        .can_dlc = message->length,
        .data = {0, 0, 0, 0, 0, 0, 0, 0}
    };
    memcpy(frame.data, message->data, message->length);

    if (mcp2515->sendMessage(&frame) != MCP2515::ERROR_OK) {
        return RESULT_FAILED;
    }
    return RESULT_OK;
}

int mcp2515_set_diag_filter(uint32_t rx_id) {
    Mcp2515Lock lock;
    if (!mcp2515) return RESULT_FAILED;

    if (rx_id != 0) {
        if (mcp2515->setFilterMask(MCP2515::MASK0, false, 0x07ff) != MCP2515::ERROR_OK)
            return RESULT_FAILED;
        if (mcp2515->setFilterMask(MCP2515::MASK1, false, 0x07ff) != MCP2515::ERROR_OK)
            return RESULT_FAILED;
        const MCP2515::RXF filters[] = {
            MCP2515::RXF0, MCP2515::RXF1, MCP2515::RXF2,
            MCP2515::RXF3, MCP2515::RXF4, MCP2515::RXF5
        };
        for (int i = 0; i < 6; i++) {
            if (mcp2515->setFilter(filters[i], false, rx_id) != MCP2515::ERROR_OK) {
                return RESULT_FAILED;
            }
        }
    } else {
        mcp2515_apply_default_filters();
    }

    mcp2515->clearRXnOVRFlags();
    mcp2515->clearInterrupts();

    if (mcp2515->setNormalMode() != MCP2515::ERROR_OK) {
        return RESULT_FAILED;
    }
    return RESULT_OK;
}

uint8_t mcp2515_get_mode() {
    Mcp2515Lock lock;
    return mcp2515->getMode();
}

uint8_t mcp2515_get_config3() {
    Mcp2515Lock lock;
    return mcp2515->getConfig3();
}
