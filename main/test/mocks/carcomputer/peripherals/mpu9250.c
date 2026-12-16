//
// Created by samuel on 31-7-22.
//

#include "mpu9250.h"

static bool mock_nvs_has_calibration = false;
static Vector3 mock_nvs_bias = {0};
static Vector3 mock_nvs_forward = {0};
static bool mock_nvs_has_compass_calibration = false;
static Vector3 mock_nvs_compass_offset = {0};

void mpu9250_mock_reset_nvs() {
    mock_nvs_has_calibration = false;
    mock_nvs_bias = (Vector3) {0, 0, 0};
    mock_nvs_forward = (Vector3) {0, 0, 0};
    mock_nvs_has_compass_calibration = false;
    mock_nvs_compass_offset = (Vector3) {0, 0, 0};
}

void mpu9250_read(State *state) {
    if (!state->motion.connected) return;

    Vector3 accel_rotated = state->motion.raw_accel;
    rotate_vector(state->motion.rotation_matrix, &accel_rotated);
    state->motion.accel_x = accel_rotated.x;
    state->motion.accel_y = accel_rotated.y;
    state->motion.accel_z = accel_rotated.z;
    cartesian_to_spherical_vectors(accel_rotated, &state->motion.accel);

    Vector3 gyro_rotated = state->motion.raw_gyro;
    rotate_vector(state->motion.rotation_matrix, &gyro_rotated);
    state->motion.gyro_x = gyro_rotated.x;
    state->motion.gyro_y = gyro_rotated.y;
    state->motion.gyro_z = gyro_rotated.z;
    cartesian_to_spherical_vectors(gyro_rotated, &state->motion.gyro);

    if (!state->motion.has_compass) return;

    double cx = state->motion.raw_compass.x - state->motion.compass_offset.x;
    double cy = state->motion.raw_compass.y - state->motion.compass_offset.y;
    double cz = state->motion.raw_compass.z - state->motion.compass_offset.z;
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

void mpu9250_init(State *state) {
    state->motion.connected = true;
    mpu9250_load_calibration(state);
    mpu9250_load_compass_calibration(state);
    compute_rotation_matrix_with_forward(state->motion.rotation_matrix, state->motion.bias, state->motion.forward);
}

bool mpu9250_load_calibration(State *state) {
    if (!mock_nvs_has_calibration) return false;
    state->motion.bias = mock_nvs_bias;
    state->motion.forward = mock_nvs_forward;
    return true;
}

bool mpu9250_save_calibration(const State *state) {
    mock_nvs_has_calibration = true;
    mock_nvs_bias = state->motion.bias;
    mock_nvs_forward = state->motion.forward;
    return true;
}

bool mpu9250_load_compass_calibration(State *state) {
    if (!mock_nvs_has_compass_calibration) return false;
    state->motion.compass_offset = mock_nvs_compass_offset;
    return true;
}

bool mpu9250_save_compass_calibration(const State *state) {
    mock_nvs_has_compass_calibration = true;
    mock_nvs_compass_offset = state->motion.compass_offset;
    return true;
}