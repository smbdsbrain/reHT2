# Local reHT2 game target. Keep the vendor compilers and flags private to this directory.
set_property(DIRECTORY PROPERTY COMPILE_OPTIONS "")
set(CMAKE_CXX_EXTENSIONS OFF)

# Тестовый харнесс (tools/harness): сценарии, снимки кадров, хеш состояния.
# Без сценария тестовая сборка запускает обычную игру
option(KING_TEST_HARNESS "Build the scripted test harness into the game" OFF)

file(
        GLOB_RECURSE game_sources CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp
)
if (NOT IOS)
    list(FILTER game_sources EXCLUDE REGEX "/src/platform/ios/")
endif()

file(
        GLOB_RECURSE game_headers
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.h
)

# Headless and the opt-in external script runner share the same virtual clock and input queue.
if (NOT KING_TEST_HARNESS)
    set_source_files_properties(src/test/harness/TestHarness.cpp ../apps/game.cpp
        PROPERTIES COMPILE_DEFINITIONS REHT2_NO_EXTERNAL_SCRIPTS)
endif()

# SDL3 собирается своим CMake как статическая библиотека
list(FILTER game_sources EXCLUDE REGEX "/src/third_party/SDL3/")
list(FILTER game_headers EXCLUDE REGEX "/src/third_party/SDL3/")

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/SDL3 EXCLUDE_FROM_ALL)

# FreeType растрирует шрифты imgui с хинтингом; без внешних зависимостей
list(FILTER game_sources EXCLUDE REGEX "/src/third_party/freetype/")
list(FILTER game_headers EXCLUDE REGEX "/src/third_party/freetype/")
set(FT_DISABLE_ZLIB TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI TRUE CACHE BOOL "" FORCE)
set(SKIP_INSTALL_ALL TRUE CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/freetype EXCLUDE_FROM_ALL)

# Win32 и D3D11 есть только на Windows
if (NOT WIN32)
    list(FILTER game_sources EXCLUDE REGEX "/src/platform/win32/")
    list(FILTER game_sources EXCLUDE REGEX "/src/graphics/rhi/d3d11/")
    list(FILTER game_headers EXCLUDE REGEX "/src/graphics/rhi/d3d11/")
    list(FILTER game_sources EXCLUDE REGEX "/imgui_impl_dx11\\.cpp$")
endif()

# Ролики (Indeo 5 и Cinepak) распаковывает libavcodec (LGPL), отдельной динамической библиотекой.
# Игра берёт из неё только заголовки при сборке и загружает библиотеку при первом ролике; нет заголовков -
# ролики идут через системный распаковщик (Video for Windows) или пропускаются.
# Windows: заголовки FFmpeg 7.1.1 лежат в src/third_party/ffmpeg, чужие не ищутся. KING_FFMPEG_ROOT (сборка
# tools/ffmpeg/build.sh) нужен только для копирования DLL. Остальные ОС: заголовки системного FFmpeg
# (pkg-config) или из KING_FFMPEG_ROOT.
option(KING_MOVIES_LIBAVCODEC "Decode movies with a dynamically loaded libavcodec" ON)
set(KING_FFMPEG_ROOT "" CACHE PATH "FFmpeg build: DLLs to copy next to the game (Windows) or headers and libraries (other systems)")
set(king_have_libavcodec OFF)
if (KING_MOVIES_LIBAVCODEC AND (WIN32 OR (UNIX AND NOT IOS AND NOT ANDROID)))
    if (WIN32)
        set(KING_AVCODEC_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/ffmpeg)
        set(king_have_libavcodec ON)
    else()
        # Результат поиска не держится в кэше: смена KING_FFMPEG_ROOT или пакета FFmpeg подхватывается при следующей конфигурации
        unset(KING_AVCODEC_INCLUDE_DIR CACHE)
        if (KING_FFMPEG_ROOT)
            find_path(KING_AVCODEC_INCLUDE_DIR libavcodec/avcodec.h PATHS ${KING_FFMPEG_ROOT}/include NO_DEFAULT_PATH)
            if (NOT KING_AVCODEC_INCLUDE_DIR)
                message(FATAL_ERROR "KING_FFMPEG_ROOT=${KING_FFMPEG_ROOT}: no include/libavcodec/avcodec.h there")
            endif()
            set(king_avcodec_lib_dir ${KING_FFMPEG_ROOT}/lib)
        else()
            find_package(PkgConfig QUIET)
            if (PkgConfig_FOUND)
                pkg_check_modules(KING_AVCODEC QUIET libavcodec)
            endif()
            find_path(KING_AVCODEC_INCLUDE_DIR libavcodec/avcodec.h HINTS ${KING_AVCODEC_INCLUDE_DIRS})
            if (KING_AVCODEC_INCLUDE_DIR)
                set(king_avcodec_lib_dir ${KING_AVCODEC_INCLUDE_DIR}/../lib)
                if (KING_AVCODEC_FOUND)
                    pkg_get_variable(king_pc_libdir libavcodec libdir)
                    if (king_pc_libdir)
                        set(king_avcodec_lib_dir ${king_pc_libdir})
                    endif()
                endif()
            endif()
        endif()
        if (KING_AVCODEC_INCLUDE_DIR)
            set(king_have_libavcodec ON)
        else()
            message(STATUS "libavcodec headers not found: movies need the system decoder")
        endif()
    endif()
endif()
if (NOT king_have_libavcodec)
    list(FILTER game_sources EXCLUDE REGEX "/src/platform/ffmpeg/")
endif()

if (WIN32)
    add_executable(
            reht2
            WIN32
            ${game_sources}
            ${game_headers}
            ${CMAKE_CURRENT_SOURCE_DIR}/res/king.rc)
elseif (ANDROID)
    # SDLActivity загружает libmain.so и зовёт из неё SDL_main
    add_library(
            reht2
            SHARED
            ${game_sources}
            ${game_headers})
elseif (IOS)
    # Иконка - каталог ресурсов, собирает Xcode
    set(ios_assets ${CMAKE_CURRENT_SOURCE_DIR}/ios/Assets.xcassets)
    add_executable(
            reht2
            MACOSX_BUNDLE
            ${game_sources}
            ${game_headers}
            ${ios_assets})
    set_source_files_properties(${ios_assets} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set(KING_IOS_TEAM "" CACHE STRING "Apple development team ID for signing")
    set_target_properties(reht2 PROPERTIES
                          MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist.in
                          MACOSX_BUNDLE_GUI_IDENTIFIER com.king.enhanced
                          MACOSX_BUNDLE_BUNDLE_NAME "King of the Road"
                          MACOSX_BUNDLE_BUNDLE_VERSION 1
                          MACOSX_BUNDLE_SHORT_VERSION_STRING 1.0
                          XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER com.king.enhanced
                          XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
                          XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon
                          XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic
                          XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${KING_IOS_TEAM}")
else()
    add_executable(
            reht2
            ${game_sources}
            ${game_headers})
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake)
king_embed_file(reht2 ${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/fonts/NotoSans-Regular.ttf kNotoSansRegular)
if(ANDROID)
    king_embed_file(reht2 "${CMAKE_CURRENT_SOURCE_DIR}/../apps/art/oswald-latin.ttf" kMobileLatin)
    king_embed_file(reht2 "${CMAKE_CURRENT_SOURCE_DIR}/../apps/art/oswald-cyrillic.ttf" kMobileCyrillic)
endif()
# Шейдеры: исходники Slang в src/graphics/rhi/shaders, сгенерированное tools/shaders/build_shaders.py
# лежит рядом в generated и вшивается в exe
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/ShaderStamp.cmake)
king_check_shader_stamp(${CMAKE_CURRENT_SOURCE_DIR}/src/graphics/rhi/shaders/generated/stamp.txt ${CMAKE_CURRENT_SOURCE_DIR}/src/graphics/rhi/shaders)
king_embed_directory(reht2 ${CMAKE_CURRENT_SOURCE_DIR}/src/graphics/rhi/shaders/generated *.glsl kGlShaderFiles)
if (WIN32)
    # Байткод D3D11
    king_embed_directory(reht2 ${CMAKE_CURRENT_SOURCE_DIR}/src/graphics/rhi/shaders/generated *.dxbc kDxbcShaderFiles)
endif()

# Сторонний код собирается без предупреждений
file(GLOB_RECURSE third_party_sources ${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/*.c ${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/*.cpp)
if (MSVC)
    set_source_files_properties(${third_party_sources} PROPERTIES COMPILE_OPTIONS "/wd4005;/wd4996;/wd5287")
endif()

# Свой код: чтение неинициализированных переменных, функции без return и
# неявное сужение числа (double во float, int в int16) - всегда в выводе сборки
set(own_sources ${game_sources})
list(REMOVE_ITEM own_sources ${third_party_sources})
if (MSVC)
    set_source_files_properties(${own_sources} PROPERTIES COMPILE_OPTIONS "/w14700;/w14701;/w14703;/w14715;/w14716;/w14244")
endif()

target_include_directories(
        reht2
        PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/enet/include
        ${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/imgui
)

target_compile_definitions(reht2 PRIVATE IMGUI_ENABLE_FREETYPE _CRT_SECURE_NO_WARNINGS)
target_compile_definitions(reht2 PRIVATE KING_TEST_HARNESS)
if (KING_TEST_HARNESS)
    # Проверки assert работают и в Release
    string(REPLACE "/DNDEBUG" "" CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
    string(REPLACE "/DNDEBUG" "" CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE}")
endif()

# Код игры рассчитан на знаковый char, как на x86; на ARM Linux он беззнаковый
if (NOT MSVC)
    target_compile_options(reht2 PRIVATE -fsigned-char)
endif()
if (ANDROID)
    target_compile_options(reht2 PRIVATE -Wno-error=format-security)
endif()
if (UNIX AND NOT APPLE)
    # Возможности libc для enet, на Apple они заданы в самом unix.c
    set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/enet/unix.c PROPERTIES COMPILE_DEFINITIONS "HAS_FCNTL=1;HAS_POLL=1;HAS_INET_PTON=1;HAS_INET_NTOP=1;HAS_MSGHDR_FLAGS=1;HAS_SOCKLEN_T=1;HAS_GETADDRINFO=1;HAS_GETNAMEINFO=1")
endif()

if (IOS)
    # miniaudio на iOS настраивает AVAudioSession, это Objective-C
    set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/src/platform/miniaudio/MiniaudioImpl.c PROPERTIES COMPILE_OPTIONS "-xobjective-c;-fobjc-arc")
    # Настольного загрузчика GL нет, функции GLES берутся из OpenGLES.framework
    set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/imgui/imgui_impl_opengl3.cpp PROPERTIES COMPILE_DEFINITIONS IMGUI_IMPL_OPENGL_ES3)
endif()

target_link_libraries(reht2 PRIVATE SDL3::SDL3-static freetype)
if (king_have_libavcodec)
    target_include_directories(reht2 SYSTEM AFTER PRIVATE ${KING_AVCODEC_INCLUDE_DIR})
    target_compile_definitions(reht2 PRIVATE KING_HAVE_LIBAVCODEC)
    if (NOT WIN32)
        # Игра ищет библиотеки и в папке lib той сборки FFmpeg, чьи заголовки нашёл CMake (Homebrew, свой префикс)
        get_filename_component(king_avcodec_lib_dir "${king_avcodec_lib_dir}" ABSOLUTE)
        target_compile_definitions(reht2 PRIVATE KING_AVCODEC_LIB_DIR="${king_avcodec_lib_dir}")
    endif()
endif()
if (king_have_libavcodec AND WIN32 AND KING_FFMPEG_ROOT)
    # king.exe и king64.exe делят папку игры: DLL каждой разрядности лежат в своей подпапке ffmpeg/x86 или ffmpeg/x64
    if (CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(king_ffmpeg_arch x64)
    else()
        set(king_ffmpeg_arch x86)
    endif()
    file(GLOB king_ffmpeg_dlls ${KING_FFMPEG_ROOT}/bin/avcodec-*.dll ${KING_FFMPEG_ROOT}/bin/avutil-*.dll)
    if (NOT king_ffmpeg_dlls)
        message(WARNING "KING_FFMPEG_ROOT=${KING_FFMPEG_ROOT}: no avcodec-*.dll and avutil-*.dll in bin, nothing to copy")
    endif()
    add_custom_command(TARGET reht2 POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:reht2>/ffmpeg/${king_ffmpeg_arch})
    foreach (dll ${king_ffmpeg_dlls})
        add_custom_command(TARGET reht2 POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${dll} $<TARGET_FILE_DIR:reht2>/ffmpeg/${king_ffmpeg_arch}/)
    endforeach()
endif()
if (WIN32)
    target_link_libraries(reht2 PRIVATE winmm vfw32 d3d11 dxgi dwmapi ws2_32)
    # D3DCompile зовёт только imgui_impl_dx11 для двух своих шейдеров
    target_link_libraries(reht2 PRIVATE d3dcompiler)
elseif (ANDROID)
    target_link_libraries(reht2 PRIVATE android log EGL GLESv3)
elseif (IOS)
    target_link_libraries(reht2 PRIVATE "-framework OpenGLES" "-framework AVFoundation" "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreFoundation")
elseif (APPLE)
    # CGLLockContext потока рендера
    target_link_libraries(reht2 PRIVATE "-framework OpenGL")
else()
    # libGL и libEGL SDL загружает сам
    find_package(Threads REQUIRED)
    target_link_libraries(reht2 PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

if (MSVC)
    target_compile_options(reht2 PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
    # Подписи отладочной панели - строки UTF-8, как их ждёт imgui
    set(debug_ui_sources ${game_sources})
    list(FILTER debug_ui_sources INCLUDE REGEX "/src/debug/")
    set_source_files_properties(${debug_ui_sources} PROPERTIES COMPILE_OPTIONS /utf-8)
    if (CMAKE_SIZEOF_VOID_P EQUAL 4)
        target_link_options(reht2 PRIVATE $<$<CONFIG:Debug>:/SAFESEH:NO>)
    endif()
endif()

set_target_properties(reht2 PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set_target_properties(reht2 PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES)
target_sources(reht2 PRIVATE ../apps/game.cpp ../apps/vehicle_pack.cpp ../apps/records.cpp ../apps/library.cpp ../apps/scene.cpp)
target_include_directories(reht2 PRIVATE ../apps)
target_link_libraries(reht2 PRIVATE reht2_sets)
target_sources(reht2 PRIVATE ../apps/game_set.cpp ../apps/selection.cpp)
if(NOT ANDROID AND NOT IOS)
    # A separate desktop process. Reuse Enhanced settings, the monitor enumerator
    # and UI libraries without linking the simulation, RHI or audio to the launcher.
    target_compile_definitions(reht2 PRIVATE REHT2_DESKTOP_LAUNCHER)
    add_executable(reht2_launcher WIN32
        ../apps/launcher.cpp ../apps/launcher_ui.cpp ../apps/launcher_sources.cpp ../apps/game_set.cpp
        src/core/UserSettings.cpp src/core/GameplayValues.cpp src/ui/DisplayOptions.cpp
        src/core/config/Field.cpp src/core/config/Section.cpp src/core/config/Traits.cpp src/core/config/Value.cpp
        src/platform/sdl/SdlDisplay.cpp
        src/third_party/imgui/imgui.cpp src/third_party/imgui/imgui_draw.cpp
        src/third_party/imgui/imgui_tables.cpp src/third_party/imgui/imgui_widgets.cpp
        src/third_party/imgui/imgui_impl_sdl3.cpp src/third_party/imgui/misc/freetype/imgui_freetype.cpp
        "${CMAKE_BINARY_DIR}/generated/kNotoSansRegular.cpp")
    set(art "${CMAKE_CURRENT_SOURCE_DIR}/../apps/art")
    king_embed_file(reht2_launcher "${art}/pass.png" kPass)
    king_embed_file(reht2_launcher "${art}/badge.png" kBadge)
    king_embed_file(reht2_launcher "${art}/oswald-latin.ttf" kLatin)
    king_embed_file(reht2_launcher "${art}/oswald-cyrillic.ttf" kCyrillic)
    target_include_directories(reht2_launcher PRIVATE src src/third_party/imgui ../apps)
    target_compile_definitions(reht2_launcher PRIVATE IMGUI_ENABLE_FREETYPE _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(reht2_launcher PRIVATE reht2_sets SDL3::SDL3-static freetype)
    if(MSVC)
        target_compile_options(reht2_launcher PRIVATE /utf-8)
    else()
        target_compile_options(reht2_launcher PRIVATE -fsigned-char)
    endif()
    set_target_properties(reht2_launcher PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
set_target_properties(reht2 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT reht2)
if(ANDROID)
    set_target_properties(reht2 PROPERTIES OUTPUT_NAME "main")
endif()
