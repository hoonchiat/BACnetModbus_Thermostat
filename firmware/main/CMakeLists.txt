idf_component_register(
    SRCS
        "app_main.cpp"
        "app_fieldbus.cpp"
        "app_control.cpp"
        "app_nvs.cpp"
    INCLUDE_DIRS
        "."
    REQUIRES
        # Local drivers / logic components (shared with the Matter variant):
        sht4x
        rotary_encoder
        button
        thermostat_core
        relays
        ui_oled
        occupancy
        i18n
        # Fieldbus:
        fieldbus_map
        rs485
        modbus_slave
        bacnet_mstp
        # ESP-IDF:
        nvs_flash
)
