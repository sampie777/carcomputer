option(RUN_MY_TESTS "Build and run component tests" OFF)
option(BUILD_SIMULATOR "Build interactive SDL2 car simulator" OFF)

if (RUN_MY_TESTS)
    cmake_minimum_required(VERSION 3.16)
    project(tests C)

    set(CMAKE_C_STANDARD 11)

    add_executable(tests test.c test/utils/csv.c test/utils/bmp.c test/test_cruisecontrol.c test/mocks/idf/esp_timer.c utils.c math.c test/mocks/carcomputer/peripherals/adc.c test/mocks/carcomputer/peripherals/gas_pedal.c control/cruise_control.c control/control.c test/mocks/carcomputer/peripherals/canbus/canbus.c test/mocks/carcomputer/peripherals/mpu9250.c test/mocks/carcomputer/peripherals/settings.c test/mocks/idf/driver/gpio.c peripherals/display/display_screens.c peripherals/display/sh1106.c test/test_display.c test/mocks/carcomputer/peripherals/display/sh1106_i2c.c peripherals/display/display.c test/utils/common.c peripherals/buttons.c control/buttons.c peripherals/gpsgsm/gpsgsm.c test/mocks/carcomputer/peripherals/gpsgsm/a9g.c test/mocks/idf/driver/uart.c peripherals/gpsgsm/utils.c test/mocks/idf/freertos/task.c test/utils/graph.c peripherals/display/screens/cruise_control.c control/speed_control.c
            test/test_cc_settings.c
            test/test_cc_settings.h
            test/test_motion_calibration.c
            test/test_motion_calibration.h
            test/utils/video.c
            test/utils/video.h)

    # Add the directory containing your mock headers
    target_include_directories(tests PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/test/mocks/idf  # Assuming mocks/ is relative to the test CMakeLists.txt
            ${CMAKE_CURRENT_SOURCE_DIR}/test/mocks/carcomputer  # Assuming mocks/ is relative to the test CMakeLists.txt
            # Add other necessary include directories for your project
    )
    set(BUILD_INFO_TARGET tests)

elseif (BUILD_SIMULATOR)
    cmake_minimum_required(VERSION 3.16)
    project(carcomputer_sim C)

    set(CMAKE_C_STANDARD 11)
    list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew" "/usr/local")

    add_executable(carcomputer_sim
            simulator/simulator.c
            utils.c
            math.c
            control/cruise_control.c
            control/control.c
            control/buttons.c
            control/speed_control.c
            peripherals/buttons.c
            peripherals/display/display.c
            peripherals/display/display_screens.c
            peripherals/display/sh1106.c
            peripherals/display/screens/cruise_control.c
            peripherals/gpsgsm/gpsgsm.c
            peripherals/gpsgsm/utils.c
            test/utils/common.c
            test/utils/bmp.c
            test/mocks/idf/esp_timer.c
            test/mocks/idf/driver/gpio.c
            test/mocks/idf/driver/uart.c
            test/mocks/idf/freertos/task.c
            test/mocks/carcomputer/peripherals/adc.c
            test/mocks/carcomputer/peripherals/gas_pedal.c
            test/mocks/carcomputer/peripherals/canbus/canbus.c
            test/mocks/carcomputer/peripherals/mpu9250.c
            test/mocks/carcomputer/peripherals/settings.c
            test/mocks/carcomputer/peripherals/display/sh1106_i2c.c
            test/mocks/carcomputer/peripherals/gpsgsm/a9g.c
    )

    target_include_directories(carcomputer_sim PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/test/mocks/idf
            ${CMAKE_CURRENT_SOURCE_DIR}/test/mocks/carcomputer
    )

    find_package(SDL2 QUIET)
    if (SDL2_FOUND AND TARGET SDL2::SDL2)
        target_link_libraries(carcomputer_sim PRIVATE SDL2::SDL2 m)
        if (TARGET SDL2::SDL2main)
            target_link_libraries(carcomputer_sim PRIVATE SDL2::SDL2main)
        endif ()
    else ()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(SDL2 REQUIRED sdl2)
        target_include_directories(carcomputer_sim PRIVATE ${SDL2_INCLUDE_DIRS})
        target_link_directories(carcomputer_sim PRIVATE ${SDL2_LIBRARY_DIRS})
        target_link_libraries(carcomputer_sim PRIVATE ${SDL2_LIBRARIES} m)
    endif ()

    set(BUILD_INFO_TARGET carcomputer_sim)

else ()
    # Edit following two lines to set component requirements (see docs)
    set(COMPONENT_REQUIRES)
    set(COMPONENT_PRIV_REQUIRES)

    set(COMPONENT_SRCS "main.c tasks/task_primary.c tasks/task_display.c tasks/task_tertiary.c tasks/task_data_logger.c tasks/task_a9g.c utils.c control/control.c control/cruise_control.c connectivity/i2c.c connectivity/spi.c lib/esp32-mcp2515/mcp2515.cpp peripherals/canbus/canbus.c peripherals/gas_pedal.c peripherals/canbus/mcp2515_wrapper.cpp peripherals/buttons.c peripherals/display/display.c peripherals/display/sh1106.c peripherals/display/display_screens.c peripherals/mpu9250.c peripherals/settings.c control/buttons.c peripherals/sd_card.c control/data_logger.c peripherals/gpsgsm/utils.c peripherals/gpsgsm/gpsgsm.c peripherals/gpsgsm/a9g.c peripherals/adc.c math.c peripherals/display/sh1106_i2c.c peripherals/display/screens/cruise_control.c control/speed_control.c")
    set(COMPONENT_ADD_INCLUDEDIRS "")

    register_component()
    set(BUILD_INFO_TARGET ${COMPONENT_LIB})
endif ()

set(BUILD_INFO_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/build_info.h")
if (NOT EXISTS "${BUILD_INFO_HEADER}")
    file(WRITE "${BUILD_INFO_HEADER}" "#ifndef CARCOMPUTER_BUILD_INFO_H\n#define CARCOMPUTER_BUILD_INFO_H\n\n#define APP_BUILD_VERSION \"dev\"\n\n#endif //CARCOMPUTER_BUILD_INFO_H\n")
endif ()

add_custom_target(generate_build_info ALL
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/..
        -DOUTPUT_FILE=${BUILD_INFO_HEADER}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/../cmake/generate_build_info.cmake
)
add_dependencies(${BUILD_INFO_TARGET} generate_build_info)