cmake_minimum_required(VERSION 3.21)
project(reHT2 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(REHT2_SANITIZE "Instrument native tests with ASan and UBSan" OFF)
option(REHT2_GLES2 "Enable interactive viewer and OpenGL ES 2.0 pixel tests" OFF)
option(REHT2_PACKAGE "Build the standalone command line archive" OFF)
# Never let CPack walk the checkout. Local files can include entire game installs.
# Set these before dependencies include CPack and generate its configuration.
set(CPACK_SOURCE_INSTALLED_DIRECTORIES "")
list(APPEND CPACK_INSTALL_SCRIPTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ExportSources.cmake")
# The previous simulator is available only in a separate research build.
set(game_default ON)
if(REHT2_PACKAGE OR REHT2_GLES2 OR REHT2_SANITIZE)
    set(game_default OFF)
endif()
option(REHT2_ENHANCED "Build the game (OFF for the historical research tools)" ${game_default})
if(REHT2_ENHANCED)
    if(REHT2_PACKAGE OR REHT2_GLES2)
        message(FATAL_ERROR "Use a separate enhanced build directory for the SDL3 game")
    endif()
    enable_language(C)
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endif()
if(REHT2_PACKAGE)
    if(REHT2_GLES2 OR REHT2_SANITIZE)
        message(FATAL_ERROR "CLI package requires REHT2_GLES2=OFF and REHT2_SANITIZE=OFF")
    endif()
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endif()
set(REHT2_EXPECT_POINTER_SIZE "" CACHE STRING "Expected pointer size in bytes, if specified")
if(REHT2_EXPECT_POINTER_SIZE AND NOT CMAKE_SIZEOF_VOID_P EQUAL REHT2_EXPECT_POINTER_SIZE)
    message(FATAL_ERROR "Unexpected ABI: sizeof(void*) = ${CMAKE_SIZEOF_VOID_P}")
endif()
message(STATUS "reHT2: ${CMAKE_SYSTEM_NAME}, pointer bytes = ${CMAKE_SIZEOF_VOID_P}, GLES2 = ${REHT2_GLES2}")
if(CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
endif()

if(MSVC)
    add_compile_options(/W4 /permissive- /fp:strict /utf-8)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
                        -fno-fast-math -ffp-contract=off)
endif()

if(REHT2_SANITIZE)
    if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR "The sanitizer preset requires GCC or Clang with ASan and UBSan")
    endif()
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
endif()

add_library(reht2_base STATIC src/base/reader.cpp)
target_include_directories(reht2_base PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_compile_features(reht2_base PUBLIC cxx_std_17)

add_library(reht2_ports STATIC src/ports/source.cpp src/ports/store.cpp)
target_link_libraries(reht2_ports PUBLIC reht2_base)

add_library(reht2_model INTERFACE)
target_link_libraries(reht2_model INTERFACE reht2_base)

add_library(reht2_formats STATIC src/formats/ini.cpp src/formats/font.cpp src/formats/tech.cpp src/formats/way.cpp src/formats/supply.cpp src/formats/variants.cpp src/formats/dealers.cpp
    src/formats/wheels.cpp src/formats/b3d.cpp src/formats/res.cpp src/formats/overlay.cpp src/formats/texture.cpp src/formats/wave.cpp src/formats/messages.cpp src/formats/station.cpp)
target_link_libraries(reht2_formats PUBLIC reht2_base)
target_sources(reht2_formats PRIVATE src/formats/rows.cpp)

add_library(reht2_assets STATIC src/assets/variants.cpp src/assets/dealers.cpp src/assets/parking.cpp src/assets/roadside.cpp src/assets/catalog.cpp src/assets/connectivity.cpp src/assets/itinerary.cpp
    src/assets/wheels.cpp src/assets/circuit.cpp src/assets/sport.cpp src/assets/station.cpp src/assets/oil.cpp src/assets/warehouse.cpp src/assets/fences.cpp src/assets/roadworks.cpp src/assets/map.cpp
    src/assets/mesh.cpp src/assets/scene.cpp src/assets/atlas.cpp src/assets/terrain.cpp src/assets/roam.cpp src/assets/trail.cpp src/assets/passage.cpp src/assets/sound.cpp)
target_link_libraries(reht2_assets PUBLIC reht2_formats reht2_model reht2_ports)
target_sources(reht2_assets PRIVATE src/assets/resource_set.cpp src/assets/provider.cpp src/assets/native.cpp)

add_library(reht2_presentation STATIC src/presentation/view.cpp src/presentation/display.cpp src/presentation/mixer.cpp src/presentation/soundscape.cpp src/presentation/deck.cpp
    src/presentation/truck.cpp src/presentation/truck_card.cpp src/presentation/road_hud.cpp src/presentation/chart.cpp src/presentation/hud.cpp src/presentation/map.cpp src/presentation/pager.cpp)
target_link_libraries(reht2_presentation PUBLIC reht2_model)
target_sources(reht2_presentation PRIVATE src/presentation/rumble.cpp src/presentation/headlights.cpp)

add_library(reht2_directory STATIC src/adapters/directory.cpp src/adapters/output.cpp)
target_link_libraries(reht2_directory PUBLIC reht2_ports)

add_library(reht2_sets STATIC src/adapters/sets.cpp src/adapters/package.cpp)
target_include_directories(reht2_sets SYSTEM PRIVATE engine/src/third_party)
target_link_libraries(reht2_sets PUBLIC reht2_assets reht2_directory)

if(NOT REHT2_ENHANCED)
    # Only the historical simulator uses these text decoders. They require
    # floating-point std::from_chars, unavailable in the Android r27 libc++.
    target_sources(reht2_formats PRIVATE src/formats/goods.cpp)
    target_sources(reht2_assets PRIVATE src/assets/goods.cpp src/assets/weather.cpp)

    add_library(reht2_sim STATIC src/sim/weather.cpp src/sim/wheels.cpp src/sim/hitch.cpp src/sim/step.cpp src/sim/drive.cpp src/sim/trip.cpp src/sim/roam.cpp src/sim/delivery.cpp
        src/sim/circuit.cpp src/sim/sport.cpp src/sim/station.cpp src/sim/devices.cpp src/sim/navigation.cpp src/sim/shortcuts.cpp src/sim/fuel.cpp src/sim/radar.cpp src/sim/steering.cpp src/sim/freight.cpp src/sim/draws.cpp src/sim/depot.cpp src/sim/manifest.cpp src/sim/collision.cpp src/sim/encounter.cpp src/sim/race.cpp src/sim/rival_motion.cpp src/sim/traffic.cpp src/sim/congestion.cpp src/sim/incident.cpp src/sim/access.cpp src/sim/patrol.cpp src/sim/law.cpp src/sim/intervention.cpp src/sim/pursuit.cpp src/sim/roadside.cpp src/sim/roadworks.cpp src/sim/rockfall.cpp src/sim/departure.cpp src/sim/signals.cpp src/sim/traffic_path.cpp src/sim/traffic_pass.cpp src/sim/licences.cpp src/sim/company.cpp src/sim/economy.cpp src/sim/competition.cpp src/sim/haulage.cpp src/sim/standings.cpp src/sim/dealer.cpp src/sim/commerce.cpp src/sim/market.cpp src/sim/radio.cpp)
    target_link_libraries(reht2_sim PUBLIC reht2_model)

    add_library(reht2_session STATIC src/session/weather_save.cpp src/session/session.cpp src/session/drive.cpp src/session/replay.cpp src/session/film.cpp src/session/sport.cpp
        src/session/circuit.cpp src/session/station.cpp src/session/road_desk.cpp src/session/shift.cpp src/session/career.cpp src/session/load_sheet.cpp src/session/parking_pilot.cpp src/session/career_tape.cpp src/session/trip_tape.cpp src/session/trip.cpp src/session/player.cpp src/session/keys.cpp src/session/menu.cpp src/session/audio_profile.cpp src/session/delivery.cpp src/session/freight_world.cpp src/session/checkpoint.cpp src/session/freight_save.cpp src/session/road_save.cpp src/session/map_save.cpp src/session/employment.cpp src/session/commerce.cpp
        src/session/company_save.cpp src/session/profile_book.cpp src/session/economy.cpp src/session/haulage.cpp src/session/haulage_save.cpp src/session/cab.cpp src/session/cab_save.cpp src/session/road_fleet.cpp src/session/fleet_step.cpp src/session/radio.cpp src/session/hud.cpp)
    target_link_libraries(reht2_session PUBLIC reht2_base reht2_model reht2_ports PRIVATE reht2_sim)
    target_sources(reht2_session PRIVATE src/session/gamepad.cpp src/session/touch.cpp)

    add_library(reht2_memory STATIC src/adapters/memory.cpp)
    target_link_libraries(reht2_memory PUBLIC reht2_ports)

    add_executable(reht2_replay apps/replay.cpp apps/drive.cpp)
    target_link_libraries(reht2_replay PRIVATE reht2_session reht2_memory reht2_assets reht2_directory)

    add_executable(reht2_inspect apps/inspect.cpp)
    target_link_libraries(reht2_inspect PRIVATE reht2_assets reht2_directory)

    add_executable(reht2_view apps/view.cpp apps/rss.cpp)
    add_executable(reht2_delivery apps/delivery.cpp apps/weather.cpp apps/depot.cpp apps/board_io.cpp apps/circuit.cpp apps/station.cpp apps/station_io.cpp apps/rockfall.cpp apps/travel.cpp apps/shortcuts.cpp apps/garage.cpp apps/profiles.cpp apps/radio.cpp apps/hud.cpp apps/rss.cpp)
    target_link_libraries(reht2_delivery PRIVATE reht2_session reht2_assets reht2_directory reht2_presentation)
    add_library(reht2_drive_program OBJECT apps/trip.cpp apps/trip_diary.cpp apps/film.cpp apps/projector.cpp apps/road_audio.cpp apps/start.cpp apps/job.cpp apps/board_io.cpp apps/career.cpp apps/shift.cpp apps/trip_tape.cpp apps/station_io.cpp apps/weather.cpp apps/rss.cpp)
    target_sources(reht2_drive_program PRIVATE apps/selection.cpp)
    target_link_libraries(reht2_drive_program PUBLIC reht2_sets reht2_session reht2_presentation)
    add_executable(reht2_trip apps/trip_main.cpp)
    target_link_libraries(reht2_trip PRIVATE reht2_drive_program)
    target_link_libraries(reht2_view PRIVATE reht2_assets reht2_directory reht2_presentation reht2_sim)
    add_executable(reht2_sport apps/sport.cpp apps/sport_view.cpp src/adapters/datagram.cpp)
    target_link_libraries(reht2_sport PRIVATE reht2_assets reht2_directory reht2_sim reht2_session reht2_presentation)
    if(WIN32)
        target_link_libraries(reht2_sport PRIVATE ws2_32)
        target_link_libraries(reht2_delivery PRIVATE psapi)
        target_link_libraries(reht2_view PRIVATE psapi)
        target_link_libraries(reht2_drive_program PUBLIC psapi)
    endif()
    if(REHT2_GLES2)
        include(cmake/Gles2.cmake)
    endif()
endif()
if(REHT2_ENHANCED)
    add_subdirectory(engine)
endif()
if(REHT2_PACKAGE)
    include(cmake/Package.cmake)
else()
    if(REHT2_ENHANCED)
        install(TARGETS reht2 RUNTIME DESTINATION bin COMPONENT Engine)
        if(TARGET reht2_launcher)
            install(TARGETS reht2_launcher RUNTIME DESTINATION bin COMPONENT Engine)
            install(FILES packaging/PLAY.txt DESTINATION . COMPONENT Engine)
            install(FILES site/assets/OFL.txt DESTINATION licenses/oswald COMPONENT Engine)
        endif()
        install(FILES tools/import_game.py tools/resource_codec.py tools/scene_codec.py DESTINATION tools COMPONENT Engine)
        install(FILES include/reht2/formats/vehicle_fields.hpp include/reht2/formats/resources.inc DESTINATION include/reht2/formats COMPONENT Engine)
        install(FILES engine/README.md engine/LICENSE engine/THIRD_PARTY.md DESTINATION licenses/enhanced COMPONENT Engine)
        foreach(notice IN ITEMS SDL3/LICENSE.txt freetype/LICENSE.TXT freetype/docs/FTL.TXT enet/LICENSE
                imgui/LICENSE.txt miniaudio/LICENSE nlohmann/LICENSE.MIT simpleini/LICENCE.txt
                ffmpeg/COPYING.LGPLv2.1 fonts/OFL.txt)
            cmake_path(GET notice PARENT_PATH folder)
            install(FILES "engine/src/third_party/${notice}"
                    DESTINATION "licenses/enhanced/src/third_party/${folder}" COMPONENT Engine)
        endforeach()
    else()
        install(TARGETS reht2_trip RUNTIME DESTINATION bin COMPONENT Engine)
    endif()
    install(FILES LICENSE packaging/NOTICE.txt DESTINATION . COMPONENT Engine)
endif()
if(REHT2_ENHANCED)
    # Only the artwork generator ships. A local v3 package supplies all non-texture data.
    install(FILES tools/build_harbor.py tools/harbor_art.py tools/harbor_ui.py
                  tools/resource_codec.py tools/import_game.py DESTINATION tools COMPONENT Demo EXCLUDE_FROM_ALL)
    install(FILES include/reht2/formats/resources.inc DESTINATION include/reht2/formats COMPONENT Demo EXCLUDE_FROM_ALL)
    install(FILES engine/src/third_party/fonts/NotoSans-Regular.ttf engine/src/third_party/fonts/OFL.txt
            DESTINATION tools/fonts COMPONENT Demo EXCLUDE_FROM_ALL)
endif()

cmake_language(DEFER CALL include cmake/CheckCore.cmake)
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
