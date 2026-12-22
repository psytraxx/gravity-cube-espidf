idf_component_register(
    SRCS "main.c" "bmi160.c" "inmp441.c" "link.c" "listen.c" "ota.c" "telemetry.c" "ws2812.c"
         "core/color.c" "core/fluid.c" "core/frame.c" "core/imu.c" "core/motion.c" "core/bmi160_decode.c"
         "core/panel.c" "core/assembly.c" "core/view.c" "core/link_msg.c"
         "core/mic_level.c" "core/knock.c" "core/turn.c" "core/pair.c" "core/portal.c"
         "core/preset.c" "core/sound.c" "core/palette.c"
    INCLUDE_DIRS "." "core"
    REQUIRES esp_driver_i2s esp_driver_spi esp_rom esp_driver_gpio esp_timer log freertos
             app_update esp_app_format esp_event esp_http_server esp_netif esp_wifi nvs_flash
)
