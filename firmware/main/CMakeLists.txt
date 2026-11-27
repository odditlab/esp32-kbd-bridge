idf_component_register(SRCS "main.c" "usb_kbd.c" "ble_kbd.c" "status_led.c" "hid_mouse_parser.c" "mouse_relay.c" "esp_hid_gap.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_hid
                       PRIV_REQUIRES nvs_flash usb bt esp_timer esp_driver_gpio)
