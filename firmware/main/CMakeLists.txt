idf_component_register(
    SRC_DIRS "."
    INCLUDE_DIRS "."
    PRIV_REQUIRES core esp_lcd esp_driver_spi esp_driver_i2c esp_driver_i2s esp_driver_gpio
                  esp_driver_pcnt esp_driver_ledc esp_driver_sdmmc sdmmc fatfs nvs_flash esp_timer)
