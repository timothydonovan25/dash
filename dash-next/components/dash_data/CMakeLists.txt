# src/ is plain C++ (host and target), hw/ needs ESP-IDF. After adding a file: idf.py reconfigure.
file(GLOB srcs src/*.cpp hw/*.cpp)
# No code names espcoredump, but without it here the image is built without crash dumps
idf_component_register(SRCS ${srcs} PRIV_INCLUDE_DIRS src
    PRIV_REQUIRES dash_core dash_rt dash_ui esp_driver_uart esp_driver_gpio esp_driver_tsens esp_driver_usb_serial_jtag esp_adc fatfs nvs_flash esp_app_format espcoredump esp_psram esp_timer)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)
