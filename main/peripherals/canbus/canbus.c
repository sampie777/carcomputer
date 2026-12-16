//
// Created by samuel on 19-7-22.
//

#include "../../config.h"
#include "canbus.h"
#include "mcp2515_wrapper.h"
#include "../../return_codes.h"
#include "../../utils.h"
#include "can_definitions.h"
#include <stdint.h>
#include <string.h>
#include <driver/gpio.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#define DTC_SETTLE_MS 30
#define DTC_TIMEOUT_MS 300
#define DTC_ISOTP_BUF_SIZE 64

void print_can_message(const CanMessage *message) {
    printf("CAN id=%lu [ ", message->id);
    for (int i = 0; i < message->length; i++) {
        printf("%02x ", message->data[i]);
    }
    printf("]\n");
}

void handle_speed_and_brake_message(State *state, CanMessage *message) {
    if (message->length != CAN_LENGTH_SPEED_AND_BRAKE) {
        return;
    }

    int value = message->data[0] << 8 | message->data[1];
    state->car.speed = state->car.speed * 0.5 + 0.5 * value / CAN_SPEED_CALIBRATION;

    state->car.is_braking = message->data[6] & 16;
}

void handle_steering_angle_message(State *state, const CanMessage *message) {
    if (message->length != CAN_LENGTH_STEERING_ANGLE) {
        return;
    }

    uint16_t raw = (uint16_t) ((message->data[0] << 8) | message->data[1]);
    state->car.steering_angle = ((int32_t) raw - CAN_STEERING_ANGLE_OFFSET) / CAN_STEERING_ANGLE_CALIBRATION;
}

void handle_rpm_message(State *state, CanMessage *message) {
    if (message->length != CAN_LENGTH_RPM) {
        return;
    }

    state->car.rpm_raw = (uint16_t) (state->car.rpm_raw * 0.5 + 0.5 * (message->data[0] << 8 | message->data[1]));
    state->car.rpm = state->car.rpm_raw / CAN_RPM_CALIBRATION;
}

void handle_ignition_message(State *state, CanMessage *message) {
    if (message->length != CAN_LENGTH_IGNITION) {
        return;
    }

    // The next bit is only set/available when the ignition is on. Otherwise, it will always be 0.
    if (state->car.is_ignition_on) {
        state->car.is_seatbelt_on = !((message->data[0] >> CAN_IGNITION_DRIVERS_SEATBELT_BIT) & 1);
    }

    int value = message->data[4] << 8 | message->data[5];
    state->car.speed = state->car.speed * 0.5 + 0.5 * value / CAN_SPEED_CALIBRATION;
}

void handle_odometer_message(State *state, CanMessage *message) {
    if (message->length != CAN_LENGTH_ODOMETER) {
        return;
    }

    state->car.odometer = (uint32_t) message->data[1] << 16
                          | (uint32_t) message->data[2] << 8
                          | message->data[3];

    if (state->car.odometer_start == 0) {
        state->car.odometer_start = state->car.odometer;
    }

    // The next bit is only set/available when the ignition is on. Otherwise, it will always be 0.
    if (state->car.is_ignition_on) {
        state->car.is_parking_brake_on = (message->data[0] >> CAN_ODOMETER_PARKING_BRAKE_BIT) & 1;
    }
}

void handle_door_lock_message(State *state, const CanMessage *message) {
    if (message->length != CAN_LENGTH_DOOR_LOCKS) {
        return;
    }

    state->car.is_blower_on = (message->data[1] >> CAN_DOOR_LOCKS_BLOWER_BIT) & 1;
    state->car.is_drivers_door_locked = (message->data[5] >> CAN_DOOR_LOCKS_DRIVER_DOOR_STATUS_BIT) & 1;
    state->car.is_other_doors_locked = (message->data[5] >> CAN_DOOR_LOCKS_OTHER_DOORS_STATUS_BIT) & 1;
}

void handle_gear_and_lights_message(State *state, const CanMessage *message) {
    if (message->length != CAN_LENGTH_GEAR_LIGHTS) {
        return;
    }

    state->car.is_ignition_on = !((message->data[6] >> CAN_GEAR_LIGHTS_IGNITION_BIT) & 1);
    state->car.is_in_reverse = (message->data[6] >> CAN_GEAR_LIGHTS_REVERSE_BIT) & 1;
    state->car.is_locked = (message->data[2] >> CAN_GEAR_LIGHTS_IS_LOCKED_BIT) & 1;
}

static uint8_t dtc_isotp_buf[DTC_ISOTP_BUF_SIZE];
static uint16_t dtc_isotp_expected = 0;
static uint16_t dtc_isotp_received = 0;

static void dtc_isotp_reset(void) {
    dtc_isotp_expected = 0;
    dtc_isotp_received = 0;
}

static void dtc_send_frame(unsigned long id, const uint8_t data[CAN_LENGTH_BCM_DIAG]) {
    CanMessage message = {
        .id = id,
        .length = CAN_LENGTH_BCM_DIAG,
    };
    memcpy(message.data, data, CAN_LENGTH_BCM_DIAG);
    printf("[DTC] TX 0x%03lx [ ", message.id);
    for (int i = 0; i < message.length; i++) printf("%02x ", message.data[i]);
    printf("]\n");
    canbus_send(&message);
}

static void dtc_finish(State *state, DtcReadStep final_step) {
    mcp2515_set_diag_filter(0);
    dtc_isotp_reset();
    state->dtc_read.step = final_step;
}

static void dtc_format_code(uint8_t hi, uint8_t lo, char out[6]) {
    static const char prefixes[4] = {'P', 'C', 'B', 'U'};
    snprintf(out, 6, "%c%u%X%X%X",
             prefixes[(hi >> 6) & 0x03],
             (hi >> 4) & 0x03,
             hi & 0x0F,
             (lo >> 4) & 0x0F,
             lo & 0x0F);
}

static void dtc_add_entry(DtcReadState *dtc, char source, uint8_t hi, uint8_t lo, const char *suffix) {
    if (hi == 0x00 && lo == 0x00) return;

    char code[6];
    dtc_format_code(hi, lo, code);
    printf("[DTC] Found %c:%s%s (raw %02x%02x)\n", source, code, suffix, hi, lo);

    if (source == 'E') dtc->ecm_count++;
    else dtc->bcm_count++;

    if (dtc->entry_count >= DTC_MAX_ENTRIES) return;
    snprintf(dtc->entries[dtc->entry_count].label,
             sizeof(dtc->entries[dtc->entry_count].label),
             "%c:%s%s", source, code, suffix);
    dtc->entry_count++;
}

static void dtc_start_bcm_phase(State *state) {
    dtc_isotp_reset();
    if (mcp2515_set_diag_filter(CAN_ID_BCM_DIAG_RES) != RESULT_OK) {
        dtc_finish(state, DtcReadStep_Failed);
        return;
    }
    state->dtc_read.step = DtcReadStep_BcmWaitReady;
    state->dtc_read.step_start_time = esp_timer_get_time_ms();
}

static void dtc_decode_obd_payload(DtcReadState *dtc, const uint8_t *buf, uint16_t len, bool is_pending) {
    if (len < 2) return;
    uint16_t offset = 2;
    uint16_t count = buf[1];
    // Handle both ISO 15765-4 (SID + count + pairs) and count-less (SID + pairs) formats
    if (len >= 3 && (2 + count * 2) != len && ((len - 1) % 2) == 0) {
        offset = 1;
        count = (len - 1) / 2;
    }
    const char *suffix = is_pending ? "(P)" : "";
    for (uint16_t i = 0; i < count && (offset + i * 2 + 1) < len; i++) {
        dtc_add_entry(dtc, 'E', buf[offset + i * 2], buf[offset + i * 2 + 1], suffix);
    }
}

static void dtc_decode_bcm_payload(DtcReadState *dtc, const uint8_t *buf, uint16_t len) {
    if (len < 2) return;
    uint16_t count = buf[1];
    for (uint16_t i = 0; i < count && (2 + i * 3 + 2) < len; i++) {
        uint8_t hi = buf[2 + i * 3];
        uint8_t lo = buf[2 + i * 3 + 1];
        uint8_t status = buf[2 + i * 3 + 2];
        printf("[DTC] BCM status byte for %02x%02x: 0x%02x\n", hi, lo, status);
        dtc_add_entry(dtc, 'B', hi, lo, "");
    }
}

static void dtc_handle_complete_payload(State *state, const uint8_t *buf, uint16_t len) {
    DtcReadState *dtc = &state->dtc_read;
    if (len == 0) return;

    if (dtc->step == DtcReadStep_EcmStored) {
        dtc->ecm_responded = true;
        if (buf[0] == 0x43) {
            dtc_decode_obd_payload(dtc, buf, len, false);
        }
        dtc_isotp_reset();
        const uint8_t mode07[CAN_LENGTH_BCM_DIAG] = {0x01, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        dtc_send_frame(CAN_ID_OBD_REQ, mode07);
        dtc->step = DtcReadStep_EcmPending;
        dtc->step_start_time = esp_timer_get_time_ms();
        return;
    }

    if (dtc->step == DtcReadStep_EcmPending) {
        dtc->ecm_responded = true;
        if (buf[0] == 0x47) {
            dtc_decode_obd_payload(dtc, buf, len, true);
        }
        dtc_start_bcm_phase(state);
        return;
    }

    if (dtc->step == DtcReadStep_BcmSession) {
        if (buf[0] != 0x50) {
            dtc_finish(state, DtcReadStep_Done);
            return;
        }
        dtc->bcm_responded = true;
        dtc_isotp_reset();
        const uint8_t read17[CAN_LENGTH_BCM_DIAG] = {0x03, 0x17, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00};
        dtc_send_frame(CAN_ID_BCM_DIAG_REQ, read17);
        dtc->step = DtcReadStep_BcmRead17;
        dtc->step_start_time = esp_timer_get_time_ms();
        return;
    }

    if (dtc->step == DtcReadStep_BcmRead17) {
        if (buf[0] == 0x57) {
            dtc_decode_bcm_payload(dtc, buf, len);
            dtc_finish(state, DtcReadStep_Done);
            return;
        }
        // Fallback: 3-byte ReadDTC with group 0xFFFF
        dtc_isotp_reset();
        const uint8_t read17_ff[CAN_LENGTH_BCM_DIAG] = {0x03, 0x17, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00};
        dtc_send_frame(CAN_ID_BCM_DIAG_REQ, read17_ff);
        dtc->step = DtcReadStep_BcmRead18;
        dtc->step_start_time = esp_timer_get_time_ms();
        return;
    }

    if (dtc->step == DtcReadStep_BcmRead18) {
        if (buf[0] == 0x57) {
            dtc_decode_bcm_payload(dtc, buf, len);
        }
        dtc_finish(state, DtcReadStep_Done);
    }
}

static void handle_dtc_response(State *state, const CanMessage *message) {
    DtcReadState *dtc = &state->dtc_read;
    if (dtc->step != DtcReadStep_EcmStored
        && dtc->step != DtcReadStep_EcmPending
        && dtc->step != DtcReadStep_BcmSession
        && dtc->step != DtcReadStep_BcmRead17
        && dtc->step != DtcReadStep_BcmRead18) {
        return;
    }

    printf("[DTC] RX 0x%03lx [ ", message->id);
    for (int i = 0; i < message->length; i++) printf("%02x ", message->data[i]);
    printf("]\n");

    if (message->length < 2) return;
    uint8_t pci = message->data[0] & 0xF0;

    if (pci == 0x00) {
        uint8_t sf_len = message->data[0] & 0x0F;
        if (sf_len > 7) sf_len = 7;
        memcpy(dtc_isotp_buf, &message->data[1], sf_len);
        dtc_handle_complete_payload(state, dtc_isotp_buf, sf_len);
        return;
    }

    if (pci == 0x10) {
        dtc_isotp_expected = (uint16_t) (((message->data[0] & 0x0F) << 8) | message->data[1]);
        if (dtc_isotp_expected > DTC_ISOTP_BUF_SIZE) dtc_isotp_expected = DTC_ISOTP_BUF_SIZE;
        uint16_t copy_len = dtc_isotp_expected < 6 ? dtc_isotp_expected : 6;
        memcpy(dtc_isotp_buf, &message->data[2], copy_len);
        dtc_isotp_received = copy_len;

        unsigned long fc_id = (message->id == CAN_ID_OBD_RES) ? CAN_ID_OBD_REQ : CAN_ID_BCM_DIAG_REQ;
        const uint8_t fc[CAN_LENGTH_BCM_DIAG] = {0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        dtc_send_frame(fc_id, fc);
        dtc->step_start_time = esp_timer_get_time_ms();
        return;
    }

    if (pci == 0x20 && dtc_isotp_expected > 0) {
        uint16_t remaining = dtc_isotp_expected - dtc_isotp_received;
        uint16_t copy_len = remaining < 7 ? remaining : 7;
        memcpy(dtc_isotp_buf + dtc_isotp_received, &message->data[1], copy_len);
        dtc_isotp_received += copy_len;
        dtc->step_start_time = esp_timer_get_time_ms();

        if (dtc_isotp_received >= dtc_isotp_expected) {
            uint16_t total = dtc_isotp_expected;
            dtc_isotp_reset();
            dtc_handle_complete_payload(state, dtc_isotp_buf, total);
        }
    }
}

static void dtc_read_step(State *state) {
    DtcReadState *dtc = &state->dtc_read;
    if (dtc->step == DtcReadStep_Idle
        || dtc->step == DtcReadStep_Done
        || dtc->step == DtcReadStep_Failed) {
        return;
    }

    int64_t elapsed = esp_timer_get_time_ms() - dtc->step_start_time;

    if (dtc->step == DtcReadStep_EcmWaitReady) {
        if (elapsed < DTC_SETTLE_MS) return;
        dtc_isotp_reset();
        const uint8_t mode03[CAN_LENGTH_BCM_DIAG] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        dtc_send_frame(CAN_ID_OBD_REQ, mode03);
        dtc->step = DtcReadStep_EcmStored;
        dtc->step_start_time = esp_timer_get_time_ms();
        return;
    }

    if (dtc->step == DtcReadStep_BcmWaitReady) {
        if (elapsed < DTC_SETTLE_MS) return;
        dtc_isotp_reset();
        const uint8_t session[CAN_LENGTH_BCM_DIAG] = {0x02, 0x10, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00};
        dtc_send_frame(CAN_ID_BCM_DIAG_REQ, session);
        dtc->step = DtcReadStep_BcmSession;
        dtc->step_start_time = esp_timer_get_time_ms();
        return;
    }

    if (elapsed < DTC_TIMEOUT_MS) return;

    if (dtc->step == DtcReadStep_EcmStored || dtc->step == DtcReadStep_EcmPending) {
        printf("[DTC] ECM timeout on step %d\n", dtc->step);
        dtc_start_bcm_phase(state);
        return;
    }

    if (dtc->step == DtcReadStep_BcmRead17) {
        dtc_isotp_reset();
        const uint8_t read17_ff[CAN_LENGTH_BCM_DIAG] = {0x03, 0x17, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00};
        dtc_send_frame(CAN_ID_BCM_DIAG_REQ, read17_ff);
        dtc->step = DtcReadStep_BcmRead18;
        dtc->step_start_time = esp_timer_get_time_ms();
        return;
    }

    printf("[DTC] BCM timeout on step %d\n", dtc->step);
    dtc_finish(state, DtcReadStep_Done);
}

int message_available() {
    // If CAN_INT pin is low, read receive buffer
    return !gpio_get_level(CANBUS_INTERRUPT_PIN);
}

int read_message(CanMessage *message) {
    return mcp2515_read_message(message);
}

void handle_message(State *state, CanMessage *message) {
    switch (message->id) {
        case CAN_ID_STEERING_ANGLE:
            handle_steering_angle_message(state, message);
            break;
        case CAN_ID_RPM:
            handle_rpm_message(state, message);
            break;
        case CAN_ID_IGNITION:
            handle_ignition_message(state, message);
            break;
        case CAN_ID_SPEED_AND_BRAKE:
            handle_speed_and_brake_message(state, message);
            break;
        case CAN_ID_ODOMETER:
            handle_odometer_message(state, message);
            break;
        case CAN_ID_DOOR_LOCKS:
            handle_door_lock_message(state, message);
            break;
        case CAN_ID_GEAR_LIGHTS:
            handle_gear_and_lights_message(state, message);
            break;
        case CAN_ID_OBD_RES:
        case CAN_ID_BCM_DIAG_RES:
            handle_dtc_response(state, message);
            break;
        default:
            return;
    }
    state->car.last_can_message_time = esp_timer_get_time_ms();
}

// TEMP CAN sniffer: log engine/telemetry IDs at most every 500 ms when payload changes
static void sniff_engine_telemetry(const CanMessage *message) {
    switch (message->id) {
        case 0x181:
        case 0x1f9:
        case 0x2de:
        case 0x35d:
        case 0x500:
        case 0x511:
        case 0x551:
        case 0x625:
            break;
        default:
            return;
    }

    typedef struct {
        unsigned long id;
        uint8_t length;
        uint8_t data[8];
        int64_t last_print_ms;
    } SniffEntry;

    static SniffEntry entries[16];
    static int entry_count = 0;

    int64_t now = esp_timer_get_time_ms();
    SniffEntry *entry = NULL;
    for (int i = 0; i < entry_count; i++) {
        if (entries[i].id == message->id) {
            entry = &entries[i];
            break;
        }
    }

    bool changed = false;
    if (!entry) {
        if (entry_count >= 16) return;
        entry = &entries[entry_count++];
        entry->id = message->id;
        entry->last_print_ms = 0;
        changed = true;
    } else if (entry->length != message->length || memcmp(entry->data, message->data, message->length) != 0) {
        changed = true;
    }

    if (!changed || (entry->last_print_ms != 0 && now - entry->last_print_ms < 500)) {
        return;
    }

    entry->length = message->length;
    memcpy(entry->data, message->data, message->length);
    entry->last_print_ms = now;

    printf("[CAN eng] 0x%03lx [%u]: ", message->id, message->length);
    for (int i = 0; i < message->length; i++) {
        printf("%02x ", message->data[i]);
    }
    printf("\n");
}

void canbus_check_messages(State *state) {
    for (int i = 0; i < 32 && message_available(); i++) {
        CanMessage message = {};
        int result = read_message(&message);
        if (result == RESULT_EMPTY) break;
        if (result != RESULT_OK) continue;

        sniff_engine_telemetry(&message);
        handle_message(state, &message);

        if (i >= 31) printf("Too much CAN messages to handle.\n");
    }
    dtc_read_step(state);
}

int canbus_send(const CanMessage *message) {
    return mcp2515_send_message(message);
}

void canbus_init() {
    printf("[CAN] Initializing CAN bus...\n");

    gpio_set_direction(CANBUS_INTERRUPT_PIN, GPIO_MODE_INPUT);
    if (mcp2515_init(false) != RESULT_OK) return;

    printf("[CAN] Init done\n");
}

void canbus_check_controller_connection(State *state) {
    static int64_t last_check_time = 0;
    if (esp_timer_get_time_ms() < last_check_time + CAR_CAN_CONTROLLER_CHECK_INTERVAL) return;
    last_check_time = esp_timer_get_time_ms();

    uint8_t config3 = mcp2515_get_config3();
    state->car.is_controller_connected = (config3 >> 3) == 0x10; // Check certain bits we know will be constant

    if (state->car.is_controller_connected) return;
    canbus_init();
}

int canbus_generate_speed_and_brake_message(double speed, bool is_braking, bool is_ignition_on) {
    int raw_speed = (int) (speed * CAN_SPEED_CALIBRATION);
    CanMessage message = {
        .id = CAN_ID_SPEED_AND_BRAKE,
        .length = CAN_LENGTH_SPEED_AND_BRAKE,
        .data = {
            raw_speed >> 8,
            raw_speed & 0xff,
            is_ignition_on ? 0xff : 0x00,
            is_ignition_on ? 0xff : 0x00,
            0x40,
            0x00,
            is_braking ? 0x14 : 0x04,
            0x00
        }
    };
    return canbus_send(&message);
}

int canbus_generate_rpm_message(double rpm, double pedal) {
    int raw_rpm = (int) (rpm * CAN_RPM_CALIBRATION);
    CanMessage message = {
        .id = CAN_ID_RPM,
        .length = CAN_LENGTH_RPM,
        .data = {
            raw_rpm >> 8,
            raw_rpm & 0xff,
            0x29,
            (int) (pedal / (224.0 / 255)),
            pedal > 0 ? 0x50 : 0x4f,
            0x20,
            0x00,
            0x00
        }
    };
    return canbus_send(&message);
}

int canbus_generate_seatbelt_message(double speed, bool is_seatbelt_on, bool is_ignition_on) {
    int raw_speed = (int) (speed * CAN_SPEED_CALIBRATION);
    CanMessage message = {
        .id = CAN_ID_IGNITION,
        .length = CAN_LENGTH_IGNITION,
        .data = {
            is_seatbelt_on ? 0x02 : 0x00,
            0x00,
            0x00,
            0x00,
            raw_speed >> 8,
            raw_speed & 0xff,
            0x00,
            is_ignition_on ? 0x21 : 0x01,
        }
    };
    return canbus_send(&message);
}

int canbus_send_bcm_output_control(uint8_t lid, uint8_t control_param, uint8_t option) {
    const CanMessage session_msg = {
        .id = CAN_ID_BCM_DIAG_REQ,
        .length = CAN_LENGTH_BCM_DIAG,
        .data = {0x02, 0x10, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00}
    };
    const CanMessage control_msg = {
        .id = CAN_ID_BCM_DIAG_REQ,
        .length = CAN_LENGTH_BCM_DIAG,
        .data = {0x04, 0x30, lid, control_param, option, 0x00, 0x00, 0x00}
    };

    printf("BCM output control 0x%02x (0x%02x 0x%02x)... ", lid, control_param, option);
    // MCP2515 may flag MLOA on arbitration loss even though it auto-retransmits; wait briefly for session open.
    canbus_send(&session_msg);
    vTaskDelay(pdMS_TO_TICKS(30));
    int result = canbus_send(&control_msg);
    if (result != RESULT_OK) printf("failed");
    printf("\n");
    return result;
}

int canbus_send_bcm_action(BcmActionsScreenOptions action) {
    switch (action) {
        case ScreenBcmActionsOptions_LockAllDoors:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_LOCK_ALL_DOORS, CAN_BCM_DIAG_CTRL_PERMANENT, 0x01);
        case ScreenBcmActionsOptions_LockOtherDoors:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_LOCK_OTHER_DOORS, CAN_BCM_DIAG_CTRL_PERMANENT, 0x01);
        case ScreenBcmActionsOptions_OpenBoot:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_OPEN_BOOT, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_RearHeater:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_REAR_HEATER, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_Beep1:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_BEEP_1, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_TripleBeep:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_TRIPLE_BEEP, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_Beep2:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_BEEP_2, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_RightBlinker:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_RIGHT_BLINKER, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_Daylights:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_DAYLIGHTS, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_Headlights:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_HEADLIGHTS, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_RearFog:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_REAR_FOG, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_FrontWipers:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_FRONT_WIPERS, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_RearWiper:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_REAR_WIPER, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_KeyLight:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_KEY_LIGHT, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        case ScreenBcmActionsOptions_DoorLight:
            return canbus_send_bcm_output_control(CAN_BCM_DIAG_LID_DOOR_LIGHT, CAN_BCM_DIAG_CTRL_TEMPORARY, 0x01);
        default:
            return RESULT_FAILED;
    }
}

int canbus_send_lock_doors(const State *state, bool lock_doors) {
    (void) state;
    if (!lock_doors) {
        printf("Unlocking doors over CAN is not supported.\n");
        return RESULT_FAILED;
    }
    return canbus_send_bcm_action(ScreenBcmActionsOptions_LockAllDoors);
}

int canbus_send_seatbelt_message(const State *state, bool set_seatbelt_on) {
    printf("Turning seatbelt on... ");
    int result = canbus_generate_seatbelt_message(state->car.speed, set_seatbelt_on, state->car.is_ignition_on);
    if (result != RESULT_OK) printf("failed");
    printf("\n");
    return result;
}

void canbus_dtc_read_start(State *state) {
    memset(&state->dtc_read, 0, sizeof(state->dtc_read));
    dtc_isotp_reset();
    if (mcp2515_set_diag_filter(CAN_ID_OBD_RES) != RESULT_OK) {
        state->dtc_read.step = DtcReadStep_Failed;
        return;
    }
    state->dtc_read.step = DtcReadStep_EcmWaitReady;
    state->dtc_read.step_start_time = esp_timer_get_time_ms();
}

void canbus_dtc_read_stop(State *state) {
    DtcReadStep step = state->dtc_read.step;
    if (step != DtcReadStep_Idle && step != DtcReadStep_Done && step != DtcReadStep_Failed) {
        mcp2515_set_diag_filter(0);
    }
    dtc_isotp_reset();
    state->dtc_read.step = DtcReadStep_Idle;
}
