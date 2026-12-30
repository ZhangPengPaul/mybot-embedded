idf_component_register(
    SRCS "main.cpp" "protocol.c" "studio.c" "rtc.c" "agent_state.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES board board_api agora_rtc aosl esp-wifi-connect
                  esp_http_client esp-tls mbedtls esp_netif esp_wifi nvs_flash
                  espressif__cjson esp_timer esp_hw_support esp_app_format)

include("${CMAKE_CURRENT_LIST_DIR}/studio_endpoint.cmake")
studio_endpoint("${CONFIG_MYBOT_STUDIO_BASE_URL}")
if(STUDIO_BASE STREQUAL "")
    message(STATUS "MyBot API unset. Set MyBot Agent Studio -> HTTPS API base URL in menuconfig before pairing.")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    STUDIO_BASE="${STUDIO_BASE}" STUDIO_NVS="${STUDIO_NVS}")
