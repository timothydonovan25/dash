# Host build. Deliberately does NOT use idf.py — this compiles
# components/core with plain g++ so the logic can be tested in a second
# instead of a flash cycle. Nothing here may include an ESP header.
cmake_minimum_required(VERSION 3.16)
project(dash_host_tests CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra -Wpedantic)

enable_testing()
find_package(Python3 COMPONENTS Interpreter)

set(CORE ${CMAKE_CURRENT_SOURCE_DIR}/../components/core)

add_library(core STATIC
    ${CORE}/src/nav.cpp
    ${CORE}/src/shift.cpp
    ${CORE}/src/geo.cpp
    ${CORE}/src/lap.cpp
    ${CORE}/src/sectors.cpp
    ${CORE}/src/state.cpp
    ${CORE}/src/units.cpp
    ${CORE}/src/trip.cpp
    ${CORE}/src/fuel.cpp
    ${CORE}/src/telltale.cpp
    ${CORE}/src/config.cpp
    ${CORE}/src/health.cpp
    ${CORE}/src/attitude.cpp
    ${CORE}/src/jump.cpp
    ${CORE}/src/nmea.cpp
    ${CORE}/src/input.cpp
    ${CORE}/src/tach.cpp
    ${CORE}/src/log.cpp
    ${CORE}/src/detail.cpp
    ${CORE}/src/delta.cpp
    ${CORE}/src/gear.cpp
    ${CORE}/src/power.cpp
    ${CORE}/src/sun.cpp
    ${CORE}/src/alert.cpp
    ${CORE}/src/media.cpp
    ${CORE}/src/phone.cpp
    ${CORE}/src/apple.cpp
    ${CORE}/src/pairing.cpp
    ${CORE}/src/link.cpp
    ${CORE}/src/ota.cpp
    ${CORE}/src/wifi.cpp
    ${CORE}/src/qr.cpp
    ${CORE}/src/sweep.cpp
    ${CORE}/src/fusion_speed.cpp
    ${CORE}/src/fixtime.cpp
    ${CORE}/src/gearcal.cpp
    ${CORE}/src/c6.cpp
    ${CORE}/src/battery.cpp
    ${CORE}/src/slip.cpp
    ${CORE}/src/waypoint.cpp
    ${CORE}/src/flash.cpp
    ${CORE}/src/track.cpp
    ${CORE}/src/session.cpp
    ${CORE}/src/perf.cpp
    ${CORE}/src/stunt.cpp
    ${CORE}/src/hr.cpp
    ${CORE}/src/crash.cpp
    ${CORE}/src/ecu.cpp
    ${CORE}/src/tpms.cpp
    ${CORE}/src/route_graph.cpp
    ${CORE}/src/route_query.cpp
    ${CORE}/src/route_follow.cpp
    ${CORE}/src/route_navigator.cpp
    ${CORE}/src/route_dest.cpp
    ${CORE}/src/route_search.cpp
    ${CORE}/src/route_pace.cpp
    ${CORE}/src/layout.cpp
    ${CORE}/src/layout_fields.cpp
    ${CORE}/src/layout_fields.gen.cpp)
target_include_directories(core PUBLIC ${CORE}/include)

# The UI builds on the host too: a Canvas is an interface, and nothing in
# ui/ includes an ESP header. That is what makes "does the lap screen show
# the right time" a unit test instead of a ride.
set(UI ${CMAKE_CURRENT_SOURCE_DIR}/../components/ui)
add_library(ui STATIC
    ${UI}/src/font5x7.cpp
    ${UI}/src/font_aa.cpp
    ${UI}/src/framebuffer_canvas.cpp
    ${UI}/src/icons.cpp
    ${UI}/src/album_art.cpp
    ${UI}/src/album_art_gojira.cpp
    ${UI}/src/widgets.cpp
    ${UI}/src/screens_cruise.cpp
    ${UI}/src/screens_track.cpp
    ${UI}/src/screens_perf.cpp
    ${UI}/src/screens_stat.cpp
    ${UI}/src/screens_diag.cpp
    ${UI}/src/screen_config.cpp
    ${UI}/src/screen_gearcal.cpp
    ${UI}/src/screen_custom.cpp
    ${UI}/src/screen_picker.cpp
    ${UI}/src/app.cpp
    ${UI}/src/shadow.cpp)
target_include_directories(ui PUBLIC ${UI}/include)
target_link_libraries(ui PUBLIC core)

set(HAL ${CMAKE_CURRENT_SOURCE_DIR}/../components/dash_hal)
add_library(hal STATIC ${HAL}/src/status.cpp)
target_include_directories(hal PUBLIC ${HAL}/include)

foreach(t nav shift geo published lap state units trip config health
          attitude jump nmea input tach log detail delta gear gearcal c6 power media cover phone apple pairing ota sweep wifi sun alert battery slip waypoint flash wire ui shadow fixtime sectors track session perf stunt hr crash ecu qr tpms fuel telltale link
          route_follow route_navigator route_dest route_pace layout)
    add_executable(test_${t} test_${t}.cpp)
    target_link_libraries(test_${t} PRIVATE core)
    target_include_directories(test_${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME ${t} COMMAND test_${t})
endforeach()

# The settings half of `keeper`: board-free, so it is tested here.
set(SVC ${CMAKE_CURRENT_SOURCE_DIR}/../components/services)
add_executable(test_settings_store test_settings_store.cpp ${SVC}/src/settings_store.cpp)
target_include_directories(test_settings_store PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SVC}/include)
target_link_libraries(test_settings_store PRIVATE core hal)
add_test(NAME settings_store COMMAND test_settings_store)

# Custom layouts on the card: `storage`'s and `wifi`'s shared half.
add_executable(test_layout_store test_layout_store.cpp ${SVC}/src/layout_store.cpp)
target_include_directories(test_layout_store PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SVC}/include)
target_link_libraries(test_layout_store PRIVATE core hal)
add_test(NAME layout_store COMMAND test_layout_store)

# The screen editor's JSON (services/editor_info.hpp), on the laptop, and the
# check that it is JSON: a stray quote would only show on the phone.
add_executable(screens_json ${CMAKE_CURRENT_SOURCE_DIR}/../tools/screens/screens_json.cpp
               ${SVC}/src/editor_info.cpp)
target_include_directories(screens_json PRIVATE ${SVC}/include)
target_link_libraries(screens_json PRIVATE ui core hal)
if(Python3_FOUND)
    add_test(NAME editor_json COMMAND sh -c
             "$<TARGET_FILE:screens_json> fields | ${Python3_EXECUTABLE} -c 'import json,sys; d=json.load(sys.stdin); assert len(d[\"fields\"])>400 and d[\"font\"][\"glyphs\"]' && $<TARGET_FILE:screens_json> values 1,14,97 | ${Python3_EXECUTABLE} -c 'import json,sys; d=json.load(sys.stdin); assert d[0][\"t\"]==\"8230\" and d[2][\"t\"]==\"Flying Whales\"'")
endif()

# `logic`'s half of the gear calibration, through the real logic_tick.
add_executable(test_logic_gearcal test_logic_gearcal.cpp ${SVC}/src/logic_tick.cpp ${SVC}/src/track_store.cpp)
target_include_directories(test_logic_gearcal PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SVC}/include)
target_link_libraries(test_logic_gearcal PRIVATE core ui hal)
add_test(NAME logic_gearcal COMMAND test_logic_gearcal)

# `logic`'s half of the lap timer: fixes at 10 Hz through a 50 Hz tick.
add_executable(test_logic_lap test_logic_lap.cpp ${SVC}/src/logic_tick.cpp ${SVC}/src/track_store.cpp)
target_include_directories(test_logic_lap PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SVC}/include)
target_link_libraries(test_logic_lap PRIVATE core ui hal)
add_test(NAME logic_lap COMMAND test_logic_lap)

# `logic`'s half of the named waypoints.
add_executable(test_logic_waypoint test_logic_waypoint.cpp ${SVC}/src/logic_tick.cpp ${SVC}/src/track_store.cpp)
target_include_directories(test_logic_waypoint PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SVC}/include)
target_link_libraries(test_logic_waypoint PRIVATE core ui hal)
add_test(NAME logic_waypoint COMMAND test_logic_waypoint)

# `logic`'s half of the fuel log (core::fuel).
add_executable(test_logic_fuel test_logic_fuel.cpp ${SVC}/src/logic_tick.cpp ${SVC}/src/track_store.cpp)
target_include_directories(test_logic_fuel PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SVC}/include)
target_link_libraries(test_logic_fuel PRIVATE core ui hal)
add_test(NAME logic_fuel COMMAND test_logic_fuel)

add_executable(test_logic_hr test_logic_hr.cpp ${SVC}/src/logic_tick.cpp ${SVC}/src/track_store.cpp)
target_include_directories(test_logic_hr PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SVC}/include)
target_link_libraries(test_logic_hr PRIVATE core ui hal)
add_test(NAME logic_hr COMMAND test_logic_hr)

# `logic`'s half of saved tracks, served by the real track_store against a
# card in RAM.
add_executable(test_logic_track test_logic_track.cpp ${SVC}/src/logic_tick.cpp ${SVC}/src/track_store.cpp)
target_include_directories(test_logic_track PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SVC}/include)
target_link_libraries(test_logic_track PRIVATE core ui hal)
add_test(NAME logic_track COMMAND test_logic_track)

add_executable(test_custom test_custom.cpp)
target_include_directories(test_custom PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME custom COMMAND test_custom)
add_executable(test_smooth test_smooth.cpp)
target_include_directories(test_smooth PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME smooth COMMAND test_smooth)
foreach(t ui wire shadow custom smooth)
    target_link_libraries(test_${t} PRIVATE ui hal)
endforeach()

# Every Frame field is a datapoint a custom screen can bind (docs/custom-
# screens.md §3). The table is generated; this fails if a field was added to
# the Frame and the table not regenerated, or the ids file renumbered.
if(Python3_FOUND)
    add_test(NAME frame_fields
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/frame_fields.py --check)
endif()

# Rule 3, enforced rather than remembered: core, ui and hal may never include
# an ESP header. Breaking it is a one-line accident in a commit about
# something else, and the symptom is that this whole build stops working.
add_test(NAME no_platform_headers
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/check_no_esp_headers.sh
                 ${CMAKE_CURRENT_SOURCE_DIR}/..)

# Sensor fusion: the tests ride the synthetic scenarios that tools/replay
# also runs, so a number seen in `replay --scenario all` is the one tested.
set(REPLAY ${CMAKE_CURRENT_SOURCE_DIR}/../tools/replay)
add_executable(test_fusion test_fusion.cpp)
target_link_libraries(test_fusion PRIVATE core)
target_include_directories(test_fusion PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${REPLAY})
add_test(NAME fusion COMMAND test_fusion)

add_executable(replay ${REPLAY}/replay.cpp)
target_link_libraries(replay PRIVATE core)

# Map building (docs/navigation.md §3): the contraction and the .rgf
# writer, and the test that holds the dash's query against plain Dijkstra
# on a town the real builder made.
set(ROUTEGRAPH ${CMAKE_CURRENT_SOURCE_DIR}/../tools/routegraph)
add_library(routegraph STATIC ${ROUTEGRAPH}/rgf_build.cpp ${ROUTEGRAPH}/search_build.cpp)
target_include_directories(routegraph PUBLIC ${ROUTEGRAPH})
target_link_libraries(routegraph PUBLIC core)
add_executable(rgf_build ${ROUTEGRAPH}/rgf_main.cpp)
target_link_libraries(rgf_build PRIVATE routegraph)
add_executable(test_route test_route.cpp)
target_link_libraries(test_route PRIVATE routegraph)
target_include_directories(test_route PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME route COMMAND test_route)
add_executable(test_route_search test_route_search.cpp)
target_link_libraries(test_route_search PRIVATE routegraph)
target_include_directories(test_route_search PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME route_search COMMAND test_route_search)

# `storage`'s half of routing, against a card in RAM.
add_executable(test_route_store test_route_store.cpp ${SVC}/src/route_store.cpp)
target_include_directories(test_route_store PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SVC}/include)
target_link_libraries(test_route_store PRIVATE routegraph hal ui)
add_test(NAME route_store COMMAND test_route_store)

# `logic`'s half of routing, end to end through logic_tick and serve_route.
add_executable(test_logic_route test_logic_route.cpp ${SVC}/src/logic_tick.cpp ${SVC}/src/track_store.cpp
               ${SVC}/src/route_store.cpp)
target_include_directories(test_logic_route PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SVC}/include)
target_link_libraries(test_logic_route PRIVATE routegraph core ui hal)
add_test(NAME logic_route COMMAND test_logic_route)
