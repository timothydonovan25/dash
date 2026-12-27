# Host build: cmake -S host -B build-host -G Ninja && cmake --build build-host && ctest --test-dir build-host
# One library and one test program per package, so that a broken package does not stop the others:
#   cmake --build build-host --target test_rt && build-host/test_rt [name filter]
cmake_minimum_required(VERSION 3.22)
project(dash_host CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
add_compile_options(-Wall -Wextra -Werror -fno-exceptions -fsanitize=address,undefined -fno-sanitize-recover=undefined)
add_link_options(-fsanitize=address,undefined)
find_package(Threads REQUIRED)
enable_testing()

set(C ${CMAKE_SOURCE_DIR}/../components)
file(GLOB core CONFIGURE_DEPENDS ${C}/dash_core/src/*.cpp)
add_library(core STATIC ${core} host_time.cpp)
target_include_directories(core PUBLIC ${C}/dash_core/include ${CMAKE_SOURCE_DIR})
target_link_libraries(core PUBLIC Threads::Threads)

function(add_part name)
  file(GLOB tests CONFIGURE_DEPENDS tests/${name}/*.cpp)
  add_executable(test_${name} test_main.cpp ${tests})
  target_link_libraries(test_${name} core)
  if(NOT "${name}" STREQUAL "core")
    file(GLOB srcs CONFIGURE_DEPENDS ${C}/dash_${name}/src/*.cpp)
    add_library(${name} STATIC ${srcs})
    target_include_directories(${name} PUBLIC ${C}/dash_${name}/src)
    target_link_libraries(${name} PUBLIC core)
    target_link_libraries(test_${name} ${name})
  endif()
  add_test(NAME ${name} COMMAND test_${name})
endfunction()
foreach(p core rt ui data lap ride)
  add_part(${p})
endforeach()

# Complete rides through every logic part at once, from raw sensor values to the features.
file(GLOB full CONFIGURE_DEPENDS tests/full/*.cpp)
add_executable(test_full test_main.cpp ${full})
target_link_libraries(test_full rt lap ride)
add_test(NAME full COMMAND test_full)

# Package B owns host/shots.cpp: the real drawing code writes PNG files.
if(EXISTS ${CMAKE_SOURCE_DIR}/shots.cpp)
  add_executable(shots shots.cpp)
  target_link_libraries(shots ui)
endif()

# Package D owns host/replay.cpp: synthetic GPS rides through the lap code and the ride log.
if(EXISTS ${CMAKE_SOURCE_DIR}/replay.cpp)
  add_executable(replay replay.cpp)
  target_link_libraries(replay lap data)
endif()
