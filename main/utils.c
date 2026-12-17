//
// Created by samuel on 17-7-22.
//

#include <stdarg.h>
#include <stdio.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#ifdef ESP_PLATFORM
#include <esp_log.h>
#endif
#include "utils.h"
#include "error_codes.h"

int64_t esp_timer_get_time_ms() {
    return esp_timer_get_time() / 1000;
}

void delay_ms(unsigned long ms) {
    vTaskDelay(pdMS_TO_TICKS(ms));
}

void utils_reboot(State *state) {
    state->boot.is_rebooting = true;
}

uint8_t starts_with(const char *source, const char *needle) {
    if (strlen(source) < strlen(needle)) return false;
    return strncmp(needle, source, strlen(needle)) == 0;
}

void string_char_replace(char *source, char needle, char replacement) {
    for (int i = 0; i < strlen(source); i++) {
        if (source[i] != needle) continue;
        source[i] = replacement;
    }
}

void string_char_remove(char **source, char needle) {
    if (source == NULL || *source == NULL) return;
    char *src = *source;
    char *dst = *source;
    while (*src != '\0') {
        if (*src != needle) {
            *dst++ = *src;
        }
        src++;
    }
    *dst = '\0';
}

void string_strip_char(char **input, const char needle) {
    int length = (int) strlen(*input);

    // Strip all trailing \n character from last_message:
    for (int j = length - 1; j >= 0; j--) {
        if ((*input)[j] == needle) {
            (*input)[j] = '\0';
        } else {
            break;
        }
    }

    // Strip all preceding \n characters from last_message:
    for (int j = 0; j < length; j++) {
        if ((*input)[j] == needle) {
            for (int k = j; k < length; k++) {
                (*input)[k] = (*input)[k + 1];
            }
            length--;
            (*input)[length] = '\0';
        } else {
            break;
        }
    }
}

void string_escape(const char *input, char **destination) {
    if (input == NULL || destination == NULL) return;
    size_t escaped_size = 0;
    size_t input_size = strlen(input);
    *destination = malloc(input_size + 1);
    if (*destination == NULL) return;

    for (int i = 0; i < input_size; i++) {
        if (input[i] == '"') {
            char *new_ptr = realloc(*destination, input_size + escaped_size + 2);
            if (new_ptr == NULL) {
                (*destination)[i + escaped_size] = '\0';
                return;
            }
            *destination = new_ptr;
            (*destination)[i + escaped_size] = '\\';
            escaped_size++;
        }
        (*destination)[i + escaped_size] = input[i];
    }
    (*destination)[input_size + escaped_size] = '\0';
}

#ifdef ESP_PLATFORM
static portMUX_TYPE error_log_mux = portMUX_INITIALIZER_UNLOCKED;
#endif
static State *g_error_log_state = NULL;

static const char *error_code_to_string(uint32_t error_code) {
    switch (error_code) {
        case ERROR_PEDAL_DISCONNECTED:
            return "ERROR_PEDAL_DISCONNECTED";
        case ERROR_SPI_FAILED:
            return "ERROR_SPI_FAILED";
        case ERROR_CRASH_NO_ICE:
            return "ERROR_CRASH_NO_ICE";
        case ERROR_GPS_TIMEOUT:
            return "ERROR_GPS_TIMEOUT";
        case ERROR_SMS_FAILED:
            return "ERROR_SMS_FAILED";
        case ERROR_SD_FULL:
            return "ERROR_SD_FULL";
        case ERROR_CRASH_DETECTED:
            return "ERROR_CRASH_DETECTED";
        case ERROR_CAR_DISCONNECTED:
            return "ERROR_CAR_DISCONNECTED";
        default:
            return "unknown";
    }
}

static void error_log_append(State *state, const char *msg) {
    if (state == NULL || msg == NULL || msg[0] == '\0') return;

    char clean[ERROR_LOG_TEXT_MAX_LEN];
    size_t j = 0;
    for (size_t i = 0; msg[i] != '\0' && j < ERROR_LOG_TEXT_MAX_LEN - 1; i++) {
        char c = msg[i];
        if (c == '\n' || c == '\r') continue;
        clean[j++] = c;
    }
    clean[j] = '\0';
    if (j == 0) return;

    uint32_t now_sec = (uint32_t) (esp_timer_get_time_ms() / 1000);

#ifdef ESP_PLATFORM
    taskENTER_CRITICAL(&error_log_mux);
#endif
    ErrorLogState *log = &state->error_log;
    if (log->count > 0) {
        uint8_t last_idx = (log->head + ERROR_LOG_MAX_ENTRIES - 1) % ERROR_LOG_MAX_ENTRIES;
        ErrorLogEntry *last = &log->entries[last_idx];
        if (strncmp(last->text, clean, ERROR_LOG_TEXT_MAX_LEN) == 0) {
            if (last->count < UINT16_MAX) {
                last->count++;
            }
            last->timestamp_sec = now_sec;
            log->has_unread = true;
#ifdef ESP_PLATFORM
            taskEXIT_CRITICAL(&error_log_mux);
#endif
            return;
        }
    }

    ErrorLogEntry *slot = &log->entries[log->head];
    slot->timestamp_sec = now_sec;
    slot->count = 1;
    strncpy(slot->text, clean, ERROR_LOG_TEXT_MAX_LEN - 1);
    slot->text[ERROR_LOG_TEXT_MAX_LEN - 1] = '\0';

    log->head = (log->head + 1) % ERROR_LOG_MAX_ENTRIES;
    if (log->count < ERROR_LOG_MAX_ENTRIES) {
        log->count++;
    }
    log->has_unread = true;
#ifdef ESP_PLATFORM
    taskEXIT_CRITICAL(&error_log_mux);
#endif
}

void error_log_add(State *state, const char *fmt, ...) {
    if (state == NULL || fmt == NULL) return;
    char buf[ERROR_LOG_TEXT_MAX_LEN];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    printf("[Error] %s\n", buf);
    error_log_append(state, buf);
}

void error_log_clear(State *state) {
    if (state == NULL) return;
#ifdef ESP_PLATFORM
    taskENTER_CRITICAL(&error_log_mux);
#endif
    state->error_log.head = 0;
    state->error_log.count = 0;
    state->error_log.scroll_index = 0;
    state->error_log.has_unread = false;
#ifdef ESP_PLATFORM
    taskEXIT_CRITICAL(&error_log_mux);
#endif
}

#ifdef ESP_PLATFORM
static int error_log_idf_vprintf(const char *fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    int ret = vprintf(fmt, args);

    if (g_error_log_state != NULL) {
        char buf[96];
        vsnprintf(buf, sizeof(buf), fmt, copy);
        const char *p = buf;
        if (p[0] == '\033' && p[1] == '[') {
            const char *m = strchr(p, 'm');
            if (m != NULL) p = m + 1;
        }
        if (p[0] == 'E' && p[1] == ' ' && p[2] == '(') {
            const char *paren = strchr(p, ')');
            if (paren != NULL && paren[1] == ' ') {
                p = paren + 2;
            }
            char clean[ERROR_LOG_TEXT_MAX_LEN];
            size_t j = 0;
            for (; *p != '\0' && j < sizeof(clean) - 1; p++) {
                if (*p == '\033') break;
                if (*p == '\n' || *p == '\r') continue;
                clean[j++] = *p;
            }
            clean[j] = '\0';
            error_log_append(g_error_log_state, clean);
        }
    }
    va_end(copy);
    return ret;
}
#endif

void error_log_install_idf_hook(State *state) {
    g_error_log_state = state;
#ifdef ESP_PLATFORM
    esp_log_set_vprintf(error_log_idf_vprintf);
#endif
}

void set_error(State *state, uint32_t error_code) {
    static uint32_t previous_errors = 0;
    uint32_t prev = __atomic_fetch_or(&state->errors, error_code, __ATOMIC_SEQ_CST);
    if ((prev & error_code) != error_code) {
        error_log_append(state, error_code_to_string(error_code));
    }

    if (state->errors != previous_errors) {
        // Only print this once
        printf("Set error code: %s\n", error_code_to_string(error_code));
        previous_errors = state->errors;
    }
}

void reset_error(State *state, uint32_t error_code) {
    __atomic_fetch_and(&state->errors, ~error_code, __ATOMIC_SEQ_CST);
}

void invert_array(const uint8_t *array, uint8_t *output_array, int length) {
    for (int i = 0; i < length; i++) {
        output_array[i] = array[length - i - 1];
    }
}

void convert_to_base_26(uint32_t input, char *output, size_t max_length) {
    if (output == NULL || max_length == 0) return;
    memset(output, '\0', max_length);

    uint32_t temp = input;
    size_t i = 0;

    while (temp > 0 && i < max_length - 1) {
        uint32_t digit_value = temp % 26;
        temp = temp / 26;
        // Start char at ascii A
        output[i++] = (char) (digit_value + 65);
    }
    output[i] = '\0';
}

double scale(double value, double min, double max) {
    double difference = max - min;
    return min + difference * value;
}

void debug_state(const State *state) {
    printf("State:\n");

    printf("\tis_booting: %c\n", state->boot.is_booting ? 'y' : 'n');
    printf("\tis_rebooting: %c\n", state->boot.is_rebooting ? 'y' : 'n');
    printf("\tpower_off_count_down_sec: %hd\n", state->power_off_count_down_sec);
    printf("\tlogging_session_id: %lu\n", state->logging_session_id);
    printf("\terrors: %lu\n", state->errors);

    printf("\tmotion:\n");
    printf("\t\tis_connected: %c\n", state->motion.connected ? 'y' : 'n');
    printf("\t\thas_compass: %c\n", state->motion.has_compass ? 'y' : 'n');

    printf("\tcar:\n");
    printf("\t\tis_connected: %c\n", state->car.is_connected ? 'y' : 'n');
    printf("\t\tis_controller_connected: %c\n", state->car.is_controller_connected ? 'y' : 'n');
    printf("\t\tis_braking: %c\n", state->car.is_braking ? 'y' : 'n');
    printf("\t\tis_ignition_on: %c\n", state->car.is_ignition_on ? 'y' : 'n');
    printf("\t\tis_in_reverse: %c\n", state->car.is_in_reverse ? 'y' : 'n');
    printf("\t\tspeed: %lf\n", state->car.speed);
    printf("\t\trpm: %lf\n", state->car.rpm);
    printf("\t\trpm_raw: %hu\n", state->car.rpm_raw);
    printf("\t\tlast_can_message_time: %lld\n", state->car.last_can_message_time);
    printf("\t\todometer_start: %lu\n", state->car.odometer_start);
    printf("\t\todometer: %lu\n", state->car.odometer);
    printf("\t\testimated_gear: %d\n", state->car.estimated_gear);
    printf("\t\tgas_pedal_connected: %c\n", state->car.gas_pedal_connected ? 'y' : 'n');
    printf("\t\tgas_pedal_0_min_value_volts: %lf\n", state->car.gas_pedal_0_min_value_volts);
    printf("\t\tgas_pedal_1_min_value_volts: %lf\n", state->car.gas_pedal_1_min_value_volts);
    printf("\t\tgas_pedal_0_max_value_volts: %lf\n", state->car.gas_pedal_0_max_value_volts);
    printf("\t\tgas_pedal_1_max_value_volts: %lf\n", state->car.gas_pedal_1_max_value_volts);
    printf("\t\tgas_pedal: %lf\n", state->car.gas_pedal);
    printf("\t\tgas_pedal_0_volts: %lf\n", state->car.gas_pedal_0_volts);
    printf("\t\tgas_pedal_1_volts: %lf\n", state->car.gas_pedal_1_volts);
    printf("\t\tis_drivers_door_locked: %c\n", state->car.is_drivers_door_locked ? 'y' : 'n');
    printf("\t\tis_other_doors_locked: %c\n", state->car.is_other_doors_locked ? 'y' : 'n');
    printf("\t\tis_blower_on: %c\n", state->car.is_blower_on ? 'y' : 'n');
    printf("\t\tis_locked: %c\n", state->car.is_locked ? 'y' : 'n');

    printf("\tcruise_control:\n");
    printf("\t\tenabled: %c\n", state->speed_control.cruise_control.enabled ? 'y' : 'n');
    printf("\t\ttarget_speed: %lf\n", state->speed_control.cruise_control.target_speed);
    printf("\t\tvirtual_gas_pedal: %lf\n", state->speed_control.virtual_gas_pedal);
    printf("\t\tinitial_control_value: %lf\n", state->speed_control.cruise_control.initial_control_value);
    printf("\t\tcontrol_value: %lf\n", state->speed_control.cruise_control.control_value);
    printf("\t\tpidKp: %lf\n", state->speed_control.cruise_control.pidKp);
    printf("\t\tpidKi: %lf\n", state->speed_control.cruise_control.pidKi);
    printf("\t\tpidKd: %lf\n", state->speed_control.cruise_control.pidKd);
}

void wdt_feed(int max_timeout_ms) {
    static int64_t last_fed_core0 = 0;
    static int64_t last_fed_core1 = 0;

    int64_t *last_fed = xPortGetCoreID() == 0 ? &last_fed_core0 : &last_fed_core1;

    // Check time against the max timeout minus a safety margin to not make it absolutely last minute
    if (*last_fed != 0 && esp_timer_get_time_ms() < *last_fed + max(100, max_timeout_ms - 1000)) return;
    *last_fed = esp_timer_get_time_ms();
    vTaskDelay(1);
}

void format_time(int64_t milliseconds, char *output_string) {
    unsigned long total_seconds = milliseconds / 1000;
    unsigned long hours = total_seconds / 3600;
    uint8_t minutes = (total_seconds - hours * 3600) / 60;
    uint8_t seconds = total_seconds - hours * 3600 - minutes * 60;
    sprintf(output_string, "%s%lu:%02u:%02u", hours == 0 ? " " : "", hours, minutes, seconds);
}

void format_time_h_mm(int64_t milliseconds, char *output_string) {
    unsigned long total_seconds = milliseconds / 1000;
    unsigned long total_minutes = (unsigned long) round((double) total_seconds / 60);
    unsigned long hours = total_minutes / 60;
    uint8_t minutes = total_minutes - hours * 60;
    sprintf(output_string, "%lu:%02u", hours, minutes);
}

double random_d() {
    return rand() / (RAND_MAX + 1.0);
}
