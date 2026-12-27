idf_component_register(SRCS main.cpp PRIV_REQUIRES dash_core dash_rt dash_ui dash_data esp_system freertos)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)
