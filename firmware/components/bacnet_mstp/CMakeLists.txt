idf_component_register(
    SRCS "bacnet_mstp.c"
    INCLUDE_DIRS "include"
    REQUIRES fieldbus_map rs485 bacnet
    # In-house BACnet core (bacnet component) — no third-party stack, Apache-2.0.
)
