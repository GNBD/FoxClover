# SPDX-License-Identifier: MIT
idf_component_register(SRCS "main.c" "menu.c" "input.c" "pages.c" "time.c" "wifi_ui.c" "lists.c" "keypad.c" "save.c" "webcmd.c" "setup.c" "ui/ui_core.c" "ui/ui_asset.c" "ui/ui_shell.c" "ui/ui_lua.c" "ui/ui_freq.c" "ui/ui_spectrum.c" "ui/ui_dx.c" "ui/ui_home.c" "ui/ui_list.c" "ui/ui_wifi.c" "ui/ui_misc.c" "app_state.c" "board_util.c" "eibi.c" "radio.c" "weather.c" "wifi.c" "web.c" "ui/ui_custom.c" "menu_data.c" "settings_data.c" "splash.c" "version.c" "mod_runtime.c" "ui/ui_runtime.c" "ui/ui_web.c" "ble.c" "net_bridge.c" "flashfs.c" "console.c" "lang.c" "addons.c" "addon_web.c" "lua_mr.c" "ui/ui_files.c" "ui/ui_addons.c" "ui/ui_lang.c" "ui/ui_queue.c" "ui/ui_quick.c" "audio_stream.c" "rf_tone.c" "mic_input.c" "solar.c" "ui/ui_where.c" "ui/ui_theme.c" "ui/ui_bands.c" "ui/ui_error.c" "ui/ui_hidden.c"
                       INCLUDE_DIRS "." "ui"
                       REQUIRES si4732 band display encoder audio storage
                                battery rds esp_adc
                                esp_driver_i2c esp_driver_gpio esp_system
                                esp_wifi esp_netif esp_event esp_pm
                                esp_http_server esp_app_format
                                esp_http_client esp-tls littlefs mbedtls lua
                                 bt esp_driver_usb_serial_jtag espcoredump
                                 minimp3 esp_driver_i2s esp_driver_ledc esp_driver_gptimer esp_driver_tsens)

target_compile_options(__idf_main PRIVATE -Wno-error=format-truncation -Wno-error=format -Wno-error=unused-const-variable)
