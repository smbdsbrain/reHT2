# No SDK lookup or downloads in the headless configuration.
find_package(SDL2 CONFIG QUIET)
if(NOT TARGET SDL2::SDL2)
    find_path(REHT2_SDL2_INCLUDE_DIR SDL.h PATH_SUFFIXES SDL2 REQUIRED)
    find_library(REHT2_SDL2_LIBRARY NAMES SDL2 SDL2-2.0 REQUIRED)
    add_library(SDL2::SDL2 UNKNOWN IMPORTED)
    set_target_properties(SDL2::SDL2 PROPERTIES
        IMPORTED_LOCATION "${REHT2_SDL2_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${REHT2_SDL2_INCLUDE_DIR}")
endif()

add_library(reht2_gles2 STATIC src/adapters/gles2.cpp)
target_link_libraries(reht2_gles2 PUBLIC reht2_presentation PRIVATE SDL2::SDL2)
target_sources(reht2_view PRIVATE apps/window.cpp apps/graphics_test.cpp)
target_link_libraries(reht2_view PRIVATE reht2_gles2 reht2_session SDL2::SDL2)
target_compile_definitions(reht2_view PRIVATE REHT2_GLES2=1)
target_sources(reht2_sport PRIVATE apps/window.cpp)
target_link_libraries(reht2_sport PRIVATE reht2_gles2 SDL2::SDL2)
target_compile_definitions(reht2_sport PRIVATE REHT2_GLES2=1)
target_sources(reht2_drive_program PRIVATE apps/window.cpp apps/trip_window.cpp apps/road_hud.cpp)
target_link_libraries(reht2_drive_program PUBLIC reht2_gles2 SDL2::SDL2)
target_compile_definitions(reht2_drive_program PRIVATE REHT2_GLES2=1)

if(WIN32)
    set(REHT2_GLES_RUNTIME "" CACHE STRING "Optional semicolon-separated SDL2 and EGL/GLES DLL paths")
    foreach(dll IN LISTS REHT2_GLES_RUNTIME)
        add_custom_command(TARGET reht2_gles2 POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${dll}" "$<TARGET_FILE_DIR:reht2_gles2>"
            VERBATIM)
    endforeach()
endif()
