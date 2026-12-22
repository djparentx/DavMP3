cmake_minimum_required(VERSION 3.16)
project(DavMP3 VERSION 1.1.1 LANGUAGES C CXX)  # the only place the version is set (shown in Settings > About)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wextra -Wno-unused-parameter)

find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libswresample libswscale)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(SDL2TTF REQUIRED IMPORTED_TARGET SDL2_ttf)
pkg_check_modules(SDL2IMG REQUIRED IMPORTED_TARGET SDL2_image)
pkg_check_modules(SQLITE REQUIRED IMPORTED_TARGET sqlite3)
pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)
find_package(ZLIB REQUIRED)

# ---- compatibility build (old distros such as ArkOS-based a4c images) ---------
# ON: libraries built by dist/compat/build.sh sit in <app>/lib and are found through the run path,
# SQLite and the C++ runtime are linked statically, and gcc 8 gets -lstdc++fs.
set(DAVMP3_DEPS "/opt/deps" CACHE PATH "Where dist/compat/build.sh installed the bundled libraries")
option(DAVMP3_BUNDLED "Bundle FFmpeg, SDL2_ttf and SDL2_image; static SQLite and C++ runtime" OFF)
set(SQLITE_LIB PkgConfig::SQLITE)
if(DAVMP3_BUNDLED)
  find_library(SQLITE_STATIC NAMES libsqlite3.a REQUIRED)
  set(SQLITE_LIB ${SQLITE_STATIC} dl m)
  add_link_options(-static-libstdc++ -static-libgcc)
  set(CMAKE_INSTALL_RPATH "$ORIGIN/lib")
  set(CMAKE_BUILD_RPATH "${DAVMP3_DEPS}/lib")
endif()
if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9)
  link_libraries(stdc++fs)  # std::filesystem lives in a separate library before gcc 9
endif()
find_package(Threads REQUIRED)

# ---- Lua 5.4 (vendored, MIT): runs the visualizer plugins' scripts; no io/os/debug libraries are built in ---
file(GLOB LUA_SRC third_party/lua/*.c)
add_library(lua54 STATIC ${LUA_SRC})
set_target_properties(lua54 PROPERTIES C_STANDARD 99 C_EXTENSIONS OFF)
target_compile_options(lua54 PRIVATE -w)
target_include_directories(lua54 PUBLIC third_party/lua)
target_link_libraries(lua54 PUBLIC m)

# ---- shared pieces -------------------------------------------------------
add_library(davcommon STATIC
  src/common/util.cpp
  src/common/i18n.cpp
  src/common/esinput.cpp
  src/common/client.cpp)
target_include_directories(davcommon PUBLIC src)
target_link_libraries(davcommon PUBLIC Threads::Threads)

# ---- engine (davmp3d) ----------------------------------------------------
add_library(daveng STATIC
  src/engine/decoder.cpp
  src/engine/eq.cpp
  src/engine/audio_sink.cpp
  src/engine/avrcp.cpp
  src/engine/sysaudio.cpp
  src/engine/engine.cpp
  src/engine/vis.cpp)
target_link_libraries(daveng PUBLIC davcommon PkgConfig::FFMPEG PkgConfig::ALSA)

add_executable(davmp3d src/engine/main.cpp)
target_link_libraries(davmp3d PRIVATE daveng)

# ---- library / playlists (used by the UI) --------------------------------
add_library(davcore STATIC
  src/core/library.cpp
  src/core/playlist.cpp
  src/core/art.cpp)
target_link_libraries(davcore PUBLIC davcommon PkgConfig::FFMPEG ${SQLITE_LIB})

# ---- UI (davmp3) ---------------------------------------------------------
add_executable(davmp3
  src/ui/main.cpp
  src/ui/gfx.cpp
  src/ui/theme.cpp
  src/ui/icons.cpp
  src/ui/controls.cpp
  src/ui/app.cpp
  src/ui/screens.cpp
  src/ui/png.cpp
  src/ui/power.cpp
  src/ui/visplugin.cpp
  src/ui/dialogs.cpp)
target_link_libraries(davmp3 PRIVATE davcore PkgConfig::SDL2 PkgConfig::SDL2TTF PkgConfig::SDL2IMG ZLIB::ZLIB lua54)
target_compile_definitions(davmp3 PRIVATE DAVMP3_VERSION="${PROJECT_VERSION}")

# ---- tools ---------------------------------------------------------------
add_executable(davmp3ctl src/tools/davmp3ctl.cpp)
target_link_libraries(davmp3ctl PRIVATE davcommon)

# ---- tests ---------------------------------------------------------------
enable_testing()
add_executable(davmp3-tests tests/tests.cpp)
target_link_libraries(davmp3-tests PRIVATE daveng davcore)
target_compile_definitions(davmp3-tests PRIVATE DAVMP3_SRC="${CMAKE_SOURCE_DIR}")
add_test(NAME unit COMMAND davmp3-tests)
add_executable(davmp3-plugin-tests tests/plugin_tests.cpp src/ui/gfx.cpp src/ui/theme.cpp src/ui/icons.cpp src/ui/visplugin.cpp)
target_link_libraries(davmp3-plugin-tests PRIVATE davcommon PkgConfig::SDL2 PkgConfig::SDL2TTF PkgConfig::SDL2IMG lua54)
target_compile_definitions(davmp3-plugin-tests PRIVATE DAVMP3_SRC="${CMAKE_SOURCE_DIR}")
add_test(NAME plugins COMMAND davmp3-plugin-tests)

# ---- install -------------------------------------------------------------
install(TARGETS davmp3 davmp3d davmp3ctl RUNTIME DESTINATION .)
install(PROGRAMS dist/DavMP3.sh dist/es-music.sh DESTINATION .)  # the CI package moves DavMP3.sh up, beside the davmp3 folder
install(DIRECTORY assets/ DESTINATION assets)
install(DIRECTORY licenses/ DESTINATION licenses)
install(FILES LICENSE INSTRUCTIONS.md DESTINATION .)
