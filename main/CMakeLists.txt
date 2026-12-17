set(H3_DIR "${CMAKE_CURRENT_LIST_DIR}/../vendor/h3")
file(GLOB H3_SOURCES "${H3_DIR}/*.c")
idf_component_register(
    SRCS "frontlight.cpp" "main.cpp" "hardware.cpp" "touch_input.cpp" "komoot_service.cpp" "loaded_route.cpp" "gpx_overlay.cpp" "map_service.cpp" "map_renderer.cpp" "activity_store.cpp" "activity_service.cpp" ${H3_SOURCES}
    INCLUDE_DIRS "." "${CMAKE_CURRENT_LIST_DIR}/../vendor"
    PRIV_INCLUDE_DIRS "${H3_DIR}" "${T5_EPDIY_DIR}/examples/demo/main"

    PRIV_REQUIRES epdiy-upstream fatfs esp_driver_ledc esp_driver_gpio esp_driver_spi esp_driver_sdspi
                  esp_driver_i2c esp_driver_uart esp_wifi esp_event esp_netif nvs_flash
                  esp_http_client esp-tls esp_timer esp_rom esp_psram json mbedtls
)
set_source_files_properties(${H3_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wno-error=discarded-qualifiers")
if(KOROFO_EMULATOR)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KOROFO_EMULATOR=1)
endif()
