idf_component_register(
    SRCS "bacnet_mstp.c"
    INCLUDE_DIRS "include"
    REQUIRES fieldbus_map rs485
    # bacnet-stack is vendored as a local component in Phase 2 (GPL-2.0-with-
    # linking-exception — see docs/BACNET.md). Add it to REQUIRES once vendored,
    # e.g.  REQUIRES fieldbus_map rs485 bacnet
)
