if(DEFINED IDF_TARGET AND NOT IDF_TARGET STREQUAL "esp32s31")
    message(FATAL_ERROR "Mosaico V1.2 requires esp32s31 and ESP-IDF 6.1 --preview")
endif()
set(IDF_TARGET esp32s31 CACHE STRING "ESP-Mosaico target")
