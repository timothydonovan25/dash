idf_component_register(SRCS main.cpp ride_task.cpp PRIV_REQUIRES dash_core dash_rt dash_ui dash_data dash_lap dash_ride esp_system freertos)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)
