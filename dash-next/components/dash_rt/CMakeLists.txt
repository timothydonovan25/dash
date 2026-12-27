# src/ is plain C++ (host and target), hw/ needs ESP-IDF. After adding a file: idf.py reconfigure.
file(GLOB srcs src/*.cpp hw/*.cpp)
idf_component_register(SRCS ${srcs} PRIV_INCLUDE_DIRS src
    PRIV_REQUIRES dash_core esp_driver_mcpwm esp_driver_gptimer esp_driver_gpio esp_driver_i2c esp_hal_i2c esp_driver_spi esp_hal_gpspi esp_hal_mcpwm esp_hal_clock esp_timer esp_system esp_rom log
    LDFRAGMENTS linker.lf)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)
