cmake_minimum_required(VERSION 3.22)
include("${CMAKE_CURRENT_LIST_DIR}/../main/studio_endpoint.cmake")

if(DEFINED INVALID)
    studio_endpoint("${INVALID}")
    return()
endif()

studio_endpoint("")
if(NOT STUDIO_BASE STREQUAL "")
    message(FATAL_ERROR "Unconfigured builds must not contact a service")
endif()

studio_endpoint("https://studio.example.org:8443/api/")
if(NOT STUDIO_BASE STREQUAL "https://studio.example.org:8443/api")
    message(FATAL_ERROR "Trailing slash not normalized")
endif()
set(first "${STUDIO_NVS}")
studio_endpoint("https://studio.example.org:8443/api")
if(NOT first STREQUAL STUDIO_NVS)
    message(FATAL_ERROR "Equivalent API roots must use the same NVS namespace")
endif()
studio_endpoint("https://studio.example.org:8443/other")
if(first STREQUAL STUDIO_NVS)
    message(FATAL_ERROR "Distinct API roots must use separate NVS namespaces")
endif()

string(REPEAT "x" 150 long_path)
foreach(url "http://studio.example.org" "https://" "https://user@studio.example.org/api"
            "https://host:0" "https://host:65536" "https://host/api?key=test"
            "https://host/api#ref" "https://host/../api" "https://host/${long_path}")
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DINVALID=${url}" -P "${CMAKE_CURRENT_LIST_FILE}"
                    RESULT_VARIABLE result ERROR_VARIABLE error)
    if(result EQUAL 0 OR NOT error MATCHES "MYBOT_STUDIO_BASE_URL")
        message(FATAL_ERROR "Expected an invalid endpoint to fail validation: ${url}")
    endif()
endforeach()
message(STATUS "OK: API validation, URL normalization and NVS isolation")
