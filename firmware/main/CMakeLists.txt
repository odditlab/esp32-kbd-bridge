idf_component_register(SRCS "main.c" "usb_kbd.c" "ble_kbd.c" "status_led.c" "hid_mouse_parser.c" "mouse_relay.c" "esp_hid_gap.c" "display.c" "ui.c" "keymap.c" "slot_config.c" "datetime.c" "wallclock.c" "time_service.c" "ui_widgets.c" "ui_icons_data.c" "ui_time.c" "ui_help.c" "host_typer.c" "keystroke.c" "slot_fallback.c" "host_detect.c" "host_probe.c" "hotkey.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_hid
                       PRIV_REQUIRES nvs_flash usb bt esp_timer esp_driver_gpio esp_lcd esp_driver_spi esp_driver_i2c esp_driver_ledc)
