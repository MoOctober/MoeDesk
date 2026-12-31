idf_component_register(
    SRCS "main.c" "pet_art.c" "pet_lyrics.c" "pet_ai.c" "pet_daily.c" "pet_ui.c"
         "pet_app.c" "pet_settings.c" "pet_net.c" "pet_http.c"
         "pet_rtc.c" "pet_weather.c" "pet_button.c" "pet_battery.c"
         "pet_timesync.c" "pet_sdcard.c" "pet_storage_path.c" "pet_media.c" "pet_office.c" "pet_usb.c" "pet_usb_wire.c" "pet_history.c" "pet_health.c"
    INCLUDE_DIRS "."
    # The web console page is part of the firmware image.
    EMBED_FILES "../console/index.html" "../console/app.js" "../console/style.css" "../console/lyrics.js"
    REQUIRES
        esp_hw_support
        app_update
        esp_driver_usb_serial_jtag
        rlcd
        driver
        esp_adc
        esp_timer
        esp_wifi
        esp_netif
        esp_event
        nvs_flash
        esp_http_server
        esp_http_client
        mbedtls
        json
        sdmmc
        fatfs
        vfs
)
