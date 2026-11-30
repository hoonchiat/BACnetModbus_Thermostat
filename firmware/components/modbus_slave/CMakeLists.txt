idf_component_register(
    SRCS "modbus_slave.c"
    INCLUDE_DIRS "include"
    REQUIRES fieldbus_map rs485
    PRIV_REQUIRES espressif__esp-modbus esp_driver_uart
    # esp-modbus arrives as a managed component (see main/idf_component.yml):
    #   espressif/esp-modbus  (pin ^1.0.0 — 1.x controller API)
)
