idf_component_register(
    SRCS "ui_oled.c"
    INCLUDE_DIRS "include"
    REQUIRES i18n
    PRIV_REQUIRES esp_driver_i2c esp_lcd
    # SSD1306/SH1106 are driven directly over the built-in esp_lcd I2C panel-IO
    # (esp_lcd_panel_io.h) — no managed panel-driver component is required.
)
