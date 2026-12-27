file(GLOB srcs src/*.cpp hw/*.cpp)
idf_component_register(SRCS ${srcs} INCLUDE_DIRS include PRIV_REQUIRES esp_timer)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)
