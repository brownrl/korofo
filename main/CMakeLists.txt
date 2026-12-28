set(H3_DIR "${CMAKE_CURRENT_LIST_DIR}/../vendor/h3")
file(GLOB H3_SOURCES "${H3_DIR}/*.c")
idf_component_register(
    SRCS "frontlight.cpp" "main.cpp" "hardware.cpp" "touch_input.cpp" "https_slot.cpp" "komoot_service.cpp" "loaded_route.cpp" "gpx_overlay.cpp" "map_service.cpp" "map_renderer.cpp" "activity_store.cpp" "activity_service.cpp" "activity_upload_status.cpp" "../vendor/qrcodegen/qrcodegen.c" ${H3_SOURCES}
    INCLUDE_DIRS "." "${CMAKE_CURRENT_LIST_DIR}/../vendor" "${CMAKE_CURRENT_LIST_DIR}/../vendor/qrcodegen"
    PRIV_INCLUDE_DIRS "${H3_DIR}" "${T5_EPDIY_DIR}/examples/demo/main"

    PRIV_REQUIRES epdiy-upstream fatfs esp_driver_ledc esp_driver_gpio esp_driver_spi esp_driver_sdspi
                  esp_driver_i2c esp_driver_uart esp_wifi esp_event esp_netif nvs_flash
                  esp_http_client esp-tls esp_timer esp_rom esp_psram json mbedtls
)
set_source_files_properties(${H3_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wno-error=discarded-qualifiers")
if(KOROFO_EMULATOR)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KOROFO_EMULATOR=1)
endif()
if(KOROFO_INDOOR_TEST)
    if(NOT KOROFO_EMULATOR)
        message(FATAL_ERROR "The indoor test route is only available in the emulator")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "indoor_test.cpp")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KOROFO_INDOOR_TEST=1)
endif()
if(KOROFO_RIDE_TEST)
    if(KOROFO_EMULATOR OR KOROFO_INDOOR_TEST)
        message(FATAL_ERROR "The physical ride test must use the device profile")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KOROFO_RIDE_TEST=1)
endif()
