//
// Created by samuel on 31-7-22.
//

#include <driver/i2c.h>
#include <nvs.h>
#include <nvs_flash.h>
#include "mpu9250.h"
#include "../config.h"
#include "../utils.h"
#include "../return_codes.h"


#define MPU9250_REGISTER_SELF_TEST_X_GYRO 0x00
#define MPU9250_REGISTER_SELF_TEST_Y_GYRO 0x01
#define MPU9250_REGISTER_SELF_TEST_Z_GYRO 0x02
#define MPU9250_REGISTER_SELF_TEST_X_ACCEL 0x0D
#define MPU9250_REGISTER_SELF_TEST_Y_ACCEL 0x0E
#define MPU9250_REGISTER_SELF_TEST_Z_ACCEL 0x0F
#define MPU9250_REGISTER_XG_OFFSET_H 0x13
#define MPU9250_REGISTER_XG_OFFSET_L 0x14
#define MPU9250_REGISTER_YG_OFFSET_H 0x15
#define MPU9250_REGISTER_YG_OFFSET_L 0x16
#define MPU9250_REGISTER_ZG_OFFSET_H 0x17
#define MPU9250_REGISTER_ZG_OFFSET_L 0x18
#define MPU9250_REGISTER_SMPLRT_DIV 0x19
#define MPU9250_REGISTER_CONFIG 0x1A
#define MPU9250_REGISTER_GYRO_CONFIG 0x1B
#define MPU9250_REGISTER_ACCEL_CONFIG 0x1C
#define MPU9250_REGISTER_ACCEL_CONFIG2 0x1D
#define MPU9250_REGISTER_LP_ACCEL_ODR 0x1E
#define MPU9250_REGISTER_WOM_THR 0x1F
#define MPU9250_REGISTER_FIFO_EN 0x23
#define MPU9250_REGISTER_I2C_MST_CTRL 0x24
#define MPU9250_REGISTER_INT_PIN_CFG 0x37

#define MPU9250_REGISTER_ACCEL_XOUT_H 0x3B
#define MPU9250_REGISTER_ACCEL_XOUT_L 0x3C
#define MPU9250_REGISTER_ACCEL_YOUT_H 0x3D
#define MPU9250_REGISTER_ACCEL_YOUT_L 0x3E
#define MPU9250_REGISTER_ACCEL_ZOUT_H 0x3F
#define MPU9250_REGISTER_ACCEL_ZOUT_L 0x40
#define MPU9250_REGISTER_TEMP_OUT_H 0x41
#define MPU9250_REGISTER_TEMP_OUT_L 0x42
#define MPU9250_REGISTER_GYRO_XOUT_H 0x43
#define MPU9250_REGISTER_GYRO_XOUT_L 0x44
#define MPU9250_REGISTER_GYRO_YOUT_H 0x45
#define MPU9250_REGISTER_GYRO_YOUT_L 0x46
#define MPU9250_REGISTER_GYRO_ZOUT_H 0x47
#define MPU9250_REGISTER_GYRO_ZOUT_L 0x48

#define MPU9250_REGISTER_USER_CTRL 0x6A
#define MPU9250_REGISTER_PWR_MGMT_1 0x6B
#define MPU9250_REGISTER_PWR_MGMT_2 0x6C
#define MPU9250_REGISTER_FIFO_COUNTH 0x72
#define MPU9250_REGISTER_FIFO_COUNTL 0x73
#define MPU9250_REGISTER_FIFO_R_W 0x74
#define MPU9250_REGISTER_WHO_AM_I 0x75

#define MPU9250_REGISTER_XA_OFFSET_H 0x77
#define MPU9250_REGISTER_XA_OFFSET_L 0x78
#define MPU9250_REGISTER_YA_OFFSET_H 0x7A
#define MPU9250_REGISTER_YA_OFFSET_L 0x7B
#define MPU9250_REGISTER_ZA_OFFSET_H 0x7D
#define MPU9250_REGISTER_ZA_OFFSET_L 0x7E

#define AK8963_REGISTER_WIA 0x00
#define AK8963_REGISTER_INFO 0x01
#define AK8963_REGISTER_ST1 0x02
#define AK8963_REGISTER_HXL 0x03
#define AK8963_REGISTER_HXH 0x04
#define AK8963_REGISTER_HYL 0x05
#define AK8963_REGISTER_HYH 0x06
#define AK8963_REGISTER_HZL 0x07
#define AK8963_REGISTER_HZH 0x08
#define AK8963_REGISTER_ST2 0x09
#define AK8963_REGISTER_CNTL 0x0A
#define AK8963_REGISTER_RSV 0x0B
#define AK8963_REGISTER_ASTC 0x0C
#define AK8963_REGISTER_TS1 0x0D
#define AK8963_REGISTER_TS2 0x0E
#define AK8963_REGISTER_I2CDIS 0x0F
#define AK8963_REGISTER_ASAX 0x10
#define AK8963_REGISTER_ASAY 0x11
#define AK8963_REGISTER_ASAZ 0x12

#define MPU9250_NVS_NAMESPACE "motion"
#define MPU9250_NVS_KEY_CALIBRATION "calibration"
#define MPU9250_NVS_KEY_COMPASS_CAL "compass_cal"
#define MPU9250_CALIBRATION_VERSION 1

typedef struct {
    uint32_t version;
    Vector3 bias;
    Vector3 forward;
} MotionCalibrationNvsData;

typedef struct {
    uint32_t version;
    Vector3 offset;
} CompassCalibrationNvsData;

static bool mpu9250_ensure_nvs_init() {
    static bool initialized = false;
    if (initialized) return true;

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        if (nvs_flash_erase() != ESP_OK) return false;
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        printf("[mpu9250] NVS init failed: 0x%03x %s\n", err, esp_err_to_name(err));
        return false;
    }

    initialized = true;
    return true;
}

bool mpu9250_load_calibration(State *state) {
    if (!mpu9250_ensure_nvs_init()) return false;

    nvs_handle_t handle;
    esp_err_t err = nvs_open(MPU9250_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) return false;

    MotionCalibrationNvsData data = {0};
    size_t size = sizeof(data);
    err = nvs_get_blob(handle, MPU9250_NVS_KEY_CALIBRATION, &data, &size);
    nvs_close(handle);

    if (err != ESP_OK || size != sizeof(data) || data.version != MPU9250_CALIBRATION_VERSION) {
        return false;
    }

    state->motion.bias = data.bias;
    state->motion.forward = data.forward;
    printf("[mpu9250] Loaded calibration from NVS: bias=(%.3f, %.3f, %.3f), fwd=(%.3f, %.3f, %.3f)\n",
           data.bias.x, data.bias.y, data.bias.z,
           data.forward.x, data.forward.y, data.forward.z);
    return true;
}

bool mpu9250_save_calibration(const State *state) {
    if (!mpu9250_ensure_nvs_init()) return false;

    nvs_handle_t handle;
    esp_err_t err = nvs_open(MPU9250_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        printf("[mpu9250] NVS open failed: 0x%03x %s\n", err, esp_err_to_name(err));
        return false;
    }

    MotionCalibrationNvsData data = {
        .version = MPU9250_CALIBRATION_VERSION,
        .bias = state->motion.bias,
        .forward = state->motion.forward,
    };

    err = nvs_set_blob(handle, MPU9250_NVS_KEY_CALIBRATION, &data, sizeof(data));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        printf("[mpu9250] NVS save failed: 0x%03x %s\n", err, esp_err_to_name(err));
        return false;
    }

    printf("[mpu9250] Saved calibration to NVS: bias=(%.3f, %.3f, %.3f), fwd=(%.3f, %.3f, %.3f)\n",
           data.bias.x, data.bias.y, data.bias.z,
           data.forward.x, data.forward.y, data.forward.z);
    return true;
}

bool mpu9250_load_compass_calibration(State *state) {
    if (!mpu9250_ensure_nvs_init()) return false;

    nvs_handle_t handle;
    esp_err_t err = nvs_open(MPU9250_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) return false;

    CompassCalibrationNvsData data = {0};
    size_t size = sizeof(data);
    err = nvs_get_blob(handle, MPU9250_NVS_KEY_COMPASS_CAL, &data, &size);
    nvs_close(handle);

    if (err != ESP_OK || size != sizeof(data) || data.version != MPU9250_CALIBRATION_VERSION) {
        return false;
    }

    state->motion.compass_offset = data.offset;
    printf("[mpu9250] Loaded compass calibration from NVS: offset=(%.1f, %.1f, %.1f)\n",
           data.offset.x, data.offset.y, data.offset.z);
    return true;
}

bool mpu9250_save_compass_calibration(const State *state) {
    if (!mpu9250_ensure_nvs_init()) return false;

    nvs_handle_t handle;
    esp_err_t err = nvs_open(MPU9250_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        printf("[mpu9250] NVS open failed: 0x%03x %s\n", err, esp_err_to_name(err));
        return false;
    }

    CompassCalibrationNvsData data = {
        .version = MPU9250_CALIBRATION_VERSION,
        .offset = state->motion.compass_offset,
    };

    err = nvs_set_blob(handle, MPU9250_NVS_KEY_COMPASS_CAL, &data, sizeof(data));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        printf("[mpu9250] NVS compass save failed: 0x%03x %s\n", err, esp_err_to_name(err));
        return false;
    }

    printf("[mpu9250] Saved compass calibration to NVS: offset=(%.1f, %.1f, %.1f)\n",
           data.offset.x, data.offset.y, data.offset.z);
    return true;
}

int request_register(uint8_t address, uint8_t reg) {
    i2c_cmd_handle_t command = i2c_cmd_link_create();
    i2c_master_start(command);
    i2c_master_write_byte(command, (address << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(command, reg, true);
    i2c_master_stop(command);

    esp_err_t result = i2c_master_cmd_begin(MAIN_I2C_PORT, command, I2C_TIMEOUT_MS / portTICK_PERIOD_MS);
    i2c_cmd_link_delete(command);
    if (result != ESP_OK) {
        printf("[mpu9250] I2C request register transmission failed: 0x%03x %s\n", result, esp_err_to_name(result));

        if (result == ESP_ERR_TIMEOUT) return RESULT_DISCONNECTED;
        return RESULT_FAILED;
    }
    return RESULT_OK;
}

int mpu9250_set_register(uint8_t reg, uint8_t data) {
    i2c_cmd_handle_t command = i2c_cmd_link_create();
    i2c_master_start(command);
    i2c_master_write_byte(command, (MOTION_SENSOR_I2C_ADDRESS << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(command, reg, true);
    i2c_master_write_byte(command, data, true);
    i2c_master_stop(command);

    esp_err_t result = i2c_master_cmd_begin(MAIN_I2C_PORT, command, I2C_TIMEOUT_MS / portTICK_PERIOD_MS);
    i2c_cmd_link_delete(command);

    if (result != ESP_OK) {
        printf("[mpu9250] I2C set register transmission failed: 0x%03x %s\n", result, esp_err_to_name(result));
        if (result == ESP_ERR_TIMEOUT) return RESULT_DISCONNECTED;
        return RESULT_FAILED;
    }
    return RESULT_OK;
}

int mpu9250_get_whois() {
    if (request_register(MOTION_SENSOR_I2C_ADDRESS, MPU9250_REGISTER_WHO_AM_I) != RESULT_OK) return -1;

    uint8_t data = 0;
    i2c_cmd_handle_t command = i2c_cmd_link_create();
    i2c_master_start(command);
    i2c_master_write_byte(command, (MOTION_SENSOR_I2C_ADDRESS << 1) | I2C_MASTER_READ, true);
    i2c_master_read_byte(command, &data, I2C_MASTER_NACK);
    i2c_master_stop(command);

    esp_err_t result = i2c_master_cmd_begin(MAIN_I2C_PORT, command, I2C_TIMEOUT_MS / portTICK_PERIOD_MS);
    i2c_cmd_link_delete(command);

    if (result != ESP_OK) {
        printf("[mpu9250] I2C whois init transmission failed: 0x%03x %s\n", result, esp_err_to_name(result));
        return -1;
    }
    return data;
}

void mpu9250_read_motion(State *state) {
    if (request_register(MOTION_SENSOR_I2C_ADDRESS, MPU9250_REGISTER_ACCEL_XOUT_H) != RESULT_OK) return;

    uint8_t accel_data[6];
    uint8_t temperature_data[2];
    uint8_t gyro_data[6];
    i2c_cmd_handle_t command = i2c_cmd_link_create();
    i2c_master_start(command);
    i2c_master_write_byte(command, (MOTION_SENSOR_I2C_ADDRESS << 1) | I2C_MASTER_READ, true);
    i2c_master_read(command, accel_data, sizeof(accel_data), I2C_MASTER_ACK);
    i2c_master_read(command, temperature_data, sizeof(temperature_data), I2C_MASTER_ACK);
    i2c_master_read(command, gyro_data, sizeof(gyro_data), I2C_MASTER_LAST_NACK);

    i2c_master_stop(command);
    esp_err_t result = i2c_master_cmd_begin(MAIN_I2C_PORT, command, I2C_TIMEOUT_MS / portTICK_PERIOD_MS);
    i2c_cmd_link_delete(command);

    if (result != ESP_OK) {
        printf("[mpu9250] I2C motion read transmission failed: 0x%03x %s\n", result, esp_err_to_name(result));
        return;
    }

    state->motion.raw_accel.x = state->motion.raw_accel.x * 0.9 + 0.1 *
                                ((int16_t) ((accel_data[0] << 8) | accel_data[1]) / 32768.0 * 4);
    state->motion.raw_accel.y = state->motion.raw_accel.y * 0.9 + 0.1 *
                                ((int16_t) ((accel_data[2] << 8) | accel_data[3]) / 32768.0 * 4);
    state->motion.raw_accel.z = state->motion.raw_accel.z * 0.9 + 0.1 *
                                ((int16_t) ((accel_data[4] << 8) | accel_data[5]) / 32768.0 * 4);

    Vector3 accel_rotated = state->motion.raw_accel;
    rotate_vector(state->motion.rotation_matrix, &accel_rotated);
    state->motion.accel_x = accel_rotated.x;
    state->motion.accel_y = accel_rotated.y;
    state->motion.accel_z = accel_rotated.z;
    cartesian_to_spherical_vectors(accel_rotated, &state->motion.accel);

    state->motion.raw_gyro.x = state->motion.raw_gyro.x * 0.9 + 0.1 *
                               ((int16_t) ((gyro_data[0] << 8) | gyro_data[1]) / 32768.0 * 500);
    state->motion.raw_gyro.y = state->motion.raw_gyro.y * 0.9 + 0.1 *
                               ((int16_t) ((gyro_data[2] << 8) | gyro_data[3]) / 32768.0 * 500);
    state->motion.raw_gyro.z = state->motion.raw_gyro.z * 0.9 + 0.1 *
                               ((int16_t) ((gyro_data[4] << 8) | gyro_data[5]) / 32768.0 * 500);

    Vector3 gyro_rotated = state->motion.raw_gyro;
    rotate_vector(state->motion.rotation_matrix, &gyro_rotated);
    state->motion.gyro_x = gyro_rotated.x;
    state->motion.gyro_y = gyro_rotated.y;
    state->motion.gyro_z = gyro_rotated.z;
    cartesian_to_spherical_vectors(gyro_rotated, &state->motion.gyro);

    double temperature = (int16_t) ((temperature_data[0] << 8) | temperature_data[1]) * 0.15;
    temperature = (temperature - MOTION_SENSOR_ROOM_TEMPERATURE_OFFSET) / MOTION_SENSOR_TEMPERATURE_SENSITIVITY + 21.0;
    state->motion.temperature = state->motion.temperature * 0.9 + 0.1 * temperature;
}

void mpu9250_read_compass(State *state) {
    if (!state->motion.has_compass) return;

    if (request_register(COMPASS_SENSOR_I2C_ADDRESS, AK8963_REGISTER_ST1) != RESULT_OK) return;

    uint8_t status1;
    uint8_t data[6];
    uint8_t status2;

    i2c_cmd_handle_t command = i2c_cmd_link_create();
    i2c_master_start(command);
    i2c_master_write_byte(command, (COMPASS_SENSOR_I2C_ADDRESS << 1) | I2C_MASTER_READ, true);
    i2c_master_read_byte(command, &status1, I2C_MASTER_ACK);
    i2c_master_read(command, data, sizeof(data), I2C_MASTER_ACK);
    i2c_master_read_byte(command, &status2, I2C_MASTER_LAST_NACK);

    i2c_master_stop(command);
    esp_err_t result = i2c_master_cmd_begin(MAIN_I2C_PORT, command, I2C_TIMEOUT_MS / portTICK_PERIOD_MS);
    i2c_cmd_link_delete(command);

    if (result != ESP_OK) {
        printf("[mpu9250] I2C compass read transmission failed: 0x%03x %s\n", result, esp_err_to_name(result));
        return;
    }

    // Check for Magnetic sensor overflow: data is not correct
    if (status2 & 0x08) {
        printf("[mpu9250] Magnetic sensor overflow exception\n");
        state->motion.raw_compass = (Vector3) {0, 0, 0};
    } else {
        double reading_x = ((int16_t) (data[0] | (data[1] << 8))) / 32768.0 * 4912;
        double reading_y = ((int16_t) (data[2] | (data[3] << 8))) / 32768.0 * 4912;
        double reading_z = ((int16_t) (data[4] | (data[5] << 8))) / 32768.0 * 4912;

        state->motion.raw_compass.x = state->motion.raw_compass.x * 0.9 + 0.1 * reading_x;
        state->motion.raw_compass.y = state->motion.raw_compass.y * 0.9 + 0.1 * reading_y;
        state->motion.raw_compass.z = state->motion.raw_compass.z * 0.9 + 0.1 * reading_z;
    }

    double cx = state->motion.raw_compass.x - state->motion.compass_offset.x;
    double cy = state->motion.raw_compass.y - state->motion.compass_offset.y;
    double cz = state->motion.raw_compass.z - state->motion.compass_offset.z;

    // Align AK8963 magnetometer axes to MPU9250 accel/gyro axes (X_m=Y_a, Y_m=X_a, Z_m=-Z_a)
    Vector3 compass_rotated = {
        .x = cy,
        .y = cx,
        .z = -cz,
    };
    rotate_vector(state->motion.rotation_matrix, &compass_rotated);
    state->motion.compass_x = compass_rotated.x;
    state->motion.compass_y = compass_rotated.y;
    state->motion.compass_z = compass_rotated.z;
    cartesian_to_spherical_vectors(compass_rotated, &state->motion.compass);
}

void mpu9250_read(State *state) {
    static int64_t last_read_time = 0;
    static int64_t last_init_time = 0;

    if (esp_timer_get_time_ms() < last_read_time + MOTION_SENSOR_READ_INTERVAL_MS) return;
    last_read_time = esp_timer_get_time_ms();

    if (!state->motion.connected) {
        if (esp_timer_get_time_ms() > last_init_time + 3000) {
            last_init_time = esp_timer_get_time_ms();
            mpu9250_init(state);
        }
        return;
    }

    if (mpu9250_get_whois() == -1) {
        state->motion.connected = false;
        last_init_time = esp_timer_get_time_ms();
        return;
    }
    state->motion.connected = true;

    mpu9250_read_motion(state);
    mpu9250_read_compass(state);
}

int mpu9250_init_compass(MotionState *state) {
    int device_id = mpu9250_get_whois();
    state->has_compass = device_id == 0x73;

    if (!state->has_compass) return RESULT_OK;

    i2c_cmd_handle_t command = i2c_cmd_link_create();
    i2c_master_start(command);
    i2c_master_write_byte(command, (COMPASS_SENSOR_I2C_ADDRESS << 1) | I2C_MASTER_WRITE, true);

    i2c_master_write_byte(command, AK8963_REGISTER_CNTL, true);
    i2c_master_write_byte(command, 0x16, true); // Set to 16-bit and 100 Hz continuous mode

    i2c_master_stop(command);
    esp_err_t result = i2c_master_cmd_begin(MAIN_I2C_PORT, command, I2C_TIMEOUT_MS / portTICK_PERIOD_MS);
    i2c_cmd_link_delete(command);

    delay_ms(20);

    if (result != ESP_OK) {
        printf("[mpu9250] I2C compass init transmission failed: 0x%03x %s\n", result, esp_err_to_name(result));
        return RESULT_FAILED;
    }
    return RESULT_OK;
}

int mpu9250_init_motion() {
    // Reset chip
    if (mpu9250_set_register(MPU9250_REGISTER_PWR_MGMT_1, 0x80) != RESULT_OK) return RESULT_FAILED;

    int result = RESULT_OK;
    delay_ms(100);
    result |= mpu9250_set_register(MPU9250_REGISTER_PWR_MGMT_1, 0x00); // Wake-up chip
    delay_ms(50);
    result |= mpu9250_set_register(MPU9250_REGISTER_PWR_MGMT_1, 0x01); // Auto select clock
    delay_ms(50);

    result |= mpu9250_set_register(MPU9250_REGISTER_CONFIG,
                                   0x03);                                    // Set bandwidth of gyro and temp to 41/42 Hz
    result |= mpu9250_set_register(MPU9250_REGISTER_SMPLRT_DIV, 4);          // Set sample rate to 200 Hz
    result |= mpu9250_set_register(MPU9250_REGISTER_GYRO_CONFIG, 0x01 << 3); // Set sensitivity to +/-500 dps
    result |= mpu9250_set_register(MPU9250_REGISTER_XG_OFFSET_H,
                                   ((int16_t) (GYRO_X_OFFSET * 32768 / 500.0 / -2.0)) >> 8);
    result |= mpu9250_set_register(MPU9250_REGISTER_XG_OFFSET_L, ((int16_t) (GYRO_X_OFFSET * 32768 / 500.0 / -2.0)));
    result |= mpu9250_set_register(MPU9250_REGISTER_YG_OFFSET_H,
                                   ((int16_t) (GYRO_Y_OFFSET * 32768 / 500.0 / -2.0)) >> 8);
    result |= mpu9250_set_register(MPU9250_REGISTER_YG_OFFSET_L, ((int16_t) (GYRO_Y_OFFSET * 32768 / 500.0 / -2.0)));
    result |= mpu9250_set_register(MPU9250_REGISTER_ZG_OFFSET_H,
                                   ((int16_t) (GYRO_Z_OFFSET * 32768 / 500.0 / -2.0)) >> 8);
    result |= mpu9250_set_register(MPU9250_REGISTER_ZG_OFFSET_L, ((int16_t) (GYRO_Z_OFFSET * 32768 / 500.0 / -2.0)));
    result |= mpu9250_set_register(MPU9250_REGISTER_ACCEL_CONFIG, 0x01 << 3); // Set sensitivity to +/- 4g
    result |= mpu9250_set_register(MPU9250_REGISTER_ACCEL_CONFIG2, 0x01);     // Set bandwidth to 184 Hz
    result |= mpu9250_set_register(MPU9250_REGISTER_INT_PIN_CFG, 0x02);       // Enable master/slave bypass

    delay_ms(20);
    return result;
}

void mpu9250_init(State *state) {
    printf("[mpu9250] Initializing...\n");

    if (mpu9250_init_motion() != RESULT_OK
        || mpu9250_init_compass(&state->motion) != RESULT_OK) {
        printf("[mpu9250] Failed to initialize motion\n");
        state->motion.connected = false;
        return;
    }
    state->motion.connected = true;

    mpu9250_load_calibration(state);
    if (!mpu9250_load_compass_calibration(state)) {
        state->motion.compass_offset = (Vector3) {-35.4, 15.4, 32.4};
    }
    compute_rotation_matrix_with_forward(state->motion.rotation_matrix, state->motion.bias, state->motion.forward);

    printf("[mpu9250] Init done\n");
}
