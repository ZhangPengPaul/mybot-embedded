idf_component_register(
    EMBED_FILES display/companion.bin
    SRCS display/companion.c display/scene.c display/qr/qrcodegen.c board.c camera.c frame.c screen.c mosaico_hardware.c audio/codec_audio.c audio/mosaico_codec_audio.c
         audio/pcm_playback_buffer.c audio/mosaico_local_aec.c
         display/mosaico_co5300_panel.c display/mosaico_cst9220_touch.c
    INCLUDE_DIRS "."
    REQUIRES board_api esp_lcd esp_driver_i2c esp_driver_gpio esp_driver_spi esp_driver_i2s
             esp_driver_ledc esp_codec_dev espressif__esp_lcd_touch_cst9220
    PRIV_REQUIRES espressif__esp_tinyusb esp_psram esp_hal_usb lvgl esp_driver_jpeg esp_driver_cam espressif__esp_video espressif__esp_cam_sensor efuse esp_timer nvs_flash espressif__esp_lcd_co5300 espressif__esp-sr
    REQUIRED_IDF_TARGETS esp32s31)
