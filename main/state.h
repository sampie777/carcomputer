//
// Created by samuel on 17-7-22.
//

#ifndef APP_TEMPLATE_STATE_H
#define APP_TEMPLATE_STATE_H

#include <esp_http_client.h>
#include <stdbool.h>
#include "config.h"
#include "peripherals/gpsgsm/definitions.h"
#include "math.h"

typedef enum {
    Screen_Booting,
    Screen_Rebooting,
    Screen_Menu,
    Screen_Speed,
    Screen_Sensors,
    Screen_Actions,
    Screen_ActivateDiagnostics,
    Screen_About,
    Screen_PidConfig,
    Screen_MotionCalibration,
    Screen_CompassCalibration,
    Screen_BcmActions,
    Screen_DtcRead,
    Screen_Settings,
} Screen;

typedef enum {
    ScreenSensors_Fuel,
    ScreenSensors_Engine,
    ScreenSensors_SensorsInputs,
    ScreenSensors_SensorsMotionGraphical,
    ScreenSensors_SensorsMotionValues,
    ScreenSensors_GPS,
    ScreenSensors_AboutCar,
    ScreenSensors_MAX_VALUE,
} SubScreenSensors;

typedef enum {
    ScreenAbout_Trip,
    ScreenAbout_SD,
    ScreenAbout_Errors,
    ScreenAbout_MAX_VALUE,
} SubScreenAbout;

typedef enum {
    SubScreenSpeed_CruiseControl,
    SubScreenSpeed_PedalControl,
    SubScreenSpeed_Graph,
    SubScreenSpeed_MAX_VALUE,
} SubScreenSpeed;

typedef enum {
    SubScreenCruiseControl_Main,
    SubScreenCruiseControl_Graph,
    SubScreenCruiseControl_ETA,
    SubScreenCruiseControl_MAX_VALUE,
} SubScreenCruiseControl;

typedef enum {
    SubScreenPidConfig_Select,
    SubScreenPidConfig_Edit,
    SubScreenPidConfig_MAX_VALUE,
} SubScreenPidConfig;

typedef enum {
    SubScreenSettings_Select,
    SubScreenSettings_Edit,
    SubScreenSettings_MAX_VALUE,
} SubScreenSettings;

typedef struct {
    SubScreenSensors sensors;
    SubScreenAbout about;
    SubScreenSpeed speed;
    SubScreenCruiseControl cruise_control;
    SubScreenPidConfig pid_config;
    SubScreenSettings settings;
} SubScreen;

// This also determines the order in which the options are shown on the display
typedef enum {
    ScreenMenuOption_CruiseControl,
    ScreenMenuOption_Sensors,
    ScreenMenuOption_Actions,
    ScreenMenuOption_Settings,
    ScreenMenuOption_About,
    ScreenMenuOption_MAX_VALUE, ScreenMenuOption_GPS,
} MainMenuScreenOptions;

typedef enum {
    ScreenActionsOptions_ReadDtcs,
    ScreenActionsOptions_BcmActions,
    ScreenActionsOptions_Reboot,
    ScreenActionsOptions_ActivateDiagnostics,
    ScreenActionsOptions_ActivateSim,
    ScreenActionsOptions_LockDoors,
    ScreenActionsOptions_PidConfig,
    ScreenActionsOptions_CalibrateMotion,
    ScreenActionsOptions_CalibrateCompass,
    ScreenActionsOptions_MAX_VALUE,
} ActionsScreenOptions;

typedef enum {
    ScreenBcmActionsOptions_Beep1,
    ScreenBcmActionsOptions_Beep2,
    ScreenBcmActionsOptions_Daylights,
    ScreenBcmActionsOptions_DoorLight,
    ScreenBcmActionsOptions_FrontWipers,
    ScreenBcmActionsOptions_Headlights,
    ScreenBcmActionsOptions_KeyLight,
    ScreenBcmActionsOptions_LockAllDoors,
    ScreenBcmActionsOptions_LockOtherDoors,
    ScreenBcmActionsOptions_OpenBoot,
    ScreenBcmActionsOptions_RearFog,
    ScreenBcmActionsOptions_RearHeater,
    ScreenBcmActionsOptions_RearWiper,
    ScreenBcmActionsOptions_RightBlinker,
    ScreenBcmActionsOptions_TripleBeep,
    ScreenBcmActionsOptions_MAX_VALUE,
} BcmActionsScreenOptions;

typedef enum {
    PidConfigScreenOptionsType_P,
    PidConfigScreenOptionsType_I,
    PidConfigScreenOptionsType_D,
    PidConfigScreenOptionsType_SpeedLimiter,
    PidConfigScreenOptionsType_MAX_VALUE,
} PidConfigScreenOptionsType;

typedef enum {
    PidConfigScreenOptionsEditField_Factor,
    PidConfigScreenOptionsEditField_Apply,
    PidConfigScreenOptionsEditField_MAX_VALUE,
} PidConfigScreenOptionsEditField;

typedef struct {
    PidConfigScreenOptionsType selected_type;
    PidConfigScreenOptionsEditField edit_selection;
    int factor;
    Screen return_screen;
} PidConfigScreenOptions;

typedef enum {
    SettingsScreenOption_FuelCost,
    SettingsScreenOption_PidConfig,
    SettingsScreenOption_MAX_VALUE,
} SettingsScreenOptionsType;

typedef enum {
    SettingsScreenOptionsEditField_Factor,
    SettingsScreenOptionsEditField_Apply,
    SettingsScreenOptionsEditField_MAX_VALUE,
} SettingsScreenOptionsEditField;

typedef struct {
    SettingsScreenOptionsType selected_option;
    SettingsScreenOptionsEditField edit_selection;
    int factor;
} SettingsScreenOptions;


typedef enum {
    GearReverse = -1,
    GearNeutral,
    Gear1,
    Gear2,
    Gear3,
    Gear4,
    Gear5,
} CarGearPosition;

typedef struct {
    Screen current_screen;
    MainMenuScreenOptions menu_option_selection;
    ActionsScreenOptions actions_option_selection;
    BcmActionsScreenOptions bcm_actions_option_selection;
    PidConfigScreenOptions pid_config;
    SettingsScreenOptions settings;
    SubScreen subscreen;
    bool trip_summary_dismissed;
} DisplayState;

#define CRUISE_CONTROL_GRAPH_SIZE DISPLAY_WIDTH

typedef struct {
    int virtual_gas_pedal[CRUISE_CONTROL_GRAPH_SIZE]; // The value will be stored in a int between 0 and 100, to reduce unnecessary memory usage
} CruiseControlGraphState;

typedef enum {
    CruiseControlSpeedLimiterType_Amplified,
    CruiseControlSpeedLimiterType_Proportional,
    CruiseControlSpeedLimiterType_None,
    CruiseControlSpeedLimiterType_MAX_VALUE,
} CruiseControlSpeedLimiterType;

typedef struct {
    bool enabled;
    bool is_steering_adapted;
    double previous_target_speed; // Absolute value in km/h. Used for resetting the CC to the last used target speed after disconnecting or whatever
    double target_speed;          // Absolute value in km/h
    double eta_target_speed;      // Absolute value in km/h
    double initial_control_value; // Relative value between 0.0 and 1.0
    double control_value;         // Relative value between 0.0 and 1.0
    double pidKp;
    double pidKi;
    double pidKd;
    double integral;
    double derivative;
    double error;

    CruiseControlSpeedLimiterType speed_limiter_type;
    CruiseControlGraphState graph;
} CruiseControlState;

typedef struct {
    bool enabled;
    double target_value;
    double previous_value;
} PedalControlState;

typedef struct {
    double virtual_gas_pedal; // Relative value between 0.0 and 1.0
    CruiseControlState cruise_control;
    PedalControlState pedal_control;
} SpeedControlState;

typedef struct {
    double speed;        // Absolute value in km/h
    double acceleration; // Value in m/s2
    double rpm;          // Absolute value in rpm
    uint16_t rpm_raw;
    double steering_angle; // Degrees
    double coolant_temp;   // Degrees Celsius
    double battery_voltage; // Volts
    double fuel_rate_lph;  // Liters per hour
    double fuel_consumption_l100km; // Liters per 100 km
    double fuel_used_liters; // Cumulative trip fuel in liters
    double fuel_level_liters; // Remaining fuel in liters (0x5c5 byte 7)
    double fuel_range_km;  // Estimated range in km (0x2de bytes 6-7)
    double fuel_avg_l100km; // Cluster average consumption in L/100 km (0x2de bytes 3-4)
    uint8_t throttle_raw;  // Raw throttle demand from 0x181 byte 3
    uint8_t engine_load_raw; // Raw engine load from 0x181 byte 4
    int64_t last_can_message_time;
    uint32_t odometer_start;
    uint32_t odometer;
    CarGearPosition estimated_gear;

    bool gas_pedal_connected;
    double gas_pedal_0_min_value_volts; // Absolute value in Volts
    double gas_pedal_1_min_value_volts; // Absolute value in Volts
    double gas_pedal_0_max_value_volts; // Absolute value in Volts
    double gas_pedal_1_max_value_volts; // Absolute value in Volts
    double gas_pedal;                   // Relative value between 0.0 and 1.0
    double gas_pedal_0_volts;           // Current value in absolute Volts
    double gas_pedal_1_volts;           // Current value in absolute Volts

    // Use bit fields to reduce memory usage
    bool is_connected: 1;
    bool is_controller_connected: 1;
    bool is_braking: 1;
    bool is_ignition_on: 1;
    bool is_in_reverse: 1;
    bool is_drivers_door_locked: 1;
    bool is_other_doors_locked: 1;
    bool is_blower_on: 1;
    bool is_ac_on: 1;
    bool is_ac_compressor_on: 1;
    bool is_locked: 1;
    bool is_parking_brake_on: 1;
    bool is_seatbelt_on: 1;

    bool should_be_locked;
} CarState;

typedef enum {
    MotionCalibrationStep_Off = 0,
    MotionCalibrationStep_WaitStationary,
    MotionCalibrationStep_SamplingLevel,
    MotionCalibrationStep_WaitMovement,
    MotionCalibrationStep_SamplingForward,
    MotionCalibrationStep_Done,
} MotionCalibrationStep;

typedef struct {
    MotionCalibrationStep status;
    int64_t step_start_time;
    int64_t step_duration_ms;
    int64_t last_sample_time;
    bool is_in_reverse;
    Vector3 gravity_sum;
    int gravity_samples;
    Vector3 gravity;
    Vector3 forward_sum;
    int forward_samples;
} MotionCalibrationState;

typedef struct {
    bool active;
    bool has_samples;
    Vector3 min;
    Vector3 max;
    Vector3 previous_offset;
} CompassCalibrationState;

typedef struct {
    bool connected;
    bool has_compass;
    Vector3 bias;
    Vector3 forward;
    Vector3 compass_offset;
    double rotation_matrix[3][3];
    Vector3 raw_accel;
    Vector3 raw_gyro;
    Vector3 raw_compass;
    double accel_x;
    double accel_y;
    double accel_z;
    Vector3Spherical accel;
    double gyro_x;
    double gyro_y;
    double gyro_z;
    Vector3Spherical gyro;
    double compass_x;
    double compass_y;
    double compass_z;
    Vector3Spherical compass;
    double temperature;
    MotionCalibrationState calibration;
    CompassCalibrationState compass_calibration;
} MotionState;

typedef struct {
    bool is_connected;
    char filename[SD_PATH_MAX_LENGTH];
} SDState;


typedef struct {
    uint8_t seconds;
    uint8_t minutes;
    uint8_t hours;
    int8_t timezone;
    uint8_t day;
    uint8_t month;
    uint16_t year;
} Time;

typedef struct {
    bool is_gps_on;
    uint8_t quality;
    uint8_t satellites;
    bool is_effective_positioning;
    double latitude;
    double longitude;
    double altitude;     // m
    double ground_speed; // km/h
    double ground_heading;

    Time time;
    int64_t gngga_last_updated;
    int64_t gnrmc_last_updated;
} GpsState;

typedef struct {
    bool is_uploading;
    esp_http_client_method_t request_type;
    int64_t upload_start_time;
    SmsState sms_state;

    Time time;
    enum SimStatus sim_status;
} GsmState;

typedef enum {
    DiagnosticsStep_Off = 0,
    DiagnosticsStep_IgnitionOff,
    DiagnosticsStep_IgnitionOffWait5Sec,
    DiagnosticsStep_IgnitionOn,
    DiagnosticsStep_IgnitionOnWait3Sec,
    DiagnosticsStep_DepressPedal5Times,
    DiagnosticsStep_OnWait7Sec,
    DiagnosticsStep_DepressPedal10Sec,
    DiagnosticsStep_ReleasePedal,
} DiagnosticsStepStatus;

typedef struct {
    DiagnosticsStepStatus status;
    int64_t process_start_time;
    int64_t process_estimated_end_time;
} Diagnostics;

#define DTC_MAX_ENTRIES 16

typedef enum {
    DtcReadStep_Idle = 0,
    DtcReadStep_BcmWaitReady,
    DtcReadStep_BcmSession,
    DtcReadStep_BcmRead17,
    DtcReadStep_BcmRead17Alt,
    DtcReadStep_Done,
    DtcReadStep_Failed,
} DtcReadStep;

typedef struct {
    char label[14];
} DtcEntry;

typedef struct {
    DtcReadStep step;
    int64_t step_start_time;
    bool bcm_responded;
    uint8_t bcm_count;
    DtcEntry entries[DTC_MAX_ENTRIES];
    uint8_t entry_count;
    int scroll_index;
} DtcReadState;

typedef struct {
    int button0;
    int button1;
} ButtonsState;

typedef struct {
    bool is_booting;
    bool is_rebooting;
    int max_progress;
    int progress;
} BootState;

#define ERROR_LOG_MAX_ENTRIES 10
#define ERROR_LOG_TEXT_MAX_LEN 42

typedef struct {
    uint32_t timestamp_sec;
    uint16_t count;
    char text[ERROR_LOG_TEXT_MAX_LEN];
} ErrorLogEntry;

typedef struct {
    ErrorLogEntry entries[ERROR_LOG_MAX_ENTRIES];
    uint8_t head;
    uint8_t count;
    uint8_t scroll_index;
    bool has_unread;
} ErrorLogState;

typedef struct {
    int64_t total_time_ms;
    double distance_km;
    double max_speed;
    double avg_speed;
    double fuel_price_per_liter;
} TripState;

typedef struct {
    int16_t power_off_count_down_sec;
    uint32_t logging_session_id;
    uint32_t errors;
    ErrorLogState error_log;
    char *device_name;
    CarState car;
    TripState trip;
    SpeedControlState speed_control;
    DisplayState display;
    MotionState motion;
    SDState storage;
    GpsState location;
    GsmState gsm;
    A9GState a9g;
    Diagnostics diagnostics;
    DtcReadState dtc_read;
    ButtonsState buttons;
    BootState boot;
} State;

#endif //APP_TEMPLATE_STATE_H
